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
 * @file smpcrypto.h
 * @brief Bluetooth's pairing cryptography (D358, D371): SMP's functions e, ah, c1, s1, AES-CMAC, f4, f5, f6, g2, h6
 * and h7, Secure Simple Pairing's f1, g, f2 and f3, and P-256's keys and Diffie-Hellman, on mbedTLS.
 *
 * Written from the Bluetooth Core Specification 5.4: volume 3, part H, 2.2 (SMP's toolbox) and 2.3.5.6.1 (the debug
 * keys), and volume 2, part H, 7.7 (Secure Simple Pairing's functions). Every value is kept as SMP and HCI send it,
 * its least significant byte first: keys, nonces, confirm values, the coordinates of public keys and DHKeys, and
 * addresses; the functions turn them into the specification's order, most significant byte first, as they need.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_SMPCRYPTO_H
#define DOS64_DRIVERS_BLUETOOTH_SMPCRYPTO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define SMP_KEY_SIZE    16  ///< Keys, nonces, confirm and check values: 128 bits.
#define SMP_P256_SIZE   32  ///< A coordinate of P-256, a private key or a DHKey: 256 bits.
#define SMP_PUBLIC_SIZE 64  ///< A public key as the Pairing Public Key command carries it: X, then Y.

/// Key IDs (volume 3, part H, 2.2.7, 2.4.2.4 and 2.4.2.5; volume 2, part H, 7.7.3), the ASCII of their names.
#define SMP_KEYID_BTLE 0x62746C65u
#define SMP_KEYID_BTLK 0x62746C6Bu
#define SMP_KEYID_LEBR 0x6C656272u
#define SMP_KEYID_BRLE 0x62726C65u
#define SMP_KEYID_TMP1 0x746D7031u
#define SMP_KEYID_TMP2 0x746D7032u

    /** Fills @p out with @p length random bytes. */
    typedef void smp_random(void *context, uint8_t *out, size_t length);

    /** Security function e: AES-128 of @p in under @p key. False if mbedTLS failed. */
    bool smp_e(const uint8_t key[SMP_KEY_SIZE], const uint8_t in[SMP_KEY_SIZE], uint8_t out[SMP_KEY_SIZE]);

    /** The random address hash ah: e(k, r) cut to its 24 least significant bits. */
    bool smp_ah(const uint8_t irk[SMP_KEY_SIZE], const uint8_t r[3], uint8_t out[3]);

    /**
     * LE legacy pairing's confirm value c1. @p preq and @p pres are the Pairing Request and Response commands as they
     * went, their code first; @p ia and @p ra the initiator's and responder's addresses, @p iat and @p rat whether each
     * is random.
     */
    bool smp_c1(const uint8_t k[SMP_KEY_SIZE], const uint8_t r[SMP_KEY_SIZE], const uint8_t preq[7],
                const uint8_t pres[7], bool iat, const uint8_t ia[6], bool rat, const uint8_t ra[6],
                uint8_t out[SMP_KEY_SIZE]);

    /** LE legacy pairing's STK, s1: e(k, r1' || r2'), the 64 least significant bits of each. */
    bool smp_s1(const uint8_t k[SMP_KEY_SIZE], const uint8_t r1[SMP_KEY_SIZE], const uint8_t r2[SMP_KEY_SIZE],
                uint8_t out[SMP_KEY_SIZE]);

    /**
     * AES-CMAC as RFC 4493 has it: @p key, the message and the MAC are byte strings in their own order, not numbers
     * kept least significant byte first.
     */
    bool smp_aes_cmac(const uint8_t key[SMP_KEY_SIZE], const uint8_t *message, size_t length,
                      uint8_t out[SMP_KEY_SIZE]);

    /** LE Secure Connections' confirm value f4(U, V, X, Z). */
    bool smp_f4(const uint8_t u[SMP_P256_SIZE], const uint8_t v[SMP_P256_SIZE], const uint8_t x[SMP_KEY_SIZE],
                uint8_t z, uint8_t out[SMP_KEY_SIZE]);

    /**
     * LE Secure Connections' keys f5(W, N1, N2, A1, A2): MacKey and LTK. A1 and A2 are addresses with their types,
     * @p a1_random and @p a2_random.
     */
    bool smp_f5(const uint8_t w[SMP_P256_SIZE], const uint8_t n1[SMP_KEY_SIZE], const uint8_t n2[SMP_KEY_SIZE],
                bool a1_random, const uint8_t a1[6], bool a2_random, const uint8_t a2[6], uint8_t mac_key[SMP_KEY_SIZE],
                uint8_t ltk[SMP_KEY_SIZE]);

    /**
     * LE Secure Connections' check value f6(W, N1, N2, R, IOcap, A1, A2). @p iocap is the IO capability, the OOB data
     * flag and AuthReq, in that order, as they follow the code of a Pairing Request or Response.
     */
    bool smp_f6(const uint8_t w[SMP_KEY_SIZE], const uint8_t n1[SMP_KEY_SIZE], const uint8_t n2[SMP_KEY_SIZE],
                const uint8_t r[SMP_KEY_SIZE], const uint8_t iocap[3], bool a1_random, const uint8_t a1[6],
                bool a2_random, const uint8_t a2[6], uint8_t out[SMP_KEY_SIZE]);

    /** LE Secure Connections' numeric comparison value g2(U, V, X, Y); the number shown is it modulo 1000000. */
    bool smp_g2(const uint8_t u[SMP_P256_SIZE], const uint8_t v[SMP_P256_SIZE], const uint8_t x[SMP_KEY_SIZE],
                const uint8_t y[SMP_KEY_SIZE], uint32_t *out);

    /** The link key conversion h6(W, keyID). */
    bool smp_h6(const uint8_t w[SMP_KEY_SIZE], uint32_t key_id, uint8_t out[SMP_KEY_SIZE]);

    /** The link key conversion h7(SALT, W), SALT the 128-bit number whose 32 least significant bits are @p salt. */
    bool smp_h7(uint32_t salt, const uint8_t w[SMP_KEY_SIZE], uint8_t out[SMP_KEY_SIZE]);

    /** A BR/EDR link key from an LE LTK (2.4.2.4), through h7 when both sides set CT2 (@p ct2), else through h6. */
    bool smp_ltk_to_link_key(const uint8_t ltk[SMP_KEY_SIZE], bool ct2, uint8_t out[SMP_KEY_SIZE]);

    /** An LE LTK from a BR/EDR link key (2.4.2.5), through h7 when both sides set CT2 (@p ct2), else through h6. */
    bool smp_link_key_to_ltk(const uint8_t link_key[SMP_KEY_SIZE], bool ct2, uint8_t out[SMP_KEY_SIZE]);

    /** Secure Simple Pairing's commitment f1(U, V, X, Z), with P-256's 256-bit U and V. */
    bool ssp_f1(const uint8_t u[SMP_P256_SIZE], const uint8_t v[SMP_P256_SIZE], const uint8_t x[SMP_KEY_SIZE],
                uint8_t z, uint8_t out[SMP_KEY_SIZE]);

    /** Secure Simple Pairing's numeric verification g(U, V, X, Y); the number shown is it modulo 1000000. */
    bool ssp_g(const uint8_t u[SMP_P256_SIZE], const uint8_t v[SMP_P256_SIZE], const uint8_t x[SMP_KEY_SIZE],
               const uint8_t y[SMP_KEY_SIZE], uint32_t *out);

    /** Secure Simple Pairing's key derivation f2(W, N1, N2, keyID, A1, A2), with P-256's DHKey. */
    bool ssp_f2(const uint8_t w[SMP_P256_SIZE], const uint8_t n1[SMP_KEY_SIZE], const uint8_t n2[SMP_KEY_SIZE],
                uint32_t key_id, const uint8_t a1[6], const uint8_t a2[6], uint8_t out[SMP_KEY_SIZE]);

    /**
     * Secure Simple Pairing's check f3(W, N1, N2, R, IOcap, A1, A2), with P-256's DHKey. @p iocap is the IO
     * capability, the OOB data present flag and the authentication requirements, in that order.
     */
    bool ssp_f3(const uint8_t w[SMP_P256_SIZE], const uint8_t n1[SMP_KEY_SIZE], const uint8_t n2[SMP_KEY_SIZE],
                const uint8_t r[SMP_KEY_SIZE], const uint8_t iocap[3], const uint8_t a1[6], const uint8_t a2[6],
                uint8_t out[SMP_KEY_SIZE]);

    /** The debug key pair Secure Connections uses in its debug mode (volume 3, part H, 2.3.5.6.1). */
    extern const uint8_t smp_debug_private_key[SMP_P256_SIZE];
    extern const uint8_t smp_debug_public_key[SMP_PUBLIC_SIZE];

    /** Whether @p public_key is the debug public key. */
    bool smp_p256_is_debug(const uint8_t public_key[SMP_PUBLIC_SIZE]);

    /** Whether @p public_key is a point of P-256: both coordinates less than p, on the curve, not the infinity. */
    bool smp_p256_valid(const uint8_t public_key[SMP_PUBLIC_SIZE]);

    /** The public key of @p private_key, which must be of [1, n - 1]. */
    bool smp_p256_public_key(const uint8_t private_key[SMP_P256_SIZE], smp_random *random, void *context,
                             uint8_t public_key[SMP_PUBLIC_SIZE]);

    /** A new key pair: a private key of [1, n - 1] from @p random, and its public key. */
    bool smp_p256_generate(smp_random *random, void *context, uint8_t private_key[SMP_P256_SIZE],
                           uint8_t public_key[SMP_PUBLIC_SIZE]);

    /**
     * The DHKey of @p private_key and the peer's @p public_key: the X coordinate of their product. False, with
     * nothing computed, when the peer's key is not a point of P-256 (the "Invalid Curve" attack's keys among them).
     */
    bool smp_p256_dhkey(const uint8_t private_key[SMP_P256_SIZE], const uint8_t public_key[SMP_PUBLIC_SIZE],
                        smp_random *random, void *context, uint8_t dhkey[SMP_P256_SIZE]);

    /**
     * Whether two public keys exchanged must fail the pairing (2.3.5.6.1): the same X coordinate, neither being the
     * debug key, which is a peer sending back the key it was sent.
     */
    bool smp_p256_reflected(const uint8_t ours[SMP_PUBLIC_SIZE], const uint8_t theirs[SMP_PUBLIC_SIZE]);

#ifdef __cplusplus
}
#endif

#endif