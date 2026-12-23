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
 * @file smpcrypto.c
 * @brief Bluetooth's pairing cryptography on mbedTLS (D358, D371): SMP's toolbox, Secure Simple Pairing's functions,
 * and P-256.
 *
 * The only file of the Bluetooth layer that includes mbedTLS: in the kernel it is built with the kernel's
 * configuration of it, net/wifi/mbedtls/config.h, the 802.11 layer's, and in the unit tests with the host's whole
 * mbedTLS. Messages are put together most significant byte first, as the specification writes them, from values kept
 * least significant byte first; intermediate keys are wiped before they go out of scope. Points' coordinates are
 * reached as sae.c reaches them, through mbedTLS's private members.
 */

#define MBEDTLS_ALLOW_PRIVATE_ACCESS

#include <base/string.h>
#include <mbedtls/aes.h>
#include <mbedtls/cmac.h>
#include <mbedtls/ecp.h>
#include <mbedtls/md.h>
#include <mbedtls/platform_util.h>
#include <mbedtls/sha256.h>

#include "smpcrypto.h"

const uint8_t smp_debug_private_key[SMP_P256_SIZE] = {0xBD, 0x1A, 0x3C, 0xCD, 0xA6, 0xB8, 0x99, 0x58, 0x99, 0xB7, 0x40,
                                                      0xEB, 0x7B, 0x60, 0xFF, 0x4A, 0x50, 0x3F, 0x10, 0xD2, 0xE3, 0xB3,
                                                      0xC9, 0x74, 0x38, 0x5F, 0xC5, 0xA3, 0xD4, 0xF6, 0x49, 0x3F};

const uint8_t smp_debug_public_key[SMP_PUBLIC_SIZE] = {
    0xE6, 0x9D, 0x35, 0x0E, 0x48, 0x01, 0x03, 0xCC, 0xDB, 0xFD, 0xF4, 0xAC, 0x11, 0x91, 0xF4, 0xEF,
    0xB9, 0xA5, 0xF9, 0xE9, 0xA7, 0x83, 0x2C, 0x5E, 0x2C, 0xBE, 0x97, 0xF2, 0xD2, 0x03, 0xB0, 0x20,
    0x8B, 0xD2, 0x89, 0x15, 0xD0, 0x8E, 0x1C, 0x74, 0x24, 0x30, 0xED, 0x8F, 0xC2, 0x45, 0x63, 0x76,
    0x5C, 0x15, 0x52, 0x5A, 0xBF, 0x9A, 0x32, 0x63, 0x6D, 0xEB, 0x2A, 0x65, 0x49, 0x9C, 0x80, 0xDC};

/** f5's SALT, most significant byte first (2.2.7). */
static const uint8_t f5_salt[SMP_KEY_SIZE] = {0x6C, 0x88, 0x83, 0x91, 0xAA, 0xF5, 0xA5, 0x38,
                                              0x60, 0x37, 0x0B, 0xDB, 0x5A, 0x60, 0x83, 0xBE};

/** Copies @p length bytes of @p in to @p out, the last first: from least significant first to most, or back. */
static void reverse(uint8_t *out, const uint8_t *in, size_t length)
{
    for(size_t i = 0; i < length; i++) out[i] = in[length - 1 - i];
}

/** A 32-bit number, most significant byte first. */
static void put_be32(uint8_t *out, uint32_t value)
{
    out[0] = (uint8_t)(value >> 24);
    out[1] = (uint8_t)(value >> 16);
    out[2] = (uint8_t)(value >> 8);
    out[3] = (uint8_t)value;
}

/** An address with its type, 56 bits, most significant byte first: the type's octet (1 if random), the address. */
static void put_typed_address(uint8_t *out, bool random, const uint8_t address[6])
{
    out[0] = random ? 1 : 0;
    reverse(out + 1, address, 6);
}

bool smp_e(const uint8_t key[SMP_KEY_SIZE], const uint8_t in[SMP_KEY_SIZE], uint8_t out[SMP_KEY_SIZE])
{
    mbedtls_aes_context aes;
    uint8_t             k[SMP_KEY_SIZE], block[SMP_KEY_SIZE];
    int                 e;

    reverse(k, key, SMP_KEY_SIZE);
    reverse(block, in, SMP_KEY_SIZE);
    mbedtls_aes_init(&aes);
    e = mbedtls_aes_setkey_enc(&aes, k, 128);

    if(!e) e = mbedtls_aes_crypt_ecb(&aes, MBEDTLS_AES_ENCRYPT, block, block);

    if(!e) reverse(out, block, SMP_KEY_SIZE);

    mbedtls_aes_free(&aes);
    mbedtls_platform_zeroize(k, sizeof(k));
    mbedtls_platform_zeroize(block, sizeof(block));
    return !e;
}

