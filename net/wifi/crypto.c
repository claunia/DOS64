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
 * @file crypto.c
 * @brief The 802.11 layer's primitives on mbedTLS: SHA-1's and SHA-256's HMAC, PBKDF2, AES's key unwrap, AES-CCM and
 * AES-CMAC (D289, D291, D295).
 *
 * With sae.c, the only files of the layer that include mbedTLS: in the kernel they are built with the kernel's
 * configuration of it, net/wifi/mbedtls/config.h, and in the unit tests with the host's whole mbedTLS.
 */

#include <mbedtls/ccm.h>
#include <mbedtls/cmac.h>
#include <mbedtls/md.h>
#include <mbedtls/nist_kw.h>
#include <mbedtls/pkcs5.h>
#include <mbedtls/platform_util.h>
#include <net/wpa.h>

int wifi_pbkdf2_sha1(const uint8_t *password, size_t password_length, const uint8_t *salt, size_t salt_length,
                     unsigned iterations, uint8_t *out, size_t length)
{
    return mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA1, password, password_length, salt, salt_length, iterations,
                                         (uint32_t)length, out)
               ? -1
               : 0;
}

int wifi_hmac_sha1(const uint8_t *key, size_t key_length, const uint8_t *data, size_t length, uint8_t out[20])
{
    const mbedtls_md_info_t *sha1 = mbedtls_md_info_from_type(MBEDTLS_MD_SHA1);

    return sha1 && !mbedtls_md_hmac(sha1, key, key_length, data, length, out) ? 0 : -1;
}

int wifi_hmac_sha256(const uint8_t *key, size_t key_length, const uint8_t *data, size_t length, uint8_t out[32])
{
    const mbedtls_md_info_t *sha256 = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);

    return sha256 && !mbedtls_md_hmac(sha256, key, key_length, data, length, out) ? 0 : -1;
}

int wifi_aes_cmac(const uint8_t key[16], const uint8_t *data, size_t length, uint8_t out[16])
{
    const mbedtls_cipher_info_t *aes = mbedtls_cipher_info_from_type(MBEDTLS_CIPHER_AES_128_ECB);

    return aes && !mbedtls_cipher_cmac(aes, key, 128, data, length, out) ? 0 : -1;
}

int wifi_aes_unwrap(const uint8_t kek[16], const uint8_t *in, size_t length, uint8_t *out)
{
    mbedtls_nist_kw_context kw;
    size_t                  written = 0;
    int                     r;

    mbedtls_nist_kw_init(&kw);
    r = mbedtls_nist_kw_setkey(&kw, MBEDTLS_CIPHER_ID_AES, kek, 128, 0);

    if(!r) r = mbedtls_nist_kw_unwrap(&kw, MBEDTLS_KW_MODE_KW, in, length, out, &written, length);

    mbedtls_nist_kw_free(&kw);
    return r || written + 8 != length ? -1 : 0;
}

/** CCM's encryption or decryption with a fresh context, freed after. */
static int ccm(bool encrypt, const uint8_t key[16], const uint8_t nonce[13], const uint8_t *aad, size_t aad_length,
               const uint8_t *in, size_t length, uint8_t *out, uint8_t *mic)
{
    mbedtls_ccm_context context;
    int                 r;

    mbedtls_ccm_init(&context);
    r = mbedtls_ccm_setkey(&context, MBEDTLS_CIPHER_ID_AES, key, 128);

    if(!r && encrypt)
        r = mbedtls_ccm_encrypt_and_tag(&context, length, nonce, 13, aad, aad_length, in, out, mic, 8);
    else if(!r)
        r = mbedtls_ccm_auth_decrypt(&context, length, nonce, 13, aad, aad_length, in, out, mic, 8);

    mbedtls_ccm_free(&context);
    return r ? -1 : 0;
}

int wifi_ccm_encrypt(const uint8_t key[16], const uint8_t nonce[13], const uint8_t *aad, size_t aad_length,
                     const uint8_t *in, size_t length, uint8_t *out, uint8_t mic[8])
{ return ccm(true, key, nonce, aad, aad_length, in, length, out, mic); }

int wifi_ccm_decrypt(const uint8_t key[16], const uint8_t nonce[13], const uint8_t *aad, size_t aad_length,
                     const uint8_t *in, size_t length, uint8_t *out, const uint8_t mic[8])
{ return ccm(false, key, nonce, aad, aad_length, in, length, out, (uint8_t *)mic); }