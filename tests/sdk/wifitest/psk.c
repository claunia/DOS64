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
 * @file psk.c
 * @brief WIFITEST's PSK of a passphrase: SHA-1 (FIPS 180-4), HMAC (RFC 2104) and PBKDF2 (RFC 8018), as IEEE
 * 802.11-2020 J.4.1 makes WPA2's PSK of a passphrase and the network's name.
 */

#include "psk.h"

#include <string.h>

static uint32_t rol(uint32_t x, unsigned n) { return x << n | x >> (32 - n); }

/** One 64-byte block into the state @p h. */
static void sha1_block(uint32_t h[5], const uint8_t *block)
{
    uint32_t w[80];

    for(unsigned i = 0; i < 16; i++)
        w[i] = (uint32_t)block[4 * i] << 24 | (uint32_t)block[4 * i + 1] << 16 | (uint32_t)block[4 * i + 2] << 8 |
               block[4 * i + 3];

    for(unsigned i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);

    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];

    for(unsigned i = 0; i < 80; i++)
    {
        uint32_t f, k;

        if(i < 20)
        {
            f = (b & c) | (~b & d);
            k = 0x5A827999;
        }
        else if(i < 40)
        {
            f = b ^ c ^ d;
            k = 0x6ED9EBA1;
        }
        else if(i < 60)
        {
            f = (b & c) | (b & d) | (c & d);
            k = 0x8F1BBCDC;
        }
        else
        {
            f = b ^ c ^ d;
            k = 0xCA62C1D6;
        }

        uint32_t t = rol(a, 5) + f + e + k + w[i];

        e = d;
        d = c;
        c = rol(b, 30);
        b = a;
        a = t;
    }

    h[0] += a;
    h[1] += b;
    h[2] += c;
    h[3] += d;
    h[4] += e;
}

/** SHA-1 of two pieces one after the other, as HMAC hashes its padded key and its message. */
static void sha1_two(const uint8_t *a, size_t a_length, const uint8_t *b, size_t b_length, uint8_t digest[20])
{
    uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    uint8_t  block[64];
    size_t   used = 0, total = a_length + b_length;

    for(size_t i = 0; i < total; i++)
    {
        block[used++] = i < a_length ? a[i] : b[i - a_length];

        if(used == 64)
        {
            sha1_block(h, block);
            used = 0;
        }
    }

    // The padding: 80h, zeros, and the length in bits, big-endian, in the last 8 bytes of a block.
    block[used++] = 0x80;

    if(used > 56)
    {
        memset(block + used, 0, 64 - used);
        sha1_block(h, block);
        used = 0;
    }

    memset(block + used, 0, 56 - used);

    uint64_t bits = (uint64_t)total * 8;

    for(unsigned i = 0; i < 8; i++) block[56 + i] = (uint8_t)(bits >> (56 - 8 * i));

    sha1_block(h, block);

    for(unsigned i = 0; i < 20; i++) digest[i] = (uint8_t)(h[i / 4] >> (24 - 8 * (i % 4)));
}

void wifitest_sha1(const uint8_t *data, size_t length, uint8_t digest[20]) { sha1_two(data, length, NULL, 0, digest); }

/** HMAC-SHA1 of @p message with @p key, of at most 64 bytes, as the passphrase always is. */
static void hmac_sha1(const uint8_t *key, size_t key_length, const uint8_t *message, size_t length, uint8_t mac[20])
{
    uint8_t pad[64], inner[20];

    for(unsigned i = 0; i < 64; i++) pad[i] = (uint8_t)((i < key_length ? key[i] : 0) ^ 0x36);

    sha1_two(pad, 64, message, length, inner);

    for(unsigned i = 0; i < 64; i++) pad[i] ^= 0x36 ^ 0x5C;

    sha1_two(pad, 64, inner, 20, mac);
}

bool wifitest_psk(const char *passphrase, size_t length, const uint8_t *ssid, size_t ssid_length,
                  uint8_t psk[WIFITEST_PSK_LENGTH])
{
    if(length < 8 || length > 63 || ssid_length < 1 || ssid_length > 32) return false;

    const uint8_t *key = (const uint8_t *)passphrase;

    // Two blocks of PBKDF2: the first 20 bytes, then 12 of the second.
    for(uint8_t block = 1; block <= 2; block++)
    {
        uint8_t salt[36], u[20], t[20];

        memcpy(salt, ssid, ssid_length);
        salt[ssid_length]     = 0;
        salt[ssid_length + 1] = 0;
        salt[ssid_length + 2] = 0;
        salt[ssid_length + 3] = block;
        hmac_sha1(key, length, salt, ssid_length + 4, u);
        memcpy(t, u, sizeof(t));

        for(unsigned i = 1; i < 4096; i++)
        {
            hmac_sha1(key, length, u, sizeof(u), u);

            for(unsigned j = 0; j < 20; j++) t[j] ^= u[j];
        }

        memcpy(psk + (block - 1) * 20, t, block == 1 ? 20 : WIFITEST_PSK_LENGTH - 20);
    }

    return true;
}

void wifitest_psk_hex(const uint8_t psk[WIFITEST_PSK_LENGTH], char hex[2 * WIFITEST_PSK_LENGTH + 1])
{
    static const char digits[] = "0123456789ABCDEF";

    for(unsigned i = 0; i < WIFITEST_PSK_LENGTH; i++)
    {
        hex[2 * i]     = digits[psk[i] >> 4];
        hex[2 * i + 1] = digits[psk[i] & 15];
    }

    hex[2 * WIFITEST_PSK_LENGTH] = 0;
}