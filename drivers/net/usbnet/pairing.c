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
 * @file pairing.c
 * @brief A pairing record's keys and certificates, made with mbedTLS.
 */

#include "pairing.h"

#include <stdbool.h>

#include <mbedtls/pk.h>
#include <mbedtls/rsa.h>
#include <mbedtls/x509_crt.h>

/// The keys' size and public exponent, as iPhones expect them.
#define KEY_BITS     2048
#define KEY_EXPONENT 65537

/// The certificates' names: a certificate without one does not read.
#define ROOT_NAME   "CN=DOS64 Root"
#define HOST_NAME   "CN=DOS64 Host"
#define DEVICE_NAME "CN=iPhone"

int pairing_uuid(char out[PAIRING_UUID_MAX], pairing_random random, void *context)
{
    static const char digits[] = "0123456789ABCDEF";
    unsigned char     bytes[16];
    int               r = random(context, bytes, sizeof(bytes));

    if(r) return r;

    // Version 4, variant 10.
    bytes[6] = (unsigned char)((bytes[6] & 0x0F) | 0x40);
    bytes[8] = (unsigned char)((bytes[8] & 0x3F) | 0x80);

    size_t n = 0;

    for(int i = 0; i < 16; i++)
    {
        if(i == 4 || i == 6 || i == 8 || i == 10) out[n++] = '-';

        out[n++] = digits[bytes[i] >> 4];
        out[n++] = digits[bytes[i] & 15];
    }

    out[n] = 0;
    return 0;
}

static int make_key(mbedtls_pk_context *key, pairing_random random, void *context)
{
    int r = mbedtls_pk_setup(key, mbedtls_pk_info_from_type(MBEDTLS_PK_RSA));

    return r ? r : mbedtls_rsa_gen_key(mbedtls_pk_rsa(*key), random, context, KEY_BITS, KEY_EXPONENT);
}

/** A certificate of @p subject's key, named @p name, signed by @p root's, in PEM in @p out: a CA when @p ca. */
static int certify(mbedtls_pk_context *subject, const char *name, mbedtls_pk_context *root, bool ca,
                   const char *not_before, const char *not_after, char *out, size_t size, pairing_random random,
                   void *context)
{
    static const unsigned char serial[] = {1};
    mbedtls_x509write_cert     crt;

    mbedtls_x509write_crt_init(&crt);
    mbedtls_x509write_crt_set_version(&crt, MBEDTLS_X509_CRT_VERSION_3);
    mbedtls_x509write_crt_set_md_alg(&crt, MBEDTLS_MD_SHA256);
    mbedtls_x509write_crt_set_subject_key(&crt, subject);
    mbedtls_x509write_crt_set_issuer_key(&crt, root);

    int r = mbedtls_x509write_crt_set_serial_raw(&crt, (unsigned char *)serial, sizeof(serial));

    if(!r) r = mbedtls_x509write_crt_set_subject_name(&crt, name);

    if(!r) r = mbedtls_x509write_crt_set_issuer_name(&crt, ROOT_NAME);

    if(!r) r = mbedtls_x509write_crt_set_validity(&crt, not_before, not_after);

    if(!r) r = mbedtls_x509write_crt_set_basic_constraints(&crt, ca, -1);

    if(!r) r = mbedtls_x509write_crt_set_subject_key_identifier(&crt);

    if(!r && !ca)
        r = mbedtls_x509write_crt_set_key_usage(&crt,
                                                MBEDTLS_X509_KU_DIGITAL_SIGNATURE | MBEDTLS_X509_KU_KEY_ENCIPHERMENT);

    if(!r) r = mbedtls_x509write_crt_pem(&crt, (unsigned char *)out, size, random, context);

    mbedtls_x509write_crt_free(&crt);
    return r;
}

int pairing_make(pairing_record *record, const uint8_t *device_key, size_t length, const char *not_before,
                 const char *not_after, pairing_random random, void *context)
{
    mbedtls_pk_context root, host, device;
    unsigned char      text[PAIRING_PEM_MAX];

    // The iPhone's key, which PEM needs ended by a NUL, counted.
    if(length + 1 > sizeof(text)) return MBEDTLS_ERR_PK_BAD_INPUT_DATA;

    __builtin_memcpy(text, device_key, length);
    text[length] = 0;

    mbedtls_pk_init(&root);
    mbedtls_pk_init(&host);
    mbedtls_pk_init(&device);

    int r = mbedtls_pk_parse_public_key(&device, text, length + 1);

    if(!r) r = make_key(&root, random, context);

    if(!r) r = make_key(&host, random, context);

    if(!r)
        r = certify(&root, ROOT_NAME, &root, true, not_before, not_after, record->root_certificate,
                    sizeof(record->root_certificate), random, context);

    if(!r)
        r = certify(&host, HOST_NAME, &root, false, not_before, not_after, record->host_certificate,
                    sizeof(record->host_certificate), random, context);

    if(!r)
        r = certify(&device, DEVICE_NAME, &root, false, not_before, not_after, record->device_certificate,
                    sizeof(record->device_certificate), random, context);

    if(!r) r = mbedtls_pk_write_key_pem(&root, (unsigned char *)record->root_key, sizeof(record->root_key));

    if(!r) r = mbedtls_pk_write_key_pem(&host, (unsigned char *)record->host_key, sizeof(record->host_key));

    mbedtls_pk_free(&root);
    mbedtls_pk_free(&host);
    mbedtls_pk_free(&device);
    return r;
}