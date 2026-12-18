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
 * @file crypto.h
 * @brief The hashes SMB's NTLM authentication needs: MD4 (RFC 1320), MD5 (RFC 1321) and HMAC-MD5 (RFC 2104), the
 * ciphers of SAMR's password change: RC4 and DES (FIPS 46-3), and what signing needs, through mbedTLS: HMAC-SHA256,
 * SHA-512, AES-128-CMAC (RFC 4493), AES-128-CCM and AES-128-GCM, and SP800-108's key derivation.
 */

#ifndef DOS64_SMB_CRYPTO_H
#define DOS64_SMB_CRYPTO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** MD4 or MD5 as it goes: both have the same state. */
    typedef struct
    {
        uint32_t state[4];
        uint64_t length;  ///< Bytes so far.
        uint8_t  block[64];
        int      md5;
    } smb_md;

    void smb_md4_init(smb_md *md);
    void smb_md5_init(smb_md *md);
    void smb_md_update(smb_md *md, const void *data, size_t length);
    void smb_md_final(smb_md *md, uint8_t digest[16]);

    void smb_md4(const void *data, size_t length, uint8_t digest[16]);
    void smb_md5(const void *data, size_t length, uint8_t digest[16]);

    /** HMAC-MD5 as it goes. */
    typedef struct
    {
        smb_md  inner;
        uint8_t outer_key[64];
    } smb_hmac_md5_state;

    void smb_hmac_md5_init(smb_hmac_md5_state *hmac, const void *key, size_t key_length);
    void smb_hmac_md5_update(smb_hmac_md5_state *hmac, const void *data, size_t length);
    void smb_hmac_md5_final(smb_hmac_md5_state *hmac, uint8_t digest[16]);

    void smb_hmac_md5(const void *key, size_t key_length, const void *data, size_t length, uint8_t digest[16]);

    /** Encrypts or decrypts @p data in place with RC4 under @p key. */
    void smb_rc4(const uint8_t *key, size_t key_length, uint8_t *data, size_t length);

    /** Encrypts one block with DES under @p key, whose bytes' lowest bits, the parity, are left out. */
    void smb_des_encrypt(const uint8_t key[8], const uint8_t in[8], uint8_t out[8]);

    /// Signing, through mbedTLS (D148).

    /** HMAC-SHA256 (RFC 2104 with FIPS 180-4) of @p length bytes at @p data under @p key. */
    void smb_hmac_sha256(const void *key, size_t key_length, const void *data, size_t length, uint8_t digest[32]);

    /** AES-128-CMAC (RFC 4493) of @p length bytes at @p data under @p key. */
    void smb_aes_cmac(const uint8_t key[16], const void *data, size_t length, uint8_t mac[16]);

    /**
     * AES-128-CCM (NIST SP800-38C) as SMB 3 encrypts: @p length bytes at @p data encrypted in place under @p key with
     * the 11-byte @p nonce and @p aad authenticated with them, and the 16-byte tag in @p tag.
     */
    void smb_aes_ccm_encrypt(const uint8_t key[16], const uint8_t nonce[11], const void *aad, size_t aad_length,
                             void *data, size_t length, uint8_t tag[16]);

    /** Decrypts in place what smb_aes_ccm_encrypt() made: false when @p tag does not check, the data then unusable. */
    bool smb_aes_ccm_decrypt(const uint8_t key[16], const uint8_t nonce[11], const void *aad, size_t aad_length,
                             void *data, size_t length, const uint8_t tag[16]);

    /**
     * AES-128-GCM (NIST SP800-38D) as SMB 3.1.1 encrypts: as smb_aes_ccm_encrypt(), with a 12-byte @p nonce.
     */
    void smb_aes_gcm_encrypt(const uint8_t key[16], const uint8_t nonce[12], const void *aad, size_t aad_length,
                             void *data, size_t length, uint8_t tag[16]);
    bool smb_aes_gcm_decrypt(const uint8_t key[16], const uint8_t nonce[12], const void *aad, size_t aad_length,
                             void *data, size_t length, const uint8_t tag[16]);

    /** SMB 3.1.1's pre-authentication integrity: @p hash becomes SHA-512 of @p hash and the message (MS-SMB2 3.2.5.2).
     */
    void smb_preauth_update(uint8_t hash[64], const void *message, size_t length);

    /**
     * SP800-108's key derivation in counter mode, with HMAC-SHA256 and one block, as SMB 3 derives its keys
     * (MS-SMB2 3.1.4.2): 16 bytes from @p key, @p label and @p context, each counted with its terminator.
     */
    void smb_kdf(const uint8_t key[16], const char *label, size_t label_length, const char *context,
                 size_t context_length, uint8_t out[16]);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SMB_CRYPTO_H