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
 * @file sae.c
 * @brief The 802.11 layer's SAE for group 19, NIST's P-256, on mbedTLS's bignums and elliptic curves (D295).
 *
 * Written from IEEE 802.11-2020 12.4. Like crypto.c, it includes mbedTLS, and is built with the kernel's configuration
 * of it, or the host's whole mbedTLS in the unit tests. Where the standard asks for constant time, as far as mbedTLS
 * gives it: hunting and pecking always does its WIFI_SAE_ROUNDS rounds, keeps the first point found with masks rather
 * than branches, and blinds its quadratic residue test with a random square and a known residue or non-residue;
 * hash-to-element selects its values with mbedTLS's constant-time assignment; scalar multiplications are mbedTLS's,
 * which randomise their projective coordinates, and powers are its constant-time exponentiation. Nothing is logged.
 */

// A point's coordinates are mbedTLS's private fields; SAE reads and writes them, as hostap does.
#define MBEDTLS_ALLOW_PRIVATE_ACCESS

#include <base/string.h>
#include <mbedtls/bignum.h>
#include <mbedtls/ecp.h>
#include <net/sae.h>
#include <net/wpa.h>

#define HASH 32  ///< SHA-256's output: group 19's hash.

/** The curve, and the constants its arithmetic needs. */
typedef struct
{
    mbedtls_ecp_group group;
    mbedtls_mpi       a;       ///< -3, as p - 3: mbedTLS leaves P-256's A unset.
    mbedtls_mpi       half;    ///< (p - 1) / 2: Legendre's symbol.
    mbedtls_mpi       root;    ///< (p + 1) / 4: a square root, as p = 3 modulo 4.
    mbedtls_mpi       invert;  ///< p - 2: an inverse, by Fermat.
} curve;

typedef struct
{
    wifi_sae_random *random;
    void            *context;
} rng;

static int rng_bytes(void *context, unsigned char *out, size_t length)
{
    rng *r = context;

    r->random(r->context, out, length);
    return 0;
}

static void curve_free(curve *c)
{
    mbedtls_ecp_group_free(&c->group);
    mbedtls_mpi_free(&c->a);
    mbedtls_mpi_free(&c->half);
    mbedtls_mpi_free(&c->root);
    mbedtls_mpi_free(&c->invert);
}

static bool curve_load(curve *c)
{
    mbedtls_ecp_group_init(&c->group);
    mbedtls_mpi_init(&c->a);
    mbedtls_mpi_init(&c->half);
    mbedtls_mpi_init(&c->root);
    mbedtls_mpi_init(&c->invert);

    int r = mbedtls_ecp_group_load(&c->group, MBEDTLS_ECP_DP_SECP256R1);

    if(!r) r = mbedtls_mpi_sub_int(&c->a, &c->group.P, 3);
    if(!r) r = mbedtls_mpi_sub_int(&c->half, &c->group.P, 1);
    if(!r) r = mbedtls_mpi_shift_r(&c->half, 1);
    if(!r) r = mbedtls_mpi_add_int(&c->root, &c->group.P, 1);
    if(!r) r = mbedtls_mpi_shift_r(&c->root, 2);
    if(!r) r = mbedtls_mpi_sub_int(&c->invert, &c->group.P, 2);

    if(r) curve_free(c);

    return r == 0;
}

/** X = A * B modulo p. */
static int mul_mod(const curve *c, mbedtls_mpi *x, const mbedtls_mpi *a, const mbedtls_mpi *b)
{
    int r = mbedtls_mpi_mul_mpi(x, a, b);

    return r ? r : mbedtls_mpi_mod_mpi(x, x, &c->group.P);
}

/** y^2 = x^3 + a x + b modulo p. */
static int curve_y2(const curve *c, mbedtls_mpi *y2, const mbedtls_mpi *x)
{
    mbedtls_mpi t;
    int         r;

    mbedtls_mpi_init(&t);
    r = mul_mod(c, y2, x, x);

    if(!r) r = mul_mod(c, y2, y2, x);
    if(!r) r = mul_mod(c, &t, &c->a, x);
    if(!r) r = mbedtls_mpi_add_mpi(y2, y2, &t);
    if(!r) r = mbedtls_mpi_add_mpi(y2, y2, &c->group.B);
    if(!r) r = mbedtls_mpi_mod_mpi(y2, y2, &c->group.P);

    mbedtls_mpi_free(&t);
    return r;
}