bool smp_ah(const uint8_t irk[SMP_KEY_SIZE], const uint8_t r[3], uint8_t out[3])
{
    uint8_t padded[SMP_KEY_SIZE] = {0}, hash[SMP_KEY_SIZE];

    // r' = padding || r: r is the 24 least significant bits.
    base_memcpy(padded, r, 3);

    if(!smp_e(irk, padded, hash)) return false;

    base_memcpy(out, hash, 3);
    return true;
}

bool smp_c1(const uint8_t k[SMP_KEY_SIZE], const uint8_t r[SMP_KEY_SIZE], const uint8_t preq[7], const uint8_t pres[7],
            bool iat, const uint8_t ia[6], bool rat, const uint8_t ra[6], uint8_t out[SMP_KEY_SIZE])
{
    uint8_t p1[SMP_KEY_SIZE], p2[SMP_KEY_SIZE] = {0}, block[SMP_KEY_SIZE];
    bool    ok;

    // p1 = pres || preq || rat' || iat', iat' its least significant octet; p2 = padding || ia || ra.
    p1[0] = iat ? 1 : 0;
    p1[1] = rat ? 1 : 0;
    base_memcpy(p1 + 2, preq, 7);
    base_memcpy(p1 + 9, pres, 7);
    base_memcpy(p2, ra, 6);
    base_memcpy(p2 + 6, ia, 6);

    for(int i = 0; i < SMP_KEY_SIZE; i++) block[i] = r[i] ^ p1[i];

    ok = smp_e(k, block, block);

    for(int i = 0; i < SMP_KEY_SIZE; i++) block[i] ^= p2[i];

    ok = ok && smp_e(k, block, out);
    mbedtls_platform_zeroize(block, sizeof(block));
    return ok;
}

bool smp_s1(const uint8_t k[SMP_KEY_SIZE], const uint8_t r1[SMP_KEY_SIZE], const uint8_t r2[SMP_KEY_SIZE],
            uint8_t out[SMP_KEY_SIZE])
{
    uint8_t r[SMP_KEY_SIZE];
    bool    ok;

    // r' = r1' || r2', the 64 least significant bits of each, r2' the least significant half.
    base_memcpy(r, r2, 8);
    base_memcpy(r + 8, r1, 8);
    ok = smp_e(k, r, out);
    mbedtls_platform_zeroize(r, sizeof(r));
    return ok;
}

bool smp_aes_cmac(const uint8_t key[SMP_KEY_SIZE], const uint8_t *message, size_t length, uint8_t out[SMP_KEY_SIZE])
{
    const mbedtls_cipher_info_t *aes = mbedtls_cipher_info_from_type(MBEDTLS_CIPHER_AES_128_ECB);

    return aes && !mbedtls_cipher_cmac(aes, key, 128, message, length, out);
}

/** AES-CMAC under a key kept least significant byte first, its MAC given back so too. */
static bool cmac(const uint8_t key[SMP_KEY_SIZE], const uint8_t *message, size_t length, uint8_t out[SMP_KEY_SIZE])
{
    uint8_t k[SMP_KEY_SIZE], mac[SMP_KEY_SIZE];
    bool    ok;

    reverse(k, key, SMP_KEY_SIZE);
    ok = smp_aes_cmac(k, message, length, mac);

    if(ok) reverse(out, mac, SMP_KEY_SIZE);

    mbedtls_platform_zeroize(k, sizeof(k));
    mbedtls_platform_zeroize(mac, sizeof(mac));
    return ok;
}

bool smp_f4(const uint8_t u[SMP_P256_SIZE], const uint8_t v[SMP_P256_SIZE], const uint8_t x[SMP_KEY_SIZE], uint8_t z,
            uint8_t out[SMP_KEY_SIZE])
{
    uint8_t m[2 * SMP_P256_SIZE + 1];

    // U || V || Z.
    reverse(m, u, SMP_P256_SIZE);
    reverse(m + SMP_P256_SIZE, v, SMP_P256_SIZE);
    m[2 * SMP_P256_SIZE] = z;
    return cmac(x, m, sizeof(m), out);
}

