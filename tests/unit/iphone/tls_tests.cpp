// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file tls_tests.cpp
 * @brief Tests of IPHETH.SYS's session TLS against an mbedTLS server that plays lockdown, with a pairing record's
 * certificates: the handshake, and data both ways.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include <mbedtls/ctr_drbg.h>
#include <mbedtls/pem.h>
#include <mbedtls/pk.h>
#include <mbedtls/rsa.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>

#include "pairing.h"
#include "tls.h"

namespace
{

struct Random
{
    mbedtls_ctr_drbg_context drbg;
    int                      seed;

    explicit Random(int s) : seed(s)
    {
        mbedtls_ctr_drbg_init(&drbg);

        auto entropy = [](void *context, unsigned char *out, size_t n)
        {
            int *v = static_cast<int *>(context);

            for(size_t i = 0; i < n; i++) out[i] = static_cast<unsigned char>(*v * 37 + i * 11);

            return 0;
        };

        EXPECT_EQ(mbedtls_ctr_drbg_seed(&drbg, entropy, &seed, nullptr, 0), 0);
    }

    ~Random() { mbedtls_ctr_drbg_free(&drbg); }
};

/** The iPhone's lockdown: its key, a record made from it, and a TLS server with the device's certificate. */
struct Lockdownd
{
    Random                          random{7};
    mbedtls_pk_context              key;
    std::unique_ptr<pairing_record> record = std::make_unique<pairing_record>();
    mbedtls_x509_crt                certificate;
    mbedtls_ssl_config              config;
    mbedtls_ssl_context             ssl;
    std::vector<uint8_t>            from_host;  // What the host sent, for the server to read.
    std::vector<uint8_t>            to_host;    // What the server sent.

    Lockdownd()
    {
        mbedtls_pk_init(&key);
        EXPECT_EQ(mbedtls_pk_setup(&key, mbedtls_pk_info_from_type(MBEDTLS_PK_RSA)), 0);
        EXPECT_EQ(mbedtls_rsa_gen_key(mbedtls_pk_rsa(key), mbedtls_ctr_drbg_random, &random.drbg, 2048, 65537), 0);

        unsigned char  der[1024], pem[2048];
        unsigned char *at = der + sizeof(der);
        int            n  = mbedtls_pk_write_pubkey(&at, der, &key);
        size_t         written;

        EXPECT_EQ(mbedtls_pem_write_buffer("-----BEGIN RSA PUBLIC KEY-----\n", "-----END RSA PUBLIC KEY-----\n", at,
                                           size_t(n), pem, sizeof(pem), &written),
                  0);
        EXPECT_EQ(pairing_make(record.get(), pem, strlen(reinterpret_cast<char *>(pem)), "20261220000000",
                               "20361220000000", mbedtls_ctr_drbg_random, &random.drbg),
                  0);

        // The server shows the device's certificate, with the iPhone's key.
        mbedtls_x509_crt_init(&certificate);
        EXPECT_EQ(mbedtls_x509_crt_parse(&certificate,
                                         reinterpret_cast<const unsigned char *>(record->device_certificate),
                                         strlen(record->device_certificate) + 1),
                  0);
        mbedtls_ssl_config_init(&config);
        mbedtls_ssl_init(&ssl);
        EXPECT_EQ(mbedtls_ssl_config_defaults(&config, MBEDTLS_SSL_IS_SERVER, MBEDTLS_SSL_TRANSPORT_STREAM,
                                              MBEDTLS_SSL_PRESET_DEFAULT),
                  0);
        mbedtls_ssl_conf_rng(&config, mbedtls_ctr_drbg_random, &random.drbg);
        mbedtls_ssl_conf_authmode(&config, MBEDTLS_SSL_VERIFY_OPTIONAL);
        EXPECT_EQ(mbedtls_ssl_conf_own_cert(&config, &certificate, &key), 0);
        EXPECT_EQ(mbedtls_ssl_setup(&ssl, &config), 0);
        mbedtls_ssl_set_bio(&ssl, this, send, receive, nullptr);
    }

    ~Lockdownd()
    {
        mbedtls_ssl_free(&ssl);
        mbedtls_ssl_config_free(&config);
        mbedtls_x509_crt_free(&certificate);
        mbedtls_pk_free(&key);
    }

    static int send(void *context, const unsigned char *data, size_t n)
    {
        auto *d = static_cast<Lockdownd *>(context);

        d->to_host.insert(d->to_host.end(), data, data + n);
        return int(n);
    }