/** Legendre's symbol of @p v: 1 for a quadratic residue, -1 for a non-residue, 0 for 0; -2 when mbedTLS failed. */
static int legendre(const curve *c, const mbedtls_mpi *v)
{
    mbedtls_mpi t;
    int         result = -2;

    mbedtls_mpi_init(&t);

    if(!mbedtls_mpi_exp_mod(&t, v, &c->half, &c->group.P, NULL))
    {
        if(mbedtls_mpi_cmp_int(&t, 1) == 0)
            result = 1;
        else if(mbedtls_mpi_cmp_int(&t, 0) == 0)
            result = 0;
        else
            result = -1;
    }

    mbedtls_mpi_free(&t);
    return result;
}

static int read_point(mbedtls_ecp_point *p, const uint8_t xy[WIFI_SAE_ELEMENT])
{
    int r = mbedtls_mpi_read_binary(&p->X, xy, WIFI_SAE_SCALAR);

    if(!r) r = mbedtls_mpi_read_binary(&p->Y, xy + WIFI_SAE_SCALAR, WIFI_SAE_SCALAR);
    if(!r) r = mbedtls_mpi_lset(&p->Z, 1);

    return r;
}

static int write_point(const mbedtls_ecp_point *p, uint8_t xy[WIFI_SAE_ELEMENT])
{
    int r = mbedtls_mpi_write_binary(&p->X, xy, WIFI_SAE_SCALAR);

    return r ? r : mbedtls_mpi_write_binary(&p->Y, xy + WIFI_SAE_SCALAR, WIFI_SAE_SCALAR);
}

/** MAX(a, b) || MIN(a, b), as SAE orders the stations' addresses. */
static void addresses(const uint8_t a[6], const uint8_t b[6], uint8_t out[12])
{
    bool a_first = base_memcmp(a, b, 6) > 0;

    base_memcpy(out, a_first ? a : b, 6);
    base_memcpy(out + 6, a_first ? b : a, 6);
}

/** @p point multiplied by @p scalar, then, when @p invert, its inverse: (x, p - y). */
static int multiply(curve *c, mbedtls_ecp_point *out, const mbedtls_mpi *scalar, const mbedtls_ecp_point *point,
                    bool invert, rng *r)
{
    int e = mbedtls_ecp_mul(&c->group, out, scalar, point, rng_bytes, r);

    if(!e && invert && mbedtls_mpi_cmp_int(&out->Y, 0) != 0) e = mbedtls_mpi_sub_mpi(&out->Y, &c->group.P, &out->Y);

    return e;
}

/// Hunting and pecking (12.4.4.2.2).

/**
 * Whether @p v is a quadratic residue, blinded (12.4.4.2.2): v times a random square, times the residue @p qr when
 * the random number is odd and the non-residue @p qnr when even, whose symbol is then the one expected or its
 * opposite. 1, 0, or -1 when mbedTLS failed.
 */
static int blind_residue(const curve *c, const mbedtls_mpi *v, const mbedtls_mpi *qr, const mbedtls_mpi *qnr, rng *r)
{
    mbedtls_mpi blind, num, with_qr, with_qnr;
    int         e, result = -1;

    mbedtls_mpi_init(&blind);
    mbedtls_mpi_init(&num);
    mbedtls_mpi_init(&with_qr);
    mbedtls_mpi_init(&with_qnr);

    e = mbedtls_mpi_random(&blind, 1, &c->group.P, rng_bytes, r);

    if(!e) e = mul_mod(c, &num, v, &blind);
    if(!e) e = mul_mod(c, &num, &num, &blind);
    if(!e) e = mul_mod(c, &with_qr, &num, qr);
    if(!e) e = mul_mod(c, &with_qnr, &num, qnr);

    unsigned char odd = (unsigned char)mbedtls_mpi_get_bit(&blind, 0);

    if(!e) e = mbedtls_mpi_safe_cond_assign(&with_qnr, &with_qr, odd);

    if(!e)
    {
        int symbol = legendre(c, &with_qnr);

        if(symbol != -2)
        {
            unsigned residue = (unsigned)(symbol == 1), non_residue = (unsigned)(symbol == -1);

            result = (int)((odd & residue) | ((odd ^ 1u) & non_residue));
        }
    }

    mbedtls_mpi_free(&blind);
    mbedtls_mpi_free(&num);
    mbedtls_mpi_free(&with_qr);
    mbedtls_mpi_free(&with_qnr);
    return result;
}

