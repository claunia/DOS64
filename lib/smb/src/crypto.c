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
 * @brief MD4 (RFC 1320), MD5 (RFC 1321), HMAC-MD5 (RFC 2104), RC4 and DES (FIPS 46-3), written from their
 * specifications.
 */

#include <base/string.h>
#include <mbedtls/ccm.h>
#include <mbedtls/cmac.h>
#include <mbedtls/gcm.h>
#include <mbedtls/md.h>
#include <mbedtls/sha512.h>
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

// RC4.

void smb_rc4(const uint8_t *key, size_t key_length, uint8_t *data, size_t length)
{
    uint8_t  s[256];
    unsigned i, j = 0;

    for(i = 0; i < 256; i++) s[i] = (uint8_t)i;

    for(i = 0; i < 256; i++)
    {
        j = (j + s[i] + key[i % key_length]) & 0xFF;

        uint8_t t = s[i];

        s[i] = s[j];
        s[j] = t;
    }

    i = j = 0;

    for(size_t n = 0; n < length; n++)
    {
        i = (i + 1) & 0xFF;
        j = (j + s[i]) & 0xFF;

        uint8_t t = s[i];

        s[i] = s[j];
        s[j] = t;
        data[n] ^= s[(s[i] + s[j]) & 0xFF];
    }
}

// DES (FIPS 46-3): the tables count bits from 1, the most significant first.

static const uint8_t des_ip[64] = {58, 50, 42, 34, 26, 18, 10, 2, 60, 52, 44, 36, 28, 20, 12, 4,
                                   62, 54, 46, 38, 30, 22, 14, 6, 64, 56, 48, 40, 32, 24, 16, 8,
                                   57, 49, 41, 33, 25, 17, 9,  1, 59, 51, 43, 35, 27, 19, 11, 3,
                                   61, 53, 45, 37, 29, 21, 13, 5, 63, 55, 47, 39, 31, 23, 15, 7};

static const uint8_t des_fp[64] = {40, 8, 48, 16, 56, 24, 64, 32, 39, 7, 47, 15, 55, 23, 63, 31,
                                   38, 6, 46, 14, 54, 22, 62, 30, 37, 5, 45, 13, 53, 21, 61, 29,
                                   36, 4, 44, 12, 52, 20, 60, 28, 35, 3, 43, 11, 51, 19, 59, 27,
                                   34, 2, 42, 10, 50, 18, 58, 26, 33, 1, 41, 9,  49, 17, 57, 25};

static const uint8_t des_e[48] = {32, 1,  2,  3,  4,  5,  4,  5,  6,  7,  8,  9,  8,  9,  10, 11,
                                  12, 13, 12, 13, 14, 15, 16, 17, 16, 17, 18, 19, 20, 21, 20, 21,
                                  22, 23, 24, 25, 24, 25, 26, 27, 28, 29, 28, 29, 30, 31, 32, 1};

static const uint8_t des_p[32] = {16, 7, 20, 21, 29, 12, 28, 17, 1,  15, 23, 26, 5,  18, 31, 10,
                                  2,  8, 24, 14, 32, 27, 3,  9,  19, 13, 30, 6,  22, 11, 4,  25};

static const uint8_t des_pc1[56] = {57, 49, 41, 33, 25, 17, 9,  1,  58, 50, 42, 34, 26, 18, 10, 2,  59, 51, 43,
                                    35, 27, 19, 11, 3,  60, 52, 44, 36, 63, 55, 47, 39, 31, 23, 15, 7,  62, 54,
                                    46, 38, 30, 22, 14, 6,  61, 53, 45, 37, 29, 21, 13, 5,  28, 20, 12, 4};

static const uint8_t des_pc2[48] = {14, 17, 11, 24, 1,  5,  3,  28, 15, 6,  21, 10, 23, 19, 12, 4,
                                    26, 8,  16, 7,  27, 20, 13, 2,  41, 52, 31, 37, 47, 55, 30, 40,
                                    51, 45, 33, 48, 44, 49, 39, 56, 34, 53, 46, 42, 50, 36, 29, 32};

static const uint8_t des_shifts[16] = {1, 1, 2, 2, 2, 2, 2, 2, 1, 2, 2, 2, 2, 2, 2, 1};

