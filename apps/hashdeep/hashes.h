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
 * @file hashes.h
 * @brief The hashes of MD5DEEP and its family: MD5, SHA-1 and SHA-256 from mbedTLS, and xxHash's XXH64.
 *
 * Makes no system call, so that the host's unit tests check it.
 */

#ifndef DOS64_HASHDEEP_HASHES_H
#define DOS64_HASHDEEP_HASHES_H

#include <stddef.h>
#include <stdint.h>

#include <mbedtls/md5.h>
#include <mbedtls/sha1.h>
#include <mbedtls/sha256.h>

#define XXH_STATIC_LINKING_ONLY
#include <xxhash.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** The algorithms, in the order hashdeep's file format lists them. */
    typedef enum
    {
        HASH_MD5,
        HASH_SHA1,
        HASH_SHA256,
        HASH_XXH64,
        HASH_COUNT
    } hash_id;

    /** The longest hash, as hexadecimal text with its end. */
#define HASH_TEXT 65

    /** An algorithm's name, as -c and hashdeep's header have it, such as "sha256". */
    const char *hash_name(hash_id id);

    /** The length of an algorithm's hash as hexadecimal text. */
    size_t hash_length(hash_id id);

    /**
     * The algorithms of @p list, names separated by commas, as -c takes them, as bits of 1 << hash_id in @p set: false
     * when a name is none of them.
     */
    int hash_parse_list(const char *list, unsigned *set);

    /** Hashing in the algorithms of a set at once. */
    typedef struct
    {
        unsigned               set;
        mbedtls_md5_context    md5;
        mbedtls_sha1_context   sha1;
        mbedtls_sha256_context sha256;
        XXH64_state_t          xxh64;
    } hash_state;

    void hash_start(hash_state *state, unsigned set);
    void hash_update(hash_state *state, const void *data, size_t length);

    /** Ends the hashing: each algorithm's hash of the set as lowercase hexadecimal text, the others empty. */
    void hash_finish(hash_state *state, char text[HASH_COUNT][HASH_TEXT]);

#ifdef __cplusplus
}
#endif

#endif