/** A random number of [1, p) whose Legendre symbol is @p symbol: what the blinded test multiplies by. */
static int random_with_symbol(const curve *c, mbedtls_mpi *out, int symbol, rng *r)
{
    for(int tries = 0; tries < 100; tries++)
    {
        int e = mbedtls_mpi_random(out, 1, &c->group.P, rng_bytes, r);

        if(e) return e;

        if(legendre(c, out) == symbol) return 0;
    }

    return MBEDTLS_ERR_MPI_NOT_ACCEPTABLE;
}

bool wifi_sae_pwe_hnp(const uint8_t *password, size_t length, const uint8_t a[6], const uint8_t b[6],
                      wifi_sae_random *random, void *context, uint8_t pwe[WIFI_SAE_ELEMENT])
{
    if(length > WIFI_SAE_PASSWORD_MAX) return false;

    curve c;

    if(!curve_load(&c)) return false;

    rng         r = {random, context};
    mbedtls_mpi qr, qnr, x, y2, y, minus_y;
    uint8_t     keys[12], base[WIFI_SAE_PASSWORD_MAX + 1], prime[WIFI_SAE_SCALAR];
    uint8_t     seed[HASH], value[WIFI_SAE_SCALAR], found_x[WIFI_SAE_SCALAR] = {0}, found_seed[HASH] = {0};
    unsigned    found = 0;
    int         e;

    mbedtls_mpi_init(&qr);
    mbedtls_mpi_init(&qnr);
    mbedtls_mpi_init(&x);
    mbedtls_mpi_init(&y2);
    mbedtls_mpi_init(&y);
    mbedtls_mpi_init(&minus_y);

    addresses(a, b, keys);
    base_memcpy(base, password, length);
    e = mbedtls_mpi_write_binary(&c.group.P, prime, sizeof(prime));

    if(!e) e = random_with_symbol(&c, &qr, 1, &r);
    if(!e) e = random_with_symbol(&c, &qnr, -1, &r);

    // Every round does the same work; the first point found is kept by masks. Past k rounds without one, which
    // happens once in 2^40, rounds go on until one is.
    for(unsigned counter = 1; !e && counter <= 255 && (counter <= WIFI_SAE_ROUNDS || !found); counter++)
    {
        base[length] = (uint8_t)counter;

        // pwd-seed = H(MAX || MIN, base || counter); pwd-value = KDF-256(pwd-seed, "SAE Hunting and Pecking", p).
        if(wifi_hmac_sha256(keys, sizeof(keys), base, length + 1, seed) ||
           wifi_kdf_sha256(seed, sizeof(seed), "SAE Hunting and Pecking", prime, sizeof(prime), value, 256))
        {
            e = -1;
            break;
        }

        unsigned below = 0;

        e = mbedtls_mpi_read_binary(&x, value, sizeof(value));

        if(!e) e = mbedtls_mpi_lt_mpi_ct(&x, &c.group.P, &below);
        if(!e) e = curve_y2(&c, &y2, &x);

        int residue = e ? -1 : blind_residue(&c, &y2, &qr, &qnr, &r);

        if(residue < 0)
        {
            e = e ? e : -1;
            break;
        }

        unsigned now  = below & (unsigned)residue & 1u;
        uint8_t  take = (uint8_t)(0u - (now & (found ^ 1u)));

        for(size_t i = 0; i < sizeof(value); i++) found_x[i] = (uint8_t)((found_x[i] & ~take) | (value[i] & take));
        for(size_t i = 0; i < sizeof(seed); i++) found_seed[i] = (uint8_t)((found_seed[i] & ~take) | (seed[i] & take));

        found |= now;
    }

    // y of the point found, of the parity of the seed's last bit.
    if(!e && !found) e = -1;
    if(!e) e = mbedtls_mpi_read_binary(&x, found_x, sizeof(found_x));
    if(!e) e = curve_y2(&c, &y2, &x);
    if(!e) e = mbedtls_mpi_exp_mod(&y, &y2, &c.root, &c.group.P, NULL);
    if(!e) e = mbedtls_mpi_sub_mpi(&minus_y, &c.group.P, &y);
    if(!e)
        e = mbedtls_mpi_safe_cond_assign(&y, &minus_y,
                                         (unsigned char)(mbedtls_mpi_get_bit(&y, 0) ^ (found_seed[HASH - 1] & 1)));
    if(!e) e = mbedtls_mpi_write_binary(&x, pwe, WIFI_SAE_SCALAR);
    if(!e) e = mbedtls_mpi_write_binary(&y, pwe + WIFI_SAE_SCALAR, WIFI_SAE_SCALAR);

    base_memset(base, 0, sizeof(base));
    base_memset(seed, 0, sizeof(seed));
    base_memset(value, 0, sizeof(value));
    base_memset(found_x, 0, sizeof(found_x));
    base_memset(found_seed, 0, sizeof(found_seed));
    mbedtls_mpi_free(&qr);
    mbedtls_mpi_free(&qnr);
    mbedtls_mpi_free(&x);
    mbedtls_mpi_free(&y2);
    mbedtls_mpi_free(&y);
    mbedtls_mpi_free(&minus_y);
    curve_free(&c);
    return e == 0;
}