// clang-format off
static const uint8_t des_s[8][64] = {
    {
        14,  4, 13,  1,  2, 15, 11,  8,  3, 10,  6, 12,  5,  9,  0,  7,
         0, 15,  7,  4, 14,  2, 13,  1, 10,  6, 12, 11,  9,  5,  3,  8,
         4,  1, 14,  8, 13,  6,  2, 11, 15, 12,  9,  7,  3, 10,  5,  0,
        15, 12,  8,  2,  4,  9,  1,  7,  5, 11,  3, 14, 10,  0,  6, 13
    },
    {
        15,  1,  8, 14,  6, 11,  3,  4,  9,  7,  2, 13, 12,  0,  5, 10,
         3, 13,  4,  7, 15,  2,  8, 14, 12,  0,  1, 10,  6,  9, 11,  5,
         0, 14,  7, 11, 10,  4, 13,  1,  5,  8, 12,  6,  9,  3,  2, 15,
        13,  8, 10,  1,  3, 15,  4,  2, 11,  6,  7, 12,  0,  5, 14,  9
    },
    {
        10,  0,  9, 14,  6,  3, 15,  5,  1, 13, 12,  7, 11,  4,  2,  8,
        13,  7,  0,  9,  3,  4,  6, 10,  2,  8,  5, 14, 12, 11, 15,  1,
        13,  6,  4,  9,  8, 15,  3,  0, 11,  1,  2, 12,  5, 10, 14,  7,
         1, 10, 13,  0,  6,  9,  8,  7,  4, 15, 14,  3, 11,  5,  2, 12
    },
    {
         7, 13, 14,  3,  0,  6,  9, 10,  1,  2,  8,  5, 11, 12,  4, 15,
        13,  8, 11,  5,  6, 15,  0,  3,  4,  7,  2, 12,  1, 10, 14,  9,
        10,  6,  9,  0, 12, 11,  7, 13, 15,  1,  3, 14,  5,  2,  8,  4,
         3, 15,  0,  6, 10,  1, 13,  8,  9,  4,  5, 11, 12,  7,  2, 14
    },
    {
         2, 12,  4,  1,  7, 10, 11,  6,  8,  5,  3, 15, 13,  0, 14,  9,
        14, 11,  2, 12,  4,  7, 13,  1,  5,  0, 15, 10,  3,  9,  8,  6,
         4,  2,  1, 11, 10, 13,  7,  8, 15,  9, 12,  5,  6,  3,  0, 14,
        11,  8, 12,  7,  1, 14,  2, 13,  6, 15,  0,  9, 10,  4,  5,  3
    },
    {
        12,  1, 10, 15,  9,  2,  6,  8,  0, 13,  3,  4, 14,  7,  5, 11,
        10, 15,  4,  2,  7, 12,  9,  5,  6,  1, 13, 14,  0, 11,  3,  8,
         9, 14, 15,  5,  2,  8, 12,  3,  7,  0,  4, 10,  1, 13, 11,  6,
         4,  3,  2, 12,  9,  5, 15, 10, 11, 14,  1,  7,  6,  0,  8, 13
    },
    {
         4, 11,  2, 14, 15,  0,  8, 13,  3, 12,  9,  7,  5, 10,  6,  1,
        13,  0, 11,  7,  4,  9,  1, 10, 14,  3,  5, 12,  2, 15,  8,  6,
         1,  4, 11, 13, 12,  3,  7, 14, 10, 15,  6,  8,  0,  5,  9,  2,
         6, 11, 13,  8,  1,  4, 10,  7,  9,  5,  0, 15, 14,  2,  3, 12
    },
    {
        13,  2,  8,  4,  6, 15, 11,  1, 10,  9,  3, 14,  5,  0, 12,  7,
         1, 15, 13,  8, 10,  3,  7,  4, 12,  5,  6, 11,  0, 14,  9,  2,
         7, 11,  4,  1,  9, 12, 14,  2,  0,  6, 10, 13, 15,  3,  5,  8,
         2,  1, 14,  7,  4, 10,  8, 13, 15, 12,  9,  0,  3,  5,  6, 11
    }
};
// clang-format on

/** Bit i of the result, from the most significant, is bit table[i] of @p in, @p width bits wide. */
static uint64_t des_permute(uint64_t in, const uint8_t *table, int count, int width)
{
    uint64_t out = 0;

    for(int i = 0; i < count; i++) out = out << 1 | ((in >> (width - table[i])) & 1);

    return out;
}

static uint64_t des_load(const uint8_t *p)
{
    uint64_t v = 0;

    for(int i = 0; i < 8; i++) v = v << 8 | p[i];

    return v;
}

void smb_des_encrypt(const uint8_t key[8], const uint8_t in[8], uint8_t out[8])
{
    uint64_t cd = des_permute(des_load(key), des_pc1, 56, 64);
    uint32_t c = (uint32_t)(cd >> 28) & 0x0FFFFFFF, d = (uint32_t)cd & 0x0FFFFFFF;
    uint64_t block = des_permute(des_load(in), des_ip, 64, 64);
    uint32_t l = (uint32_t)(block >> 32), r = (uint32_t)block;

    for(int round = 0; round < 16; round++)
    {
        int n = des_shifts[round];

        c = ((c << n) | (c >> (28 - n))) & 0x0FFFFFFF;
        d = ((d << n) | (d >> (28 - n))) & 0x0FFFFFFF;

        uint64_t subkey = des_permute((uint64_t)c << 28 | d, des_pc2, 48, 56);
        uint64_t e      = des_permute(r, des_e, 48, 32) ^ subkey;
        uint32_t s      = 0;

        // Each S-box takes 6 bits: the outer two choose the row, the inner four the column.
        for(int box = 0; box < 8; box++)
        {
            unsigned six = (unsigned)(e >> (42 - 6 * box)) & 0x3F;

            s = s << 4 | des_s[box][((six & 0x20) >> 4 | (six & 1)) * 16 + ((six >> 1) & 0x0F)];
        }

        uint32_t f = (uint32_t)des_permute(s, des_p, 32, 32);
        uint32_t t = l ^ f;

        l = r;
        r = t;
    }

    block = des_permute((uint64_t)r << 32 | l, des_fp, 64, 64);

    for(int i = 7; i >= 0; i--)
    {
        out[i] = (uint8_t)block;
        block >>= 8;
    }
}

