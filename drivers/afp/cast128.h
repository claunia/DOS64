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
 * @file cast128.h
 * @brief CAST-128 (CAST5) of RFC 2144, written from it: blocks of eight bytes, ECB and CBC, as AFP's DHCAST128 and
 * DHX2 logons encrypt their nonces and passwords (D398).
 *
 * Freestanding, for AFP.IFS and the host's tests. Keys of 5 to 16 bytes are taken, padded with zeros to 16, with 12
 * rounds up to 10 bytes and 16 beyond, as section 2.5 says; AFP's keys are all 16 bytes.
 */

#ifndef DOS64_AFP_CAST128_H
#define DOS64_AFP_CAST128_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define CAST128_BLOCK 8  ///< Bytes of a block.

    /** A key's schedule: the masking and rotation subkeys of each round. */
    typedef struct
    {
        uint32_t km[16];
        uint8_t  kr[16];
        unsigned rounds;  ///< 12 or 16.
    } cast128_key;

    /** Schedules @p key, of @p length bytes, 5 to 16 (others are clamped to that range). */
    void cast128_set_key(cast128_key *schedule, const uint8_t *key, size_t length);

    /** Encrypts one block; @p in and @p out may be the same. */
    void cast128_encrypt(const cast128_key *schedule, const uint8_t in[CAST128_BLOCK], uint8_t out[CAST128_BLOCK]);

    /** Decrypts one block; @p in and @p out may be the same. */
    void cast128_decrypt(const cast128_key *schedule, const uint8_t in[CAST128_BLOCK], uint8_t out[CAST128_BLOCK]);

    /**
     * Encrypts @p length bytes, a multiple of 8, in CBC from @p iv, which is left the last block of ciphertext; @p in
     * and @p out may be the same.
     */
    void cast128_cbc_encrypt(const cast128_key *schedule, uint8_t iv[CAST128_BLOCK], const uint8_t *in, uint8_t *out,
                             size_t length);

    /** Decrypts @p length bytes, a multiple of 8, in CBC from @p iv, as cast128_cbc_encrypt() encrypted them. */
    void cast128_cbc_decrypt(const cast128_key *schedule, uint8_t iv[CAST128_BLOCK], const uint8_t *in, uint8_t *out,
                             size_t length);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_AFP_CAST128_H