/// Hash-to-element (12.4.4.2.3).

/** HKDF-Expand with SHA-256 (RFC 5869) of @p info: up to 64 bytes. */
static bool hkdf_expand(const uint8_t prk[HASH], const char *info, uint8_t *out, size_t length)
{
    uint8_t input[HASH + 64], t[HASH];
    size_t  info_length = base_strlen(info), previous = 0;

    if(info_length + HASH + 1 > sizeof(input) || length > 2 * HASH) return false;

    for(uint8_t i = 1; length; i++)
    {
        base_memcpy(input, t, previous);
        base_memcpy(input + previous, info, info_length);
        input[previous + info_length] = i;

        if(wifi_hmac_sha256(prk, HASH, input, previous + info_length + 1, t)) return false;

        size_t n = length < HASH ? length : HASH;

        base_memcpy(out, t, n);
        out += n;
        length -= n;
        previous = HASH;
    }

    base_memset(t, 0, sizeof(t));
    base_memset(input, 0, sizeof(input));
    return true;
}

/** The simplified SWU method's point of @p u (12.4.4.2.3), for P-256: z = -10. */
static int sswu(const curve *c, const mbedtls_mpi *u, mbedtls_ecp_point *p)
{
    mbedtls_mpi z, t1, zu2, m, t, x1, x1b, gx1, x2, gx2, y, minus_y, n;
    int         e;

    mbedtls_mpi *all[] = {&z, &t1, &zu2, &m, &t, &x1, &x1b, &gx1, &x2, &gx2, &y, &minus_y, &n};

    for(size_t i = 0; i < sizeof(all) / sizeof(all[0]); i++) mbedtls_mpi_init(all[i]);

    // m = z^2 u^4 + z u^2; t = m^(p - 2).
    e = mbedtls_mpi_sub_int(&z, &c->group.P, 10);

    if(!e) e = mul_mod(c, &t1, u, u);
    if(!e) e = mul_mod(c, &zu2, &z, &t1);
    if(!e) e = mul_mod(c, &m, &zu2, &zu2);
    if(!e) e = mbedtls_mpi_add_mpi(&m, &m, &zu2);
    if(!e) e = mbedtls_mpi_mod_mpi(&m, &m, &c->group.P);
    if(!e) e = mbedtls_mpi_exp_mod(&t, &m, &c->invert, &c->group.P, NULL);

    unsigned char zero = (unsigned char)(!e && mbedtls_mpi_cmp_int(&m, 0) == 0);

    // x1 = b / (z a) when m is 0, else (-b / a) (1 + t).
    if(!e) e = mul_mod(c, &n, &z, &c->a);
    if(!e) e = mbedtls_mpi_exp_mod(&n, &n, &c->invert, &c->group.P, NULL);
    if(!e) e = mul_mod(c, &x1, &c->group.B, &n);
    if(!e) e = mbedtls_mpi_exp_mod(&n, &c->a, &c->invert, &c->group.P, NULL);
    if(!e) e = mul_mod(c, &x1b, &c->group.B, &n);
    if(!e) e = mbedtls_mpi_sub_mpi(&x1b, &c->group.P, &x1b);
    if(!e) e = mbedtls_mpi_add_int(&t, &t, 1);
    if(!e) e = mul_mod(c, &x1b, &x1b, &t);
    if(!e) e = mbedtls_mpi_safe_cond_assign(&x1b, &x1, zero);

    // gx1 = x1^3 + a x1 + b; x2 = z u^2 x1; gx2 likewise; x and y^2 the first when gx1 is a residue.
    if(!e) e = curve_y2(c, &gx1, &x1b);
    if(!e) e = mul_mod(c, &x2, &zu2, &x1b);
    if(!e) e = curve_y2(c, &gx2, &x2);

    int symbol = e ? -2 : legendre(c, &gx1);

    if(symbol == -2) e = e ? e : -1;

    unsigned char residue = (unsigned char)(symbol == 1);

    if(!e) e = mbedtls_mpi_safe_cond_assign(&x2, &x1b, residue);
    if(!e) e = mbedtls_mpi_safe_cond_assign(&gx2, &gx1, residue);

    // y = sqrt(v), of u's parity.
    if(!e) e = mbedtls_mpi_exp_mod(&y, &gx2, &c->root, &c->group.P, NULL);
    if(!e) e = mbedtls_mpi_sub_mpi(&minus_y, &c->group.P, &y);
    if(!e)
        e = mbedtls_mpi_safe_cond_assign(&y, &minus_y,
                                         (unsigned char)(mbedtls_mpi_get_bit(&y, 0) ^ mbedtls_mpi_get_bit(u, 0)));
    if(!e) e = mbedtls_mpi_copy(&p->X, &x2);
    if(!e) e = mbedtls_mpi_copy(&p->Y, &y);
    if(!e) e = mbedtls_mpi_lset(&p->Z, 1);

    for(size_t i = 0; i < sizeof(all) / sizeof(all[0]); i++) mbedtls_mpi_free(all[i]);

    return e;
}

