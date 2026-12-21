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
 * @file pairing_tests.cpp
 * @brief Tests of IPHETH.SYS's pairing records: the keys, and the certificates' chain and extensions.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <memory>
#include <string>

// The certificates' fields, which mbedTLS 3 keeps private, are read here.
#define MBEDTLS_ALLOW_PRIVATE_ACCESS

#include <mbedtls/ctr_drbg.h>
#include <mbedtls/oid.h>
#include <mbedtls/pem.h>
#include <mbedtls/pk.h>
#include <mbedtls/rsa.h>
#include <mbedtls/x509_crt.h>

#include "pairing.h"

namespace
{

/** A deterministic generator, as the driver's is seeded from the kernel's. */
struct Random
{
    mbedtls_ctr_drbg_context drbg;

    explicit Random(int seed)
    {
        mbedtls_ctr_drbg_init(&drbg);

        auto entropy = [](void *context, unsigned char *out, size_t n)
        {
            int *s = static_cast<int *>(context);

            for(size_t i = 0; i < n; i++) out[i] = static_cast<unsigned char>(*s * 131 + i * 7);

            return 0;
        };

        EXPECT_EQ(mbedtls_ctr_drbg_seed(&drbg, entropy, &seed, nullptr, 0), 0);
    }

    ~Random() { mbedtls_ctr_drbg_free(&drbg); }
};

/** The iPhone's key pair, and its public half in PEM as DevicePublicKey gives it (PKCS#1). */
struct Phone
{
    mbedtls_pk_context key;
    std::string        public_pem;

    explicit Phone(Random &random)
    {
        mbedtls_pk_init(&key);
        EXPECT_EQ(mbedtls_pk_setup(&key, mbedtls_pk_info_from_type(MBEDTLS_PK_RSA)), 0);
        EXPECT_EQ(mbedtls_rsa_gen_key(mbedtls_pk_rsa(key), mbedtls_ctr_drbg_random, &random.drbg, 2048, 65537), 0);

        // PKCS#1: "RSA PUBLIC KEY", from the key's DER.
        unsigned char  der[1024];
        unsigned char *end = der + sizeof(der), *at = end;
        int            n = mbedtls_pk_write_pubkey(&at, der, &key);

        EXPECT_GT(n, 0);

        unsigned char pem[2048];
        size_t        written = 0;

        EXPECT_EQ(mbedtls_pem_write_buffer("-----BEGIN RSA PUBLIC KEY-----\n", "-----END RSA PUBLIC KEY-----\n",
                                           end - n, size_t(n), pem, sizeof(pem), &written),
                  0);
        public_pem = reinterpret_cast<char *>(pem);
    }

    ~Phone() { mbedtls_pk_free(&key); }
};

struct Certificate
{
    mbedtls_x509_crt crt;

    explicit Certificate(const char *pem)
    {
        mbedtls_x509_crt_init(&crt);
        EXPECT_EQ(mbedtls_x509_crt_parse(&crt, reinterpret_cast<const unsigned char *>(pem), strlen(pem) + 1), 0);
    }

    ~Certificate() { mbedtls_x509_crt_free(&crt); }
};

}  // namespace

TEST(Pairing, Uuid)
{
    Random random(1);
    char   a[PAIRING_UUID_MAX], b[PAIRING_UUID_MAX];

    ASSERT_EQ(pairing_uuid(a, mbedtls_ctr_drbg_random, &random.drbg), 0);
    ASSERT_EQ(pairing_uuid(b, mbedtls_ctr_drbg_random, &random.drbg), 0);
    ASSERT_EQ(strlen(a), 36u);
    EXPECT_STRNE(a, b);

    for(int i = 0; i < 36; i++)
        if(i == 8 || i == 13 || i == 18 || i == 23)
            EXPECT_EQ(a[i], '-');
        else
            EXPECT_TRUE(isdigit(a[i]) || (a[i] >= 'A' && a[i] <= 'F')) << a;

    EXPECT_EQ(a[14], '4');
    EXPECT_TRUE(strchr("89AB", a[19]));
}

