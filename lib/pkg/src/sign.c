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
 * @file sign.c
 * @brief Repositories' signatures: ECDSA P-256 over the SHA-256 of INDEX.INI, with mbedTLS, and the keys' IDs.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <mbedtls/ecp.h>
#include <mbedtls/pk.h>

#include <pkg/index.h>

/// The longest DER form of a P-256 signature or public key mbedTLS writes, with room to spare.
#define DER_MAX 256

/** Reads a key, in PEM or DER: mbedTLS takes PEM with its terminating zero counted. */
static bool read_key(mbedtls_pk_context *pk, const uint8_t *key, size_t size, bool private_key, pkg_random random,
                     void *context)
{
    uint8_t *copy = malloc(size + 1);

    if(!copy) return false;

    memcpy(copy, key, size);
    copy[size] = '\0';

    bool   pem    = strstr((char *)copy, "-----BEGIN") != NULL;
    size_t length = pem ? size + 1 : size;
    int    result = private_key ? mbedtls_pk_parse_key(pk, copy, length, NULL, 0, random, context)
                                : mbedtls_pk_parse_public_key(pk, copy, length);

    free(copy);

    // Only P-256 keys sign repositories.
    return result == 0 && mbedtls_pk_can_do(pk, MBEDTLS_PK_ECDSA) &&
           mbedtls_pk_ec(*pk)->MBEDTLS_PRIVATE(grp).id == MBEDTLS_ECP_DP_SECP256R1;
}

/** The ID of the key in @p pk: the first 16 bytes of its public DER form's SHA-256, in hexadecimal. */
static bool id_of(mbedtls_pk_context *pk, char id[33])
{
    unsigned char der[DER_MAX];
    int           n = mbedtls_pk_write_pubkey_der(pk, der, sizeof(der));

    if(n <= 0) return false;

    uint8_t digest[32];
    char    hex[65];

    // mbedTLS writes the DER form at the end of the buffer.
    pkg_sha256(der + sizeof(der) - n, (size_t)n, digest);
    pkg_hex(digest, hex);
    memcpy(id, hex, 32);
    id[32] = '\0';
    return true;
}

bool pkg_key_id(const uint8_t *key, size_t size, char id[33])
{
    mbedtls_pk_context pk;

    mbedtls_pk_init(&pk);

    bool ok = read_key(&pk, key, size, false, NULL, NULL) && id_of(&pk, id);

    mbedtls_pk_free(&pk);
    return ok;
}

static void to_hex(const uint8_t *data, size_t size, char *out)
{
    static const char digits[] = "0123456789abcdef";

    for(size_t i = 0; i < size; i++)
    {
        out[i * 2]     = digits[data[i] >> 4];
        out[i * 2 + 1] = digits[data[i] & 15];
    }

    out[size * 2] = '\0';
}

bool pkg_sign_digest(const uint8_t digest[32], const uint8_t *key, size_t key_size, pkg_random random, void *context,
                     char **out)
{
    mbedtls_pk_context pk;
    uint8_t            signature[MBEDTLS_PK_SIGNATURE_MAX_SIZE];
    size_t             length = 0;
    char               id[33];

    *out = NULL;
    mbedtls_pk_init(&pk);

    bool ok = read_key(&pk, key, key_size, true, random, context) && id_of(&pk, id) &&
              mbedtls_pk_sign(&pk, MBEDTLS_MD_SHA256, digest, 32, signature, sizeof(signature), &length, random,
                              context) == 0;

    mbedtls_pk_free(&pk);

    if(!ok) return false;

    char *text = malloc(length * 2 + 128);

    if(!text) return false;

    int n = sprintf(text, "Key=%s\r\nSignature=", id);

    to_hex(signature, length, text + n);
    strcat(text, "\r\n");
    *out = text;
    return true;
}

bool pkg_sign(const uint8_t *data, size_t size, const uint8_t *key, size_t key_size, pkg_random random, void *context,
              char **out)
{
    uint8_t digest[32];

    pkg_sha256(data, size, digest);
    return pkg_sign_digest(digest, key, key_size, random, context, out);
}

/** The value of @p key in INDEX.SIG's text, into @p out; false when it is not there or too long. */
static bool field(const char *text, const char *key, char *out, size_t size)
{
    size_t n = strlen(key);

    for(const char *line = text; line && *line; line = strpbrk(line, "\n") ? strpbrk(line, "\n") + 1 : NULL)
    {
        if(strncmp(line, key, n) || line[n] != '=') continue;

        const char *value  = line + n + 1;
        size_t      length = strcspn(value, "\r\n");

        while(length && (value[length - 1] == ' ' || value[length - 1] == '\t')) length--;

        if(length >= size) return false;

        memcpy(out, value, length);
        out[length] = '\0';
        return true;
    }

    return false;
}

static int hex_value(char c)
{
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                  : -1;
}

bool pkg_verify_digest(const uint8_t digest[32], const char *signature, const uint8_t *key, size_t key_size)
{
    char    id[33], wanted[40], hex[DER_MAX * 2 + 2];
    uint8_t der[DER_MAX];
    size_t  length = 0;

    if(!field(signature, "Key", wanted, sizeof(wanted)) || !field(signature, "Signature", hex, sizeof(hex)))
        return false;

    for(const char *p = hex; p[0] && p[1] && length < sizeof(der); p += 2)
    {
        int high = hex_value(p[0]), low = hex_value(p[1]);

        if(high < 0 || low < 0) return false;

        der[length++] = (uint8_t)(high << 4 | low);
    }

    if(!length || strlen(hex) != length * 2) return false;

    mbedtls_pk_context pk;

    mbedtls_pk_init(&pk);

    // The signature must name this key, and the key must sign this data.
    bool ok = read_key(&pk, key, key_size, false, NULL, NULL) && id_of(&pk, id) && !strcmp(id, wanted);

    if(ok) ok = mbedtls_pk_verify(&pk, MBEDTLS_MD_SHA256, digest, 32, der, length) == 0;

    mbedtls_pk_free(&pk);
    return ok;
}

bool pkg_verify(const uint8_t *data, size_t size, const char *signature, const uint8_t *key, size_t key_size)
{
    uint8_t digest[32];

    pkg_sha256(data, size, digest);
    return pkg_verify_digest(digest, signature, key, key_size);
}

bool pkg_make_key(pkg_random random, void *context, char **private_pem, char **public_pem)
{
    mbedtls_pk_context pk;
    char              *secret = malloc(2048), *public_key = malloc(1024);

    *private_pem = *public_pem = NULL;
    mbedtls_pk_init(&pk);

    bool ok = secret && public_key && mbedtls_pk_setup(&pk, mbedtls_pk_info_from_type(MBEDTLS_PK_ECKEY)) == 0 &&
              mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, mbedtls_pk_ec(pk), random, context) == 0 &&
              mbedtls_pk_write_key_pem(&pk, (unsigned char *)secret, 2048) == 0 &&
              mbedtls_pk_write_pubkey_pem(&pk, (unsigned char *)public_key, 1024) == 0;

    mbedtls_pk_free(&pk);

    if(!ok)
    {
        free(secret);
        free(public_key);
        return false;
    }

    *private_pem = secret;
    *public_pem  = public_key;
    return true;
}