bool wifi_sae_pt(const uint8_t *ssid, size_t ssid_length, const uint8_t *password, size_t password_length,
                 const uint8_t *identifier, size_t identifier_length, uint8_t pt[WIFI_SAE_ELEMENT])
{
    if(!identifier) identifier_length = 0;

    if(password_length + identifier_length > WIFI_SAE_PASSWORD_MAX) return false;

    curve c;

    if(!curve_load(&c)) return false;

    uint8_t           ikm[WIFI_SAE_PASSWORD_MAX], prk[HASH], value[48];
    mbedtls_mpi       u;
    mbedtls_ecp_point p1, p2, sum;
    mbedtls_mpi       one;
    int               e;

    mbedtls_mpi_init(&u);
    mbedtls_mpi_init(&one);
    mbedtls_ecp_point_init(&p1);
    mbedtls_ecp_point_init(&p2);
    mbedtls_ecp_point_init(&sum);

    // pwd-seed = HKDF-Extract(ssid, password || identifier).
    base_memcpy(ikm, password, password_length);

    if(identifier_length) base_memcpy(ikm + password_length, identifier, identifier_length);

    e = wifi_hmac_sha256(ssid, ssid_length, ikm, password_length + identifier_length, prk) ? -1 : 0;

    // u1 and u2, of len = 32 + 16 bytes each, modulo p; P1 + P2.
    if(!e) e = hkdf_expand(prk, "SAE Hash to Element u1 P1", value, sizeof(value)) ? 0 : -1;
    if(!e) e = mbedtls_mpi_read_binary(&u, value, sizeof(value));
    if(!e) e = mbedtls_mpi_mod_mpi(&u, &u, &c.group.P);
    if(!e) e = sswu(&c, &u, &p1);
    if(!e) e = hkdf_expand(prk, "SAE Hash to Element u2 P2", value, sizeof(value)) ? 0 : -1;
    if(!e) e = mbedtls_mpi_read_binary(&u, value, sizeof(value));
    if(!e) e = mbedtls_mpi_mod_mpi(&u, &u, &c.group.P);
    if(!e) e = sswu(&c, &u, &p2);
    if(!e) e = mbedtls_mpi_lset(&one, 1);
    if(!e) e = mbedtls_ecp_muladd(&c.group, &sum, &one, &p1, &one, &p2);
    if(!e && mbedtls_ecp_is_zero(&sum)) e = -1;
    if(!e) e = write_point(&sum, pt);

    base_memset(ikm, 0, sizeof(ikm));
    base_memset(prk, 0, sizeof(prk));
    base_memset(value, 0, sizeof(value));
    mbedtls_mpi_free(&u);
    mbedtls_mpi_free(&one);
    mbedtls_ecp_point_free(&p1);
    mbedtls_ecp_point_free(&p2);
    mbedtls_ecp_point_free(&sum);
    curve_free(&c);
    return e == 0;
}

