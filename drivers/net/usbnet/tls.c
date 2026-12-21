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
 * @file tls.c
 * @brief A lockdown session's TLS client, on mbedTLS, driven by the bytes the connection brings.
 */

#include "tls.h"

#include <mbedtls/pk.h>
#include <mbedtls/platform.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>

#if defined(MBEDTLS_PSA_CRYPTO_C)
#include <psa/crypto.h>
#endif

/// The most the connection may bring before TLS takes it: two records and more.
#define IN_MAX (2 * 18432 + 4096)

struct iphone_tls
{
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config  config;
    mbedtls_x509_crt    certificate;
    mbedtls_pk_context  key;
    iphone_tls_send     send;
    void               *send_context;
    bool                ready;
    uint32_t            at, have;  ///< What TLS has not taken of in.
    uint8_t             in[IN_MAX];
};

static int bio_send(void *context, const unsigned char *data, size_t length)
{
    iphone_tls *t = context;

    return t->send(t->send_context, data, (uint32_t)length) ? (int)length : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}

static int bio_receive(void *context, unsigned char *buffer, size_t length)
{
    iphone_tls *t = context;
    uint32_t    n = t->have - t->at;

    if(!n) return MBEDTLS_ERR_SSL_WANT_READ;

    if(n > length) n = (uint32_t)length;

    __builtin_memcpy(buffer, t->in + t->at, n);
    t->at += n;

    if(t->at == t->have) t->at = t->have = 0;

    return (int)n;
}

/** Takes the handshake as far as the bytes go: 0, or an error. */
static int handshake(iphone_tls *t)
{
    if(t->ready) return 0;

    int r = mbedtls_ssl_handshake(&t->ssl);

    if(r == 0)
    {
        t->ready = true;
        return 0;
    }

    return r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE ? 0 : r;
}

static void release(iphone_tls *t)
{
    mbedtls_ssl_free(&t->ssl);
    mbedtls_ssl_config_free(&t->config);
    mbedtls_x509_crt_free(&t->certificate);
    mbedtls_pk_free(&t->key);
    mbedtls_free(t);
}

iphone_tls *iphone_tls_start(const char *certificate, size_t certificate_length, const char *key, size_t key_length,
                             iphone_tls_send send, void *send_context, iphone_tls_random random, void *random_context,
                             int *error)
{
    iphone_tls *t = mbedtls_calloc(1, sizeof(*t));
    int         r = 0;

    *error = MBEDTLS_ERR_SSL_ALLOC_FAILED;

    if(!t) return NULL;

#if defined(MBEDTLS_PSA_CRYPTO_C)
    // TLS 1.3, where mbedTLS has it, takes its keys from PSA.
    if(psa_crypto_init() != PSA_SUCCESS)
    {
        mbedtls_free(t);
        return NULL;
    }
#endif

    t->send         = send;
    t->send_context = send_context;
    mbedtls_ssl_init(&t->ssl);
    mbedtls_ssl_config_init(&t->config);
    mbedtls_x509_crt_init(&t->certificate);
    mbedtls_pk_init(&t->key);

    // PEM is read with its NUL counted, which the record's text has not: copies end it.
    unsigned char *text = mbedtls_calloc(1, (certificate_length > key_length ? certificate_length : key_length) + 1);

    if(!text) r = MBEDTLS_ERR_SSL_ALLOC_FAILED;

    if(!r)
    {
        __builtin_memcpy(text, certificate, certificate_length);
        text[certificate_length] = 0;
        r                        = mbedtls_x509_crt_parse(&t->certificate, text, certificate_length + 1);
    }

    if(!r)
    {
        __builtin_memcpy(text, key, key_length);
        text[key_length] = 0;
        r                = mbedtls_pk_parse_key(&t->key, text, key_length + 1, NULL, 0, random, random_context);
    }

    mbedtls_free(text);

    if(!r)
        r = mbedtls_ssl_config_defaults(&t->config, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                                        MBEDTLS_SSL_PRESET_DEFAULT);

    if(!r)
    {
        // lockdown's certificate is the device's, which the pairing record holds: it is not checked against a CA.
        mbedtls_ssl_conf_authmode(&t->config, MBEDTLS_SSL_VERIFY_NONE);
        mbedtls_ssl_conf_rng(&t->config, random, random_context);
        mbedtls_ssl_conf_min_tls_version(&t->config, MBEDTLS_SSL_VERSION_TLS1_2);
        mbedtls_ssl_conf_max_tls_version(&t->config, MBEDTLS_SSL_VERSION_TLS1_2);
        r = mbedtls_ssl_conf_own_cert(&t->config, &t->certificate, &t->key);
    }

    if(!r) r = mbedtls_ssl_setup(&t->ssl, &t->config);

    if(!r)
    {
        mbedtls_ssl_set_bio(&t->ssl, t, bio_send, bio_receive, NULL);
        r = handshake(t);
    }

    *error = r;

    if(!r) return t;

    release(t);
    return NULL;
}

int iphone_tls_input(iphone_tls *t, const uint8_t *data, uint32_t length)
{
    if(length > sizeof(t->in) - t->have)
    {
        // What TLS took makes room.
        __builtin_memmove(t->in, t->in + t->at, t->have - t->at);
        t->have -= t->at;
        t->at = 0;

        if(length > sizeof(t->in) - t->have) return MBEDTLS_ERR_SSL_BUFFER_TOO_SMALL;
    }

    __builtin_memcpy(t->in + t->have, data, length);
    t->have += length;
    return handshake(t);
}

bool iphone_tls_ready(const iphone_tls *t) { return t->ready; }

int iphone_tls_write(iphone_tls *t, const uint8_t *data, uint32_t length)
{
    if(!t->ready) return MBEDTLS_ERR_SSL_BAD_INPUT_DATA;

    for(uint32_t done = 0; done < length;)
    {
        int r = mbedtls_ssl_write(&t->ssl, data + done, length - done);

        if(r < 0) return r;

        done += (uint32_t)r;
    }

    return 0;
}

int iphone_tls_read(iphone_tls *t, uint8_t *buffer, uint32_t size)
{
    if(!t->ready) return 0;

    int r = mbedtls_ssl_read(&t->ssl, buffer, size);

    return r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE ? 0 : r;
}

void iphone_tls_stop(iphone_tls *t)
{
    if(!t) return;

    if(t->ready) mbedtls_ssl_close_notify(&t->ssl);

    release(t);
}