    static int receive(void *context, unsigned char *buffer, size_t n)
    {
        auto *d = static_cast<Lockdownd *>(context);

        if(d->from_host.empty()) return MBEDTLS_ERR_SSL_WANT_READ;

        n = std::min(n, d->from_host.size());
        memcpy(buffer, d->from_host.data(), n);
        d->from_host.erase(d->from_host.begin(), d->from_host.begin() + long(n));
        return int(n);
    }
};

bool host_send(void *context, const uint8_t *data, uint32_t n)
{
    auto *d = static_cast<Lockdownd *>(context);

    d->from_host.insert(d->from_host.end(), data, data + n);
    return true;
}

/** Runs both sides until neither has anything to say: whether the handshake is done on both. */
bool converse(Lockdownd &d, iphone_tls *host)
{
    for(int round = 0; round < 50; round++)
    {
        int r = mbedtls_ssl_handshake(&d.ssl);

        if(r && r != MBEDTLS_ERR_SSL_WANT_READ && r != MBEDTLS_ERR_SSL_WANT_WRITE)
        {
            ADD_FAILURE() << "the server's handshake: -0x" << std::hex << -r;
            return false;
        }

        std::vector<uint8_t> bytes;

        bytes.swap(d.to_host);

        if(!bytes.empty()) EXPECT_EQ(iphone_tls_input(host, bytes.data(), uint32_t(bytes.size())), 0);

        if(r == 0 && iphone_tls_ready(host)) return true;
    }

    return false;
}

}  // namespace

TEST(IphoneTls, HandshakeAndData)
{
    Lockdownd d;
    Random    random(9);
    int       error = 0;

    const pairing_record &r = *d.record;
    iphone_tls *host = iphone_tls_start(r.host_certificate, strlen(r.host_certificate), r.host_key, strlen(r.host_key),
                                        host_send, &d, mbedtls_ctr_drbg_random, &random.drbg, &error);

    ASSERT_NE(host, nullptr) << "-0x" << std::hex << -error;
    EXPECT_FALSE(iphone_tls_ready(host));
    EXPECT_FALSE(d.from_host.empty());  // The ClientHello.

    ASSERT_TRUE(converse(d, host));
    EXPECT_STREQ(mbedtls_ssl_get_version(&d.ssl), "TLSv1.2");

    // The host showed its certificate, which the root's key signed.
    const mbedtls_x509_crt *shown = mbedtls_ssl_get_peer_cert(&d.ssl);

    ASSERT_NE(shown, nullptr);

    mbedtls_x509_crt host_certificate;

    mbedtls_x509_crt_init(&host_certificate);
    ASSERT_EQ(mbedtls_x509_crt_parse(&host_certificate, reinterpret_cast<const unsigned char *>(r.host_certificate),
                                     strlen(r.host_certificate) + 1),
              0);
    EXPECT_EQ(shown->raw.len, host_certificate.raw.len);
    EXPECT_EQ(memcmp(shown->raw.p, host_certificate.raw.p, shown->raw.len), 0);
    mbedtls_x509_crt_free(&host_certificate);

    // The host's data reaches lockdown, and lockdown's the host.
    const char request[] = "a request";

    ASSERT_EQ(iphone_tls_write(host, reinterpret_cast<const uint8_t *>(request), sizeof(request)), 0);

    unsigned char got[64] = {};

    EXPECT_EQ(mbedtls_ssl_read(&d.ssl, got, sizeof(got)), int(sizeof(request)));
    EXPECT_STREQ(reinterpret_cast<char *>(got), request);

    const char reply[] = "an answer";

    ASSERT_EQ(mbedtls_ssl_write(&d.ssl, reinterpret_cast<const unsigned char *>(reply), sizeof(reply)),
              int(sizeof(reply)));

    // Given a byte at a time, as usbmux may split it.
    for(uint8_t b : d.to_host) EXPECT_EQ(iphone_tls_input(host, &b, 1), 0);

    d.to_host.clear();

    uint8_t read[64] = {};

    EXPECT_EQ(iphone_tls_read(host, read, sizeof(read)), int(sizeof(reply)));
    EXPECT_STREQ(reinterpret_cast<char *>(read), reply);
    EXPECT_EQ(iphone_tls_read(host, read, sizeof(read)), 0);

    iphone_tls_stop(host);
}

TEST(IphoneTls, BadKey)
{
    Lockdownd   d;
    Random      random(10);
    int         error = 0;
    std::string bad   = "-----BEGIN RSA PRIVATE KEY-----\nnope\n-----END RSA PRIVATE KEY-----\n";

    EXPECT_EQ(iphone_tls_start(d.record->host_certificate, strlen(d.record->host_certificate), bad.data(), bad.size(),
                               host_send, &d, mbedtls_ctr_drbg_random, &random.drbg, &error),
              nullptr);
    EXPECT_NE(error, 0);
}