bool wifi_sae_pwe_h2e(const uint8_t pt[WIFI_SAE_ELEMENT], const uint8_t a[6], const uint8_t b[6],
                      wifi_sae_random *random, void *context, uint8_t pwe[WIFI_SAE_ELEMENT])
{
    curve c;

    if(!curve_load(&c)) return false;

    rng               r = {random, context};
    uint8_t           keys[12], zeros[HASH] = {0}, hash[HASH];
    mbedtls_mpi       val, order_less_one;
    mbedtls_ecp_point point, out;
    int               e;

    mbedtls_mpi_init(&val);
    mbedtls_mpi_init(&order_less_one);
    mbedtls_ecp_point_init(&point);
    mbedtls_ecp_point_init(&out);

    // val = H(0^n, MAX || MIN) modulo (r - 1) + 1; PWE = val * PT.
    addresses(a, b, keys);
    e = wifi_hmac_sha256(zeros, sizeof(zeros), keys, sizeof(keys), hash) ? -1 : 0;

    if(!e) e = mbedtls_mpi_read_binary(&val, hash, sizeof(hash));
    if(!e) e = mbedtls_mpi_sub_int(&order_less_one, &c.group.N, 1);
    if(!e) e = mbedtls_mpi_mod_mpi(&val, &val, &order_less_one);
    if(!e) e = mbedtls_mpi_add_int(&val, &val, 1);
    if(!e) e = read_point(&point, pt);
    if(!e) e = mbedtls_ecp_check_pubkey(&c.group, &point);
    if(!e) e = multiply(&c, &out, &val, &point, false, &r);
    if(!e) e = write_point(&out, pwe);

    mbedtls_mpi_free(&val);
    mbedtls_mpi_free(&order_less_one);
    mbedtls_ecp_point_free(&point);
    mbedtls_ecp_point_free(&out);
    curve_free(&c);
    return e == 0;
}

/// The commit, the keys and the confirm.

bool wifi_sae_commit_of(wifi_sae *sae, const uint8_t rand[WIFI_SAE_SCALAR], const uint8_t mask[WIFI_SAE_SCALAR],
                        wifi_sae_random *random, void *context)
{
    curve c;

    if(!curve_load(&c)) return false;

    rng               r = {random, context};
    mbedtls_mpi       rand_value, mask_value, scalar;
    mbedtls_ecp_point pwe, element;
    int               e;

    mbedtls_mpi_init(&rand_value);
    mbedtls_mpi_init(&mask_value);
    mbedtls_mpi_init(&scalar);
    mbedtls_ecp_point_init(&pwe);
    mbedtls_ecp_point_init(&element);

    // commit-scalar = (rand + mask) modulo r, more than 1; COMMIT-ELEMENT = inverse(mask * PWE).
    e = mbedtls_mpi_read_binary(&rand_value, rand, WIFI_SAE_SCALAR);

    if(!e) e = mbedtls_mpi_read_binary(&mask_value, mask, WIFI_SAE_SCALAR);
    if(!e) e = mbedtls_mpi_add_mpi(&scalar, &rand_value, &mask_value);
    if(!e) e = mbedtls_mpi_mod_mpi(&scalar, &scalar, &c.group.N);
    if(!e && mbedtls_mpi_cmp_int(&scalar, 1) <= 0) e = -1;
    if(!e) e = read_point(&pwe, sae->pwe);
    if(!e) e = multiply(&c, &element, &mask_value, &pwe, true, &r);
    if(!e) e = mbedtls_mpi_write_binary(&scalar, sae->scalar, WIFI_SAE_SCALAR);
    if(!e) e = write_point(&element, sae->element);
    if(!e) base_memcpy(sae->rand, rand, WIFI_SAE_SCALAR);

    mbedtls_mpi_free(&rand_value);
    mbedtls_mpi_free(&mask_value);
    mbedtls_mpi_free(&scalar);
    mbedtls_ecp_point_free(&pwe);
    mbedtls_ecp_point_free(&element);
    curve_free(&c);
    return e == 0;
}

