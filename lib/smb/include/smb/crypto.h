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
 * @brief The hashes SMB's NTLM authentication needs: MD4 (RFC 1320), MD5 (RFC 1321) and HMAC-MD5 (RFC 2104), and
 * the ciphers of SAMR's password change: RC4 and DES (FIPS 46-3).
 */

#ifndef DOS64_SMB_CRYPTO_H
#define DOS64_SMB_CRYPTO_H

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

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SMB_CRYPTO_H