void smb_hmac_sha256(const void *key, size_t key_length, const void *data, size_t length, uint8_t digest[32])
{ mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), key, key_length, data, length, digest); }

void smb_aes_cmac(const uint8_t key[16], const void *data, size_t length, uint8_t mac[16])
{ mbedtls_cipher_cmac(mbedtls_cipher_info_from_type(MBEDTLS_CIPHER_AES_128_ECB), key, 128, data, length, mac); }

void smb_aes_ccm_encrypt(const uint8_t key[16], const uint8_t nonce[11], const void *aad, size_t aad_length, void *data,
                         size_t length, uint8_t tag[16])
{
    mbedtls_ccm_context ccm;

    mbedtls_ccm_init(&ccm);
    mbedtls_ccm_setkey(&ccm, MBEDTLS_CIPHER_ID_AES, key, 128);
    mbedtls_ccm_encrypt_and_tag(&ccm, length, nonce, 11, aad, aad_length, data, data, tag, 16);
    mbedtls_ccm_free(&ccm);
}

bool smb_aes_ccm_decrypt(const uint8_t key[16], const uint8_t nonce[11], const void *aad, size_t aad_length, void *data,
                         size_t length, const uint8_t tag[16])
{
    mbedtls_ccm_context ccm;

    mbedtls_ccm_init(&ccm);
    mbedtls_ccm_setkey(&ccm, MBEDTLS_CIPHER_ID_AES, key, 128);

    int r = mbedtls_ccm_auth_decrypt(&ccm, length, nonce, 11, aad, aad_length, data, data, tag, 16);

    mbedtls_ccm_free(&ccm);
    return r == 0;
}

void smb_aes_gcm_encrypt(const uint8_t key[16], const uint8_t nonce[12], const void *aad, size_t aad_length, void *data,
                         size_t length, uint8_t tag[16])
{
    mbedtls_gcm_context gcm;

    mbedtls_gcm_init(&gcm);
    mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, key, 128);
    mbedtls_gcm_crypt_and_tag(&gcm, MBEDTLS_GCM_ENCRYPT, length, nonce, 12, aad, aad_length, data, data, 16, tag);
    mbedtls_gcm_free(&gcm);
}

bool smb_aes_gcm_decrypt(const uint8_t key[16], const uint8_t nonce[12], const void *aad, size_t aad_length, void *data,
                         size_t length, const uint8_t tag[16])
{
    mbedtls_gcm_context gcm;

    mbedtls_gcm_init(&gcm);
    mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, key, 128);

    int r = mbedtls_gcm_auth_decrypt(&gcm, length, nonce, 12, aad, aad_length, tag, 16, data, data);

    mbedtls_gcm_free(&gcm);
    return r == 0;
}

void smb_preauth_update(uint8_t hash[64], const void *message, size_t length)
{
    mbedtls_sha512_context sha;

    mbedtls_sha512_init(&sha);
    mbedtls_sha512_starts(&sha, 0);
    mbedtls_sha512_update(&sha, hash, 64);
    mbedtls_sha512_update(&sha, message, length);
    mbedtls_sha512_finish(&sha, hash);
    mbedtls_sha512_free(&sha);
}

void smb_kdf(const uint8_t key[16], const char *label, size_t label_length, const char *context, size_t context_length,
             uint8_t out[16])
{
    // The counter, 1; the label; a zero; the context; and the length wanted in bits, 128: all big-endian.
    uint8_t input[4 + 64 + 1 + 64 + 4] = {0, 0, 0, 1};
    size_t  at                         = 4;
    uint8_t digest[32];

    if(label_length > 64 || context_length > 64) label_length = context_length = 0;

    base_memcpy(input + at, label, label_length);
    at += label_length;
    input[at++] = 0;
    base_memcpy(input + at, context, context_length);
    at += context_length;
    input[at++] = 0;
    input[at++] = 0;
    input[at++] = 0;
    input[at++] = 128;

    smb_hmac_sha256(key, 16, input, at, digest);
    base_memcpy(out, digest, 16);
}