bool smp_f5(const uint8_t w[SMP_P256_SIZE], const uint8_t n1[SMP_KEY_SIZE], const uint8_t n2[SMP_KEY_SIZE],
            bool a1_random, const uint8_t a1[6], bool a2_random, const uint8_t a2[6], uint8_t mac_key[SMP_KEY_SIZE],
            uint8_t ltk[SMP_KEY_SIZE])
{
    uint8_t dhkey[SMP_P256_SIZE], t[SMP_KEY_SIZE], m[1 + 4 + 2 * SMP_KEY_SIZE + 2 * 7 + 2], mac[SMP_KEY_SIZE];
    bool    ok;

    // T = AES-CMAC_SALT(W).
    reverse(dhkey, w, SMP_P256_SIZE);
    ok = smp_aes_cmac(f5_salt, dhkey, sizeof(dhkey), t);

    // Counter || keyID || N1 || N2 || A1 || A2 || Length = 256: Counter 0 gives MacKey, 1 the LTK.
    put_be32(m + 1, SMP_KEYID_BTLE);
    reverse(m + 5, n1, SMP_KEY_SIZE);
    reverse(m + 21, n2, SMP_KEY_SIZE);
    put_typed_address(m + 37, a1_random, a1);
    put_typed_address(m + 44, a2_random, a2);
    m[51] = 0x01;
    m[52] = 0x00;

    m[0] = 0;
    ok   = ok && smp_aes_cmac(t, m, sizeof(m), mac);

    if(ok) reverse(mac_key, mac, SMP_KEY_SIZE);

    m[0] = 1;
    ok   = ok && smp_aes_cmac(t, m, sizeof(m), mac);

    if(ok) reverse(ltk, mac, SMP_KEY_SIZE);

    mbedtls_platform_zeroize(dhkey, sizeof(dhkey));
    mbedtls_platform_zeroize(t, sizeof(t));
    mbedtls_platform_zeroize(mac, sizeof(mac));
    return ok;
}

bool smp_f6(const uint8_t w[SMP_KEY_SIZE], const uint8_t n1[SMP_KEY_SIZE], const uint8_t n2[SMP_KEY_SIZE],
            const uint8_t r[SMP_KEY_SIZE], const uint8_t iocap[3], bool a1_random, const uint8_t a1[6], bool a2_random,
            const uint8_t a2[6], uint8_t out[SMP_KEY_SIZE])
{
    uint8_t m[3 * SMP_KEY_SIZE + 3 + 2 * 7];

    // N1 || N2 || R || IOcap || A1 || A2; IOcap's most significant octet is AuthReq, its least the IO capability.
    reverse(m, n1, SMP_KEY_SIZE);
    reverse(m + 16, n2, SMP_KEY_SIZE);
    reverse(m + 32, r, SMP_KEY_SIZE);
    reverse(m + 48, iocap, 3);
    put_typed_address(m + 51, a1_random, a1);
    put_typed_address(m + 58, a2_random, a2);
    return cmac(w, m, sizeof(m), out);
}

bool smp_g2(const uint8_t u[SMP_P256_SIZE], const uint8_t v[SMP_P256_SIZE], const uint8_t x[SMP_KEY_SIZE],
            const uint8_t y[SMP_KEY_SIZE], uint32_t *out)
{
    uint8_t m[2 * SMP_P256_SIZE + SMP_KEY_SIZE], mac[SMP_KEY_SIZE];

    // U || V || Y, the MAC's 32 least significant bits.
    reverse(m, u, SMP_P256_SIZE);
    reverse(m + SMP_P256_SIZE, v, SMP_P256_SIZE);
    reverse(m + 2 * SMP_P256_SIZE, y, SMP_KEY_SIZE);

    if(!cmac(x, m, sizeof(m), mac)) return false;

    *out = (uint32_t)mac[0] | (uint32_t)mac[1] << 8 | (uint32_t)mac[2] << 16 | (uint32_t)mac[3] << 24;
    return true;
}

bool smp_h6(const uint8_t w[SMP_KEY_SIZE], uint32_t key_id, uint8_t out[SMP_KEY_SIZE])
{
    uint8_t m[4];

    put_be32(m, key_id);
    return cmac(w, m, sizeof(m), out);
}