bool wifi_sae_commit(wifi_sae *sae, wifi_sae_random *random, void *context)
{
    curve c;

    if(!curve_load(&c)) return false;

    rng         r = {random, context};
    mbedtls_mpi value;
    uint8_t     rand[WIFI_SAE_SCALAR], mask[WIFI_SAE_SCALAR];
    bool        done = false;

    mbedtls_mpi_init(&value);

    // rand and mask of (1, r); again in the rare case their sum is 0 or 1 modulo r.
    for(int tries = 0; tries < 10 && !done; tries++)
    {
        if(mbedtls_mpi_random(&value, 2, &c.group.N, rng_bytes, &r) ||
           mbedtls_mpi_write_binary(&value, rand, sizeof(rand)) ||
           mbedtls_mpi_random(&value, 2, &c.group.N, rng_bytes, &r) ||
           mbedtls_mpi_write_binary(&value, mask, sizeof(mask)))
            break;

        done = wifi_sae_commit_of(sae, rand, mask, random, context);
    }

    base_memset(mask, 0, sizeof(mask));
    base_memset(rand, 0, sizeof(rand));
    mbedtls_mpi_free(&value);
    curve_free(&c);
    return done;
}

int wifi_sae_process(wifi_sae *sae, const uint8_t scalar[WIFI_SAE_SCALAR], const uint8_t element[WIFI_SAE_ELEMENT],
                     wifi_sae_random *random, void *context)
{
    // A reflection of the station's own commit.
    if(!base_memcmp(scalar, sae->scalar, WIFI_SAE_SCALAR) && !base_memcmp(element, sae->element, WIFI_SAE_ELEMENT))
        return WIFI_SAE_REFLECTION;

    curve c;

    if(!curve_load(&c)) return WIFI_SAE_FAILED;

    rng               r = {random, context};
    mbedtls_mpi       peer_scalar, own_scalar, rand, one;
    mbedtls_ecp_point pwe, peer_element, t, k;
    int               result = WIFI_SAE_OK;
    uint8_t           secret[WIFI_SAE_SCALAR], keyseed[HASH], zeros[HASH] = {0}, context_bytes[WIFI_SAE_SCALAR];
    uint8_t           keys[64];

    mbedtls_mpi_init(&peer_scalar);
    mbedtls_mpi_init(&own_scalar);
    mbedtls_mpi_init(&rand);
    mbedtls_mpi_init(&one);
    mbedtls_ecp_point_init(&pwe);
    mbedtls_ecp_point_init(&peer_element);
    mbedtls_ecp_point_init(&t);
    mbedtls_ecp_point_init(&k);

    // The peer's scalar is of (1, r), and its element a point of the curve other than the point at infinity.
    if(mbedtls_mpi_read_binary(&peer_scalar, scalar, WIFI_SAE_SCALAR) || mbedtls_mpi_cmp_int(&peer_scalar, 1) <= 0 ||
       mbedtls_mpi_cmp_mpi(&peer_scalar, &c.group.N) >= 0 || read_point(&peer_element, element) ||
       mbedtls_ecp_check_pubkey(&c.group, &peer_element))
        result = WIFI_SAE_INVALID;

    // K = rand * (peer-commit-scalar * PWE + PEER-COMMIT-ELEMENT); k its x.
    int e = 0;

    if(result == WIFI_SAE_OK)
    {
        e = read_point(&pwe, sae->pwe);

        if(!e) e = mbedtls_mpi_read_binary(&rand, sae->rand, WIFI_SAE_SCALAR);
        if(!e) e = multiply(&c, &t, &peer_scalar, &pwe, false, &r);
        if(!e) e = mbedtls_mpi_lset(&one, 1);
        if(!e) e = mbedtls_ecp_muladd(&c.group, &t, &one, &t, &one, &peer_element);
        if(!e && mbedtls_ecp_is_zero(&t)) e = -1;
        if(!e) e = multiply(&c, &k, &rand, &t, false, &r);
        if(!e && mbedtls_ecp_is_zero(&k)) e = -1;
        if(!e) e = mbedtls_mpi_write_binary(&k.X, secret, sizeof(secret));

        // keyseed = H(0^n, k); context = (commit-scalar + peer-commit-scalar) modulo r;
        // KCK || PMK = KDF-512(keyseed, "SAE KCK and PMK", context); PMKID = L(context, 0, 128).
        if(!e) e = wifi_hmac_sha256(zeros, sizeof(zeros), secret, sizeof(secret), keyseed) ? -1 : 0;
        if(!e) e = mbedtls_mpi_read_binary(&own_scalar, sae->scalar, WIFI_SAE_SCALAR);
        if(!e) e = mbedtls_mpi_add_mpi(&own_scalar, &own_scalar, &peer_scalar);
        if(!e) e = mbedtls_mpi_mod_mpi(&own_scalar, &own_scalar, &c.group.N);
        if(!e) e = mbedtls_mpi_write_binary(&own_scalar, context_bytes, sizeof(context_bytes));
        if(!e)
            e = wifi_kdf_sha256(keyseed, sizeof(keyseed), "SAE KCK and PMK", context_bytes, sizeof(context_bytes), keys,
                                512);

        if(e)
            result = WIFI_SAE_FAILED;
        else
        {
            base_memcpy(sae->kck, keys, WIFI_SAE_KCK);
            base_memcpy(sae->pmk, keys + WIFI_SAE_KCK, sizeof(sae->pmk));
            base_memcpy(sae->pmkid, context_bytes, WIFI_SAE_PMKID);
            base_memcpy(sae->peer_scalar, scalar, WIFI_SAE_SCALAR);
            base_memcpy(sae->peer_element, element, WIFI_SAE_ELEMENT);
        }
    }

    base_memset(secret, 0, sizeof(secret));
    base_memset(keyseed, 0, sizeof(keyseed));
    base_memset(keys, 0, sizeof(keys));
    mbedtls_mpi_free(&peer_scalar);
    mbedtls_mpi_free(&own_scalar);
    mbedtls_mpi_free(&rand);
    mbedtls_mpi_free(&one);
    mbedtls_ecp_point_free(&pwe);
    mbedtls_ecp_point_free(&peer_element);
    mbedtls_ecp_point_free(&t);
    mbedtls_ecp_point_free(&k);
    curve_free(&c);
    return result;
}

