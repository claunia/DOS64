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
 * @file sae.h
 * @brief The 802.11 layer's SAE, WPA3-Personal's authentication (D295): the password element, by hunting and pecking
 * or by hash-to-element, the commit, the shared secret and its keys, and the confirm, for group 19, NIST's P-256.
 *
 * Written from IEEE 802.11-2020 12.4: the password element by hunting and pecking (12.4.4.2.2) and by hash-to-element
 * with the simplified SWU method (12.4.4.2.3), the commit (12.4.5.3), its processing, the keys and the PMKID
 * (12.4.5.4), and the confirm (12.4.5.5, 12.4.5.6). Points are given as their x and y coordinates, 32 bytes each, most
 * significant first, as the frames carry them; scalars are 32 bytes. sae.c does the arithmetic with mbedTLS's bignums
 * and elliptic curves.
 */

#ifndef DOS64_NET_SAE_H
#define DOS64_NET_SAE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define WIFI_SAE_GROUP        19  ///< The finite cyclic group: NIST's P-256, the only one WPA3-Personal requires.
#define WIFI_SAE_SCALAR       32  ///< A scalar's bytes, and a coordinate's.
#define WIFI_SAE_ELEMENT      64  ///< A point's: x, then y.
#define WIFI_SAE_PMKID        16
#define WIFI_SAE_KCK          32
#define WIFI_SAE_ROUNDS       40   ///< Hunting and pecking's rounds, k, done whatever round finds the point.
#define WIFI_SAE_PASSWORD_MAX 128  ///< The longest password, with its identifier, taken.

    /** Fills @p buffer with @p length random bytes. */
    typedef void wifi_sae_random(void *context, uint8_t *buffer, size_t length);

    /** An SAE exchange's values: the station's and its peer's. */
    typedef struct
    {
        uint8_t pwe[WIFI_SAE_ELEMENT];  ///< The password element.
        uint8_t rand[WIFI_SAE_SCALAR];
        uint8_t scalar[WIFI_SAE_SCALAR], element[WIFI_SAE_ELEMENT];            ///< The station's commit.
        uint8_t peer_scalar[WIFI_SAE_SCALAR], peer_element[WIFI_SAE_ELEMENT];  ///< The peer's.
        uint8_t kck[WIFI_SAE_KCK];
        uint8_t pmk[32];
        uint8_t pmkid[WIFI_SAE_PMKID];
    } wifi_sae;

    /**
     * Hash-to-element's first half: the point PT of a password, its identifier (NULL for none) and the network's SSID
     * (12.4.4.2.3), which does not depend on the stations. False when the primitives failed.
     */
    bool wifi_sae_pt(const uint8_t *ssid, size_t ssid_length, const uint8_t *password, size_t password_length,
                     const uint8_t *identifier, size_t identifier_length, uint8_t pt[WIFI_SAE_ELEMENT]);

    /** Hash-to-element's second half: the password element of PT for the stations of addresses @p a and @p b. */
    bool wifi_sae_pwe_h2e(const uint8_t pt[WIFI_SAE_ELEMENT], const uint8_t a[6], const uint8_t b[6],
                          wifi_sae_random *random, void *context, uint8_t pwe[WIFI_SAE_ELEMENT]);

    /**
     * Hunting and pecking (12.4.4.2.2): the password element of a password for the stations @p a and @p b, in
     * WIFI_SAE_ROUNDS rounds whichever finds it, each the same work, its quadratic residue test blinded.
     */
    bool wifi_sae_pwe_hnp(const uint8_t *password, size_t length, const uint8_t a[6], const uint8_t b[6],
                          wifi_sae_random *random, void *context, uint8_t pwe[WIFI_SAE_ELEMENT]);

    /** The commit of @p sae's password element: rand and mask chosen at random, the scalar and element reckoned. */
    bool wifi_sae_commit(wifi_sae *sae, wifi_sae_random *random, void *context);

    /** The commit of given rand and mask, as test vectors give them: false when the scalar is 0 or 1. */
    bool wifi_sae_commit_of(wifi_sae *sae, const uint8_t rand[WIFI_SAE_SCALAR], const uint8_t mask[WIFI_SAE_SCALAR],
                            wifi_sae_random *random, void *context);

#define WIFI_SAE_OK         0
#define WIFI_SAE_INVALID    1  ///< The peer's scalar or element is not valid.
#define WIFI_SAE_REFLECTION 2  ///< The peer sent the station's own commit back.
#define WIFI_SAE_FAILED     3  ///< The primitives failed, or the shared secret is the point at infinity.

    /**
     * Takes the peer's commit: checks it, reckons the shared secret and from it the KCK, the PMK and the PMKID.
     * WIFI_SAE_OK, or why not.
     */
    int wifi_sae_process(wifi_sae *sae, const uint8_t scalar[WIFI_SAE_SCALAR], const uint8_t element[WIFI_SAE_ELEMENT],
                         wifi_sae_random *random, void *context);

    /** The station's confirm, of send-confirm @p send_confirm: false when the primitives failed. */
    bool wifi_sae_confirm(const wifi_sae *sae, uint16_t send_confirm, uint8_t confirm[32]);

    /** Whether the peer's confirm, of its send-confirm @p send_confirm, is right; compared in constant time. */
    bool wifi_sae_confirm_ok(const wifi_sae *sae, uint16_t send_confirm, const uint8_t confirm[32]);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NET_SAE_H