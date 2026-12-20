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
 * @file sha256.c
 * @brief SHA-256 (FIPS 180-4), HMAC-SHA256 (RFC 2104) and PBKDF2 (RFC 8018), for the passwords DOS64 keeps (D239).
 */

#include <base/string.h>

#include <fs/password.h>

typedef struct
{
    uint32_t state[8];
    uint8_t  block[64];
    size_t   used;
    uint64_t length;
} sha256;

static const uint32_t k[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

static uint32_t ror(uint32_t x, unsigned n) { return x >> n | x << (32 - n); }

static void compress(sha256 *s)
{
    uint32_t w[64];

    for(int i = 0; i < 16; i++)
        w[i] = (uint32_t)s->block[4 * i] << 24 | (uint32_t)s->block[4 * i + 1] << 16 |
               (uint32_t)s->block[4 * i + 2] << 8 | s->block[4 * i + 3];

    for(int i = 16; i < 64; i++)
    {
        uint32_t s0 = ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ w[i - 15] >> 3;
        uint32_t s1 = ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ w[i - 2] >> 10;

        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }

    uint32_t a = s->state[0], b = s->state[1], c = s->state[2], d = s->state[3];
    uint32_t e = s->state[4], f = s->state[5], g = s->state[6], h = s->state[7];

    for(int i = 0; i < 64; i++)
    {
        uint32_t t1 = h + (ror(e, 6) ^ ror(e, 11) ^ ror(e, 25)) + ((e & f) ^ (~e & g)) + k[i] + w[i];
        uint32_t t2 = (ror(a, 2) ^ ror(a, 13) ^ ror(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));

        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }

    s->state[0] += a;
    s->state[1] += b;
    s->state[2] += c;
    s->state[3] += d;
    s->state[4] += e;
    s->state[5] += f;
    s->state[6] += g;
    s->state[7] += h;
}

static void start(sha256 *s)
{
    static const uint32_t initial[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                        0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};

    base_memcpy(s->state, initial, sizeof(initial));
    s->used   = 0;
    s->length = 0;
}

static void add(sha256 *s, const void *data, size_t length)
{
    const uint8_t *p = data;

    s->length += length;

    while(length--)
    {
        s->block[s->used++] = *p++;

        if(s->used == 64)
        {
            compress(s);
            s->used = 0;
        }
    }
}

static void finish(sha256 *s, uint8_t digest[32])
{
    uint64_t bits = s->length * 8;
    uint8_t  pad = 0x80, zero = 0, size[8];

    add(s, &pad, 1);

    while(s->used != 56) add(s, &zero, 1);

    for(int i = 0; i < 8; i++) size[i] = (uint8_t)(bits >> (56 - 8 * i));

    add(s, size, 8);

    for(int i = 0; i < 8; i++)
    {
        digest[4 * i]     = (uint8_t)(s->state[i] >> 24);
        digest[4 * i + 1] = (uint8_t)(s->state[i] >> 16);
        digest[4 * i + 2] = (uint8_t)(s->state[i] >> 8);
        digest[4 * i + 3] = (uint8_t)s->state[i];
    }
}

void fs_sha256(const void *data, size_t length, uint8_t digest[32])
{
    sha256 s;

    start(&s);
    add(&s, data, length);
    finish(&s, digest);
}

/** HMAC-SHA256 of two pieces of data, one after the other, under a key of at most 64 bytes. */
static void hmac(const uint8_t *key, size_t key_length, const void *first, size_t first_length, const void *second,
                 size_t second_length, uint8_t mac[32])
{
    uint8_t pad[64], inner[32];
    sha256  s;

    base_memset(pad, 0x36, sizeof(pad));

    for(size_t i = 0; i < key_length; i++) pad[i] ^= key[i];

    start(&s);
    add(&s, pad, 64);
    add(&s, first, first_length);
    add(&s, second, second_length);
    finish(&s, inner);

    for(int i = 0; i < 64; i++) pad[i] ^= 0x36 ^ 0x5c;

    start(&s);
    add(&s, pad, 64);
    add(&s, inner, 32);
    finish(&s, mac);
}

void fs_pbkdf2_sha256(const void *password, size_t length, const void *salt, size_t salt_length, uint32_t iterations,
                      uint8_t key[32])
{
    uint8_t short_key[32], u[32];
    uint8_t one[4] = {0, 0, 0, 1};

    // A key longer than a block is hashed first, as HMAC does.
    if(length > 64)
    {
        fs_sha256(password, length, short_key);
        password = short_key;
        length   = 32;
    }

    hmac(password, length, salt, salt_length, one, 4, u);
    base_memcpy(key, u, 32);

    for(uint32_t i = 1; i < iterations; i++)
    {
        hmac(password, length, u, 32, NULL, 0, u);

        for(int j = 0; j < 32; j++) key[j] ^= u[j];
    }
}