bool smp_h7(uint32_t salt, const uint8_t w[SMP_KEY_SIZE], uint8_t out[SMP_KEY_SIZE])
{
    uint8_t key[SMP_KEY_SIZE] = {0}, m[SMP_KEY_SIZE], mac[SMP_KEY_SIZE];
    bool    ok;

    put_be32(key + 12, salt);
    reverse(m, w, SMP_KEY_SIZE);
    ok = smp_aes_cmac(key, m, sizeof(m), mac);

    if(ok) reverse(out, mac, SMP_KEY_SIZE);

    mbedtls_platform_zeroize(m, sizeof(m));
    mbedtls_platform_zeroize(mac, sizeof(mac));
    return ok;
}

/** The two conversions of 2.4.2.4 and 2.4.2.5: h7 or h6 with @p temporary, then h6 with @p key_id. */
static bool convert(const uint8_t key[SMP_KEY_SIZE], bool ct2, uint32_t temporary, uint32_t key_id,
                    uint8_t out[SMP_KEY_SIZE])
{
    uint8_t intermediate[SMP_KEY_SIZE];
    bool    ok = ct2 ? smp_h7(temporary, key, intermediate) : smp_h6(key, temporary, intermediate);

    ok = ok && smp_h6(intermediate, key_id, out);
    mbedtls_platform_zeroize(intermediate, sizeof(intermediate));
    return ok;
}

bool smp_ltk_to_link_key(const uint8_t ltk[SMP_KEY_SIZE], bool ct2, uint8_t out[SMP_KEY_SIZE])
{ return convert(ltk, ct2, SMP_KEYID_TMP1, SMP_KEYID_LEBR, out); }

bool smp_link_key_to_ltk(const uint8_t link_key[SMP_KEY_SIZE], bool ct2, uint8_t out[SMP_KEY_SIZE])
{ return convert(link_key, ct2, SMP_KEYID_TMP2, SMP_KEYID_BRLE, out); }

/** HMAC-SHA-256 of @p message under @p key, both byte strings, cut to its 128 most significant bits, given back least
 * significant byte first. */
static bool hmac128(const uint8_t *key, size_t key_length, const uint8_t *message, size_t length,
                    uint8_t out[SMP_KEY_SIZE])
{
    const mbedtls_md_info_t *sha256 = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    uint8_t                  mac[32];
    bool                     ok = sha256 && !mbedtls_md_hmac(sha256, key, key_length, message, length, mac);

    if(ok) reverse(out, mac, SMP_KEY_SIZE);

    mbedtls_platform_zeroize(mac, sizeof(mac));
    return ok;
}

bool ssp_f1(const uint8_t u[SMP_P256_SIZE], const uint8_t v[SMP_P256_SIZE], const uint8_t x[SMP_KEY_SIZE], uint8_t z,
            uint8_t out[SMP_KEY_SIZE])
{
    uint8_t key[SMP_KEY_SIZE], m[2 * SMP_P256_SIZE + 1];
    bool    ok;

    // HMAC-SHA-256_X(U || V || Z) / 2^128.
    reverse(key, x, SMP_KEY_SIZE);
    reverse(m, u, SMP_P256_SIZE);
    reverse(m + SMP_P256_SIZE, v, SMP_P256_SIZE);
    m[2 * SMP_P256_SIZE] = z;
    ok                   = hmac128(key, sizeof(key), m, sizeof(m), out);
    mbedtls_platform_zeroize(key, sizeof(key));
    return ok;
}

bool ssp_g(const uint8_t u[SMP_P256_SIZE], const uint8_t v[SMP_P256_SIZE], const uint8_t x[SMP_KEY_SIZE],
           const uint8_t y[SMP_KEY_SIZE], uint32_t *out)
{
    uint8_t m[2 * SMP_P256_SIZE + 2 * SMP_KEY_SIZE], hash[32];

    // SHA-256(U || V || X || Y) mod 2^32.
    reverse(m, u, SMP_P256_SIZE);
    reverse(m + SMP_P256_SIZE, v, SMP_P256_SIZE);
    reverse(m + 2 * SMP_P256_SIZE, x, SMP_KEY_SIZE);
    reverse(m + 2 * SMP_P256_SIZE + SMP_KEY_SIZE, y, SMP_KEY_SIZE);

    if(mbedtls_sha256(m, sizeof(m), hash, 0)) return false;

    *out = (uint32_t)hash[28] << 24 | (uint32_t)hash[29] << 16 | (uint32_t)hash[30] << 8 | (uint32_t)hash[31];
    return true;
}