TEST(Pairing, Record)
{
    Random random(2);
    Phone  phone(random);
    auto   record = std::make_unique<pairing_record>();

    ASSERT_EQ(pairing_make(record.get(), reinterpret_cast<const uint8_t *>(phone.public_pem.data()),
                           phone.public_pem.size(), "20261220000000", "20361220000000", mbedtls_ctr_drbg_random,
                           &random.drbg),
              0);

    EXPECT_EQ(std::string(record->root_certificate).rfind("-----BEGIN CERTIFICATE-----", 0), 0u);
    EXPECT_EQ(std::string(record->root_key).rfind("-----BEGIN RSA PRIVATE KEY-----", 0), 0u);
    EXPECT_EQ(std::string(record->host_key).rfind("-----BEGIN RSA PRIVATE KEY-----", 0), 0u);
    EXPECT_STRNE(record->root_key, record->host_key);

    Certificate root(record->root_certificate), host(record->host_certificate), device(record->device_certificate);

    // Version 3, serial 1, SHA-256, ten years.
    for(mbedtls_x509_crt *c : {&root.crt, &host.crt, &device.crt})
    {
        EXPECT_EQ(c->version, 3);
        ASSERT_EQ(c->serial.len, 1u);
        EXPECT_EQ(c->serial.p[0], 1);
        EXPECT_EQ(c->sig_md, MBEDTLS_MD_SHA256);
        EXPECT_EQ(c->valid_from.year, 2026);
        EXPECT_EQ(c->valid_to.year, 2036);
        EXPECT_TRUE(c->ext_types & MBEDTLS_X509_EXT_SUBJECT_KEY_IDENTIFIER);
        EXPECT_TRUE(c->ext_types & MBEDTLS_X509_EXT_BASIC_CONSTRAINTS);
    }

    EXPECT_EQ(root.crt.ca_istrue, 1);
    EXPECT_EQ(host.crt.ca_istrue, 0);
    EXPECT_EQ(device.crt.ca_istrue, 0);
    EXPECT_FALSE(root.crt.ext_types & MBEDTLS_X509_EXT_KEY_USAGE);
    EXPECT_EQ(host.crt.key_usage, unsigned(MBEDTLS_X509_KU_DIGITAL_SIGNATURE | MBEDTLS_X509_KU_KEY_ENCIPHERMENT));
    EXPECT_EQ(device.crt.key_usage, unsigned(MBEDTLS_X509_KU_DIGITAL_SIGNATURE | MBEDTLS_X509_KU_KEY_ENCIPHERMENT));

    // The root's key signs all three.
    unsigned char hash[32];

    for(mbedtls_x509_crt *c : {&root.crt, &host.crt, &device.crt})
    {
        ASSERT_EQ(mbedtls_md(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), c->tbs.p, c->tbs.len, hash), 0);
        EXPECT_EQ(mbedtls_pk_verify(&root.crt.pk, MBEDTLS_MD_SHA256, hash, sizeof(hash), c->sig.p, c->sig.len), 0);
    }

    // The device's certificate holds the iPhone's key, and the host's the host key.
    EXPECT_EQ(mbedtls_rsa_check_pub_priv(mbedtls_pk_rsa(device.crt.pk), mbedtls_pk_rsa(phone.key)), 0);

    mbedtls_pk_context host_key;

    mbedtls_pk_init(&host_key);
    ASSERT_EQ(mbedtls_pk_parse_key(&host_key, reinterpret_cast<const unsigned char *>(record->host_key),
                                   strlen(record->host_key) + 1, nullptr, 0, mbedtls_ctr_drbg_random, &random.drbg),
              0);
    EXPECT_EQ(mbedtls_pk_get_bitlen(&host_key), 2048u);
    EXPECT_EQ(mbedtls_rsa_check_pub_priv(mbedtls_pk_rsa(host.crt.pk), mbedtls_pk_rsa(host_key)), 0);
    mbedtls_pk_free(&host_key);
}

TEST(Pairing, BadDeviceKey)
{
    Random      random(3);
    auto        record = std::make_unique<pairing_record>();
    std::string bad    = "-----BEGIN RSA PUBLIC KEY-----\nnot a key\n-----END RSA PUBLIC KEY-----\n";

    EXPECT_NE(pairing_make(record.get(), reinterpret_cast<const uint8_t *>(bad.data()), bad.size(), "20261220000000",
                           "20361220000000", mbedtls_ctr_drbg_random, &random.drbg),
              0);

    std::string huge(5000, 'A');

    EXPECT_NE(pairing_make(record.get(), reinterpret_cast<const uint8_t *>(huge.data()), huge.size(), "20261220000000",
                           "20361220000000", mbedtls_ctr_drbg_random, &random.drbg),
              0);
}