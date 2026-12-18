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
 * @brief MD4 (RFC 1320), MD5 (RFC 1321) and HMAC-MD5 (RFC 2104), written from the RFCs.
 */

#include <base/string.h>
#include <smb/crypto.h>

static uint32_t rotate(uint32_t x, unsigned n) { return x << n | x >> (32 - n); }

static uint32_t word(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static void md4_block(uint32_t state[4], const uint8_t block[64])
{
    uint32_t x[16], a = state[0], b = state[1], c = state[2], d = state[3];

    for(int i = 0; i < 16; i++) x[i] = word(block + 4 * i);

#define F(x, y, z)           (((x) & (y)) | (~(x) & (z)))
#define G(x, y, z)           (((x) & (y)) | ((x) & (z)) | ((y) & (z)))
#define H(x, y, z)           ((x) ^ (y) ^ (z))
#define R1(a, b, c, d, k, s) a = rotate(a + F(b, c, d) + x[k], s)
#define R2(a, b, c, d, k, s) a = rotate(a + G(b, c, d) + x[k] + 0x5A827999u, s)
#define R3(a, b, c, d, k, s) a = rotate(a + H(b, c, d) + x[k] + 0x6ED9EBA1u, s)

    for(int i = 0; i < 16; i += 4)
    {
        R1(a, b, c, d, i, 3);
        R1(d, a, b, c, i + 1, 7);
        R1(c, d, a, b, i + 2, 11);
        R1(b, c, d, a, i + 3, 19);
    }

    for(int i = 0; i < 4; i++)
    {
        R2(a, b, c, d, i, 3);
        R2(d, a, b, c, i + 4, 5);
        R2(c, d, a, b, i + 8, 9);
        R2(b, c, d, a, i + 12, 13);
    }

    static const int order[4] = {0, 2, 1, 3};

    for(int j = 0; j < 4; j++)
    {
        int i = order[j];

        R3(a, b, c, d, i, 3);
        R3(d, a, b, c, i + 8, 9);
        R3(c, d, a, b, i + 4, 11);
        R3(b, c, d, a, i + 12, 15);
    }

#undef F
#undef G
#undef H
#undef R1
#undef R2
#undef R3

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
}

static void md5_block(uint32_t state[4], const uint8_t block[64])
{
    static const uint32_t k[64] = {
        0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
        0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
        0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
        0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
        0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
        0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
        0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
        0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};
    static const unsigned shift[16] = {7, 12, 17, 22, 5, 9, 14, 20, 4, 11, 16, 23, 6, 10, 15, 21};

    uint32_t x[16], a = state[0], b = state[1], c = state[2], d = state[3];

    for(int i = 0; i < 16; i++) x[i] = word(block + 4 * i);

    for(int i = 0; i < 64; i++)
    {
        uint32_t f;
        int      g;

        switch(i / 16)
        {
            case 0:
                f = (b & c) | (~b & d);
                g = i;
                break;
            case 1:
                f = (d & b) | (~d & c);
                g = (5 * i + 1) % 16;
                break;
            case 2:
                f = b ^ c ^ d;
                g = (3 * i + 5) % 16;
                break;
            default:
                f = c ^ (b | ~d);
                g = 7 * i % 16;
                break;
        }

        uint32_t t = d;

        d = c;
        c = b;
        b = b + rotate(a + f + k[i] + x[g], shift[i / 16 * 4 + i % 4]);
        a = t;
    }

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
}

static void init(smb_md *md, int md5)
{
    md->state[0] = 0x67452301;
    md->state[1] = 0xefcdab89;
    md->state[2] = 0x98badcfe;
    md->state[3] = 0x10325476;
    md->length   = 0;
    md->md5      = md5;
}

void smb_md4_init(smb_md *md) { init(md, 0); }

void smb_md5_init(smb_md *md) { init(md, 1); }

void smb_md_update(smb_md *md, const void *data, size_t length)
{
    const uint8_t *p = data;

    while(length)
    {
        size_t used = (size_t)(md->length % 64);
        size_t take = 64 - used < length ? 64 - used : length;

        base_memcpy(md->block + used, p, take);
        md->length += take;
        p += take;
        length -= take;

        if(md->length % 64 == 0) (md->md5 ? md5_block : md4_block)(md->state, md->block);
    }
}

void smb_md_final(smb_md *md, uint8_t digest[16])
{
    uint64_t bits = md->length * 8;
    uint8_t  pad = 0x80, zero = 0, size[8];

    smb_md_update(md, &pad, 1);

    while(md->length % 64 != 56) smb_md_update(md, &zero, 1);

    for(int i = 0; i < 8; i++) size[i] = (uint8_t)(bits >> (8 * i));

    smb_md_update(md, size, 8);

    for(int i = 0; i < 16; i++) digest[i] = (uint8_t)(md->state[i / 4] >> (8 * (i % 4)));
}

void smb_md4(const void *data, size_t length, uint8_t digest[16])
{
    smb_md md;

    smb_md4_init(&md);
    smb_md_update(&md, data, length);
    smb_md_final(&md, digest);
}

void smb_md5(const void *data, size_t length, uint8_t digest[16])
{
    smb_md md;

    smb_md5_init(&md);
    smb_md_update(&md, data, length);
    smb_md_final(&md, digest);
}

void smb_hmac_md5_init(smb_hmac_md5_state *hmac, const void *key, size_t key_length)
{
    uint8_t k[64] = {0}, inner[64];

    if(key_length > 64)
    {
        smb_md5(key, key_length, k);
        key_length = 16;
    }
    else
        base_memcpy(k, key, key_length);

    for(int i = 0; i < 64; i++)
    {
        inner[i]           = k[i] ^ 0x36;
        hmac->outer_key[i] = k[i] ^ 0x5C;
    }

    smb_md5_init(&hmac->inner);
    smb_md_update(&hmac->inner, inner, sizeof(inner));
}

void smb_hmac_md5_update(smb_hmac_md5_state *hmac, const void *data, size_t length)
{ smb_md_update(&hmac->inner, data, length); }

void smb_hmac_md5_final(smb_hmac_md5_state *hmac, uint8_t digest[16])
{
    uint8_t inner[16];
    smb_md  outer;

    smb_md_final(&hmac->inner, inner);
    smb_md5_init(&outer);
    smb_md_update(&outer, hmac->outer_key, 64);
    smb_md_update(&outer, inner, sizeof(inner));
    smb_md_final(&outer, digest);
}

void smb_hmac_md5(const void *key, size_t key_length, const void *data, size_t length, uint8_t digest[16])
{
    smb_hmac_md5_state hmac;

    smb_hmac_md5_init(&hmac, key, key_length);
    smb_hmac_md5_update(&hmac, data, length);
    smb_hmac_md5_final(&hmac, digest);
}