bool ssp_f2(const uint8_t w[SMP_P256_SIZE], const uint8_t n1[SMP_KEY_SIZE], const uint8_t n2[SMP_KEY_SIZE],
            uint32_t key_id, const uint8_t a1[6], const uint8_t a2[6], uint8_t out[SMP_KEY_SIZE])
{
    uint8_t key[SMP_P256_SIZE], m[2 * SMP_KEY_SIZE + 4 + 2 * 6];
    bool    ok;

    // HMAC-SHA-256_W(N1 || N2 || keyID || A1 || A2) / 2^128.
    reverse(key, w, SMP_P256_SIZE);
    reverse(m, n1, SMP_KEY_SIZE);
    reverse(m + 16, n2, SMP_KEY_SIZE);
    put_be32(m + 32, key_id);
    reverse(m + 36, a1, 6);
    reverse(m + 42, a2, 6);
    ok = hmac128(key, sizeof(key), m, sizeof(m), out);
    mbedtls_platform_zeroize(key, sizeof(key));
    return ok;
}

bool ssp_f3(const uint8_t w[SMP_P256_SIZE], const uint8_t n1[SMP_KEY_SIZE], const uint8_t n2[SMP_KEY_SIZE],
            const uint8_t r[SMP_KEY_SIZE], const uint8_t iocap[3], const uint8_t a1[6], const uint8_t a2[6],
            uint8_t out[SMP_KEY_SIZE])
{
    uint8_t key[SMP_P256_SIZE], m[3 * SMP_KEY_SIZE + 3 + 2 * 6];
    bool    ok;

    // HMAC-SHA-256_W(N1 || N2 || R || IOcap || A1 || A2) / 2^128.
    reverse(key, w, SMP_P256_SIZE);
    reverse(m, n1, SMP_KEY_SIZE);
    reverse(m + 16, n2, SMP_KEY_SIZE);
    reverse(m + 32, r, SMP_KEY_SIZE);
    reverse(m + 48, iocap, 3);
    reverse(m + 51, a1, 6);
    reverse(m + 57, a2, 6);
    ok = hmac128(key, sizeof(key), m, sizeof(m), out);
    mbedtls_platform_zeroize(key, sizeof(key));
    return ok;
}

/** What mbedTLS's blinding asks of the caller's random source. */
typedef struct
{
    smp_random *random;
    void       *context;
} rng;

static int rng_bytes(void *context, unsigned char *out, size_t length)
{
    rng *r = context;

    r->random(r->context, out, length);
    return 0;
}

/** Reads a public key, X then Y each least significant byte first, into @p point, its Z 1. */
static int read_point(mbedtls_ecp_point *point, const uint8_t public_key[SMP_PUBLIC_SIZE])
{
    int e = mbedtls_mpi_read_binary_le(&point->X, public_key, SMP_P256_SIZE);

    if(!e) e = mbedtls_mpi_read_binary_le(&point->Y, public_key + SMP_P256_SIZE, SMP_P256_SIZE);

    if(!e) e = mbedtls_mpi_lset(&point->Z, 1);

    return e;
}

bool smp_p256_is_debug(const uint8_t public_key[SMP_PUBLIC_SIZE])
{ return !base_memcmp(public_key, smp_debug_public_key, SMP_PUBLIC_SIZE); }

bool smp_p256_valid(const uint8_t public_key[SMP_PUBLIC_SIZE])
{
    mbedtls_ecp_group group;
    mbedtls_ecp_point point;
    int               e;

    mbedtls_ecp_group_init(&group);
    mbedtls_ecp_point_init(&point);
    e = mbedtls_ecp_group_load(&group, MBEDTLS_ECP_DP_SECP256R1);

    // Both coordinates of [0, p - 1] and y^2 = x^3 - 3x + b modulo p.
    if(!e) e = read_point(&point, public_key);

    if(!e) e = mbedtls_ecp_check_pubkey(&group, &point);

    mbedtls_ecp_point_free(&point);
    mbedtls_ecp_group_free(&group);
    return !e;
}

/** The public key of @p d: d times the generator, written X then Y, least significant byte first. */
static int public_of(mbedtls_ecp_group *group, const mbedtls_mpi *d, rng *r, uint8_t public_key[SMP_PUBLIC_SIZE])
{
    mbedtls_ecp_point q;
    int               e;

    mbedtls_ecp_point_init(&q);
    e = mbedtls_ecp_mul(group, &q, d, &group->G, rng_bytes, r);

    if(!e) e = mbedtls_mpi_write_binary_le(&q.X, public_key, SMP_P256_SIZE);

    if(!e) e = mbedtls_mpi_write_binary_le(&q.Y, public_key + SMP_P256_SIZE, SMP_P256_SIZE);

    mbedtls_ecp_point_free(&q);
    return e;
}