/** CN(KCK, send-confirm, scalar1, element1, scalar2, element2): HMAC-SHA256, the counter little-endian. */
static bool confirm_of(const uint8_t kck[WIFI_SAE_KCK], uint16_t send_confirm, const uint8_t *scalar1,
                       const uint8_t *element1, const uint8_t *scalar2, const uint8_t *element2, uint8_t out[HASH])
{
    uint8_t data[2 + 2 * (WIFI_SAE_SCALAR + WIFI_SAE_ELEMENT)];
    size_t  at = 0;

    data[at++] = (uint8_t)send_confirm;
    data[at++] = (uint8_t)(send_confirm >> 8);
    base_memcpy(data + at, scalar1, WIFI_SAE_SCALAR);
    at += WIFI_SAE_SCALAR;
    base_memcpy(data + at, element1, WIFI_SAE_ELEMENT);
    at += WIFI_SAE_ELEMENT;
    base_memcpy(data + at, scalar2, WIFI_SAE_SCALAR);
    at += WIFI_SAE_SCALAR;
    base_memcpy(data + at, element2, WIFI_SAE_ELEMENT);
    at += WIFI_SAE_ELEMENT;

    return !wifi_hmac_sha256(kck, WIFI_SAE_KCK, data, at, out);
}

bool wifi_sae_confirm(const wifi_sae *sae, uint16_t send_confirm, uint8_t confirm[32])
{ return confirm_of(sae->kck, send_confirm, sae->scalar, sae->element, sae->peer_scalar, sae->peer_element, confirm); }

bool wifi_sae_confirm_ok(const wifi_sae *sae, uint16_t send_confirm, const uint8_t confirm[32])
{
    uint8_t expected[HASH], differ = 0;

    if(!confirm_of(sae->kck, send_confirm, sae->peer_scalar, sae->peer_element, sae->scalar, sae->element, expected))
        return false;

    for(int i = 0; i < HASH; i++) differ |= (uint8_t)(expected[i] ^ confirm[i]);

    return differ == 0;
}