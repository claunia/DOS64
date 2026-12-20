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
 * @file hashes.c
 * @brief The hashes of MD5DEEP and its family: MD5, SHA-1 and SHA-256 from mbedTLS, and xxHash's XXH64.
 *
 * XXH64 is written as xxhsum writes it, its canonical big-endian bytes.
 */

#include "hashes.h"

#include <string.h>

static const struct
{
    const char *name;
    size_t      length;
} algorithms[HASH_COUNT] = {
    {   "md5", 32},
    {  "sha1", 40},
    {"sha256", 64},
    { "xxh64", 16}
};

const char *hash_name(hash_id id) { return algorithms[id].name; }

size_t hash_length(hash_id id) { return algorithms[id].length; }

int hash_parse_list(const char *list, unsigned *set)
{
    *set = 0;

    while(*list)
    {
        size_t length = strcspn(list, ",");
        int    found  = 0;

        for(int id = 0; id < HASH_COUNT; id++)
            if(strlen(algorithms[id].name) == length && !strncmp(list, algorithms[id].name, length))
            {
                *set |= 1u << id;
                found = 1;
            }

        // sha-256 and the like, as some write them.
        if(!found && length == 7 && !strncmp(list, "sha-256", 7)) *set |= 1u << HASH_SHA256, found = 1;

        if(!found && length) return 0;

        list += length;

        if(*list == ',') list++;
    }

    return *set != 0;
}

void hash_start(hash_state *state, unsigned set)
{
    state->set = set;

    if(set & 1u << HASH_MD5)
    {
        mbedtls_md5_init(&state->md5);
        mbedtls_md5_starts(&state->md5);
    }

    if(set & 1u << HASH_SHA1)
    {
        mbedtls_sha1_init(&state->sha1);
        mbedtls_sha1_starts(&state->sha1);
    }

    if(set & 1u << HASH_SHA256)
    {
        mbedtls_sha256_init(&state->sha256);
        mbedtls_sha256_starts(&state->sha256, 0);
    }

    if(set & 1u << HASH_XXH64) XXH64_reset(&state->xxh64, 0);
}

void hash_update(hash_state *state, const void *data, size_t length)
{
    if(state->set & 1u << HASH_MD5) mbedtls_md5_update(&state->md5, data, length);

    if(state->set & 1u << HASH_SHA1) mbedtls_sha1_update(&state->sha1, data, length);

    if(state->set & 1u << HASH_SHA256) mbedtls_sha256_update(&state->sha256, data, length);

    if(state->set & 1u << HASH_XXH64) XXH64_update(&state->xxh64, data, length);
}

/** @p length bytes as lowercase hexadecimal text. */
static void hex(const uint8_t *bytes, size_t length, char *text)
{
    static const char digits[] = "0123456789abcdef";

    for(size_t i = 0; i < length; i++)
    {
        text[2 * i]     = digits[bytes[i] >> 4];
        text[2 * i + 1] = digits[bytes[i] & 15];
    }

    text[2 * length] = 0;
}

void hash_finish(hash_state *state, char text[HASH_COUNT][HASH_TEXT])
{
    uint8_t digest[32];

    for(int id = 0; id < HASH_COUNT; id++) text[id][0] = 0;

    if(state->set & 1u << HASH_MD5)
    {
        mbedtls_md5_finish(&state->md5, digest);
        mbedtls_md5_free(&state->md5);
        hex(digest, 16, text[HASH_MD5]);
    }

    if(state->set & 1u << HASH_SHA1)
    {
        mbedtls_sha1_finish(&state->sha1, digest);
        mbedtls_sha1_free(&state->sha1);
        hex(digest, 20, text[HASH_SHA1]);
    }

    if(state->set & 1u << HASH_SHA256)
    {
        mbedtls_sha256_finish(&state->sha256, digest);
        mbedtls_sha256_free(&state->sha256);
        hex(digest, 32, text[HASH_SHA256]);
    }

    if(state->set & 1u << HASH_XXH64)
    {
        XXH64_canonical_t canonical;

        XXH64_canonicalFromHash(&canonical, XXH64_digest(&state->xxh64));
        hex(canonical.digest, 8, text[HASH_XXH64]);
    }
}