bool smp_p256_public_key(const uint8_t private_key[SMP_P256_SIZE], smp_random *random, void *context,
                         uint8_t public_key[SMP_PUBLIC_SIZE])
{
    mbedtls_ecp_group group;
    mbedtls_mpi       d;
    rng               r = {random, context};
    int               e;

    mbedtls_ecp_group_init(&group);
    mbedtls_mpi_init(&d);
    e = mbedtls_ecp_group_load(&group, MBEDTLS_ECP_DP_SECP256R1);

    if(!e) e = mbedtls_mpi_read_binary_le(&d, private_key, SMP_P256_SIZE);

    if(!e) e = mbedtls_ecp_check_privkey(&group, &d);

    if(!e) e = public_of(&group, &d, &r, public_key);

    mbedtls_mpi_free(&d);
    mbedtls_ecp_group_free(&group);
    return !e;
}

bool smp_p256_generate(smp_random *random, void *context, uint8_t private_key[SMP_P256_SIZE],
                       uint8_t public_key[SMP_PUBLIC_SIZE])
{
    mbedtls_ecp_group group;
    mbedtls_mpi       d;
    rng               r = {random, context};
    int               e;

    mbedtls_ecp_group_init(&group);
    mbedtls_mpi_init(&d);
    e = mbedtls_ecp_group_load(&group, MBEDTLS_ECP_DP_SECP256R1);

    // A private key of [1, n - 1], drawn again while it is not.
    if(!e) e = mbedtls_ecp_gen_privkey(&group, &d, rng_bytes, &r);

    if(!e) e = mbedtls_mpi_write_binary_le(&d, private_key, SMP_P256_SIZE);

    if(!e) e = public_of(&group, &d, &r, public_key);

    if(e) mbedtls_platform_zeroize(private_key, SMP_P256_SIZE);

    mbedtls_mpi_free(&d);
    mbedtls_ecp_group_free(&group);
    return !e;
}

bool smp_p256_dhkey(const uint8_t private_key[SMP_P256_SIZE], const uint8_t public_key[SMP_PUBLIC_SIZE],
                    smp_random *random, void *context, uint8_t dhkey[SMP_P256_SIZE])
{
    mbedtls_ecp_group group;
    mbedtls_ecp_point peer, shared;
    mbedtls_mpi       d;
    rng               r = {random, context};
    int               e;

    mbedtls_ecp_group_init(&group);
    mbedtls_ecp_point_init(&peer);
    mbedtls_ecp_point_init(&shared);
    mbedtls_mpi_init(&d);
    e = mbedtls_ecp_group_load(&group, MBEDTLS_ECP_DP_SECP256R1);

    // The peer's key is checked to be on the curve before it is used, which the "Invalid Curve" attack relies on
    // not being done: a point of another curve would leak the private key a little at each pairing.
    if(!e) e = read_point(&peer, public_key);

    if(!e) e = mbedtls_ecp_check_pubkey(&group, &peer);

    if(!e) e = mbedtls_mpi_read_binary_le(&d, private_key, SMP_P256_SIZE);

    if(!e) e = mbedtls_ecp_check_privkey(&group, &d);

    if(!e) e = mbedtls_ecp_mul(&group, &shared, &d, &peer, rng_bytes, &r);

    if(!e && mbedtls_ecp_is_zero(&shared)) e = MBEDTLS_ERR_ECP_INVALID_KEY;

    if(!e) e = mbedtls_mpi_write_binary_le(&shared.X, dhkey, SMP_P256_SIZE);

    mbedtls_mpi_free(&d);
    mbedtls_ecp_point_free(&shared);
    mbedtls_ecp_point_free(&peer);
    mbedtls_ecp_group_free(&group);
    return !e;
}

bool smp_p256_reflected(const uint8_t ours[SMP_PUBLIC_SIZE], const uint8_t theirs[SMP_PUBLIC_SIZE])
{ return !base_memcmp(ours, theirs, SMP_P256_SIZE) && !smp_p256_is_debug(ours) && !smp_p256_is_debug(theirs); }