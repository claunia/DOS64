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
 * @file leresp.h
 * @brief LE pairing through SMP as the peripheral, the responder (D387): a state machine without a transport.
 *
 * Written from the Bluetooth Core Specification 5.4, volume 3, part H, from the responder's side: 2.3 (the Pairing
 * Feature Exchange, answered), 2.3.5.5 (LE legacy pairing: the initiator's confirm value first, then the responder's,
 * the STK given to the controller's LTK request), 2.3.5.6 (LE Secure Connections: the public keys, the responder's
 * confirm value first for Just Works and Numeric Comparison, Passkey Entry's twenty rounds, the initiator's DHKey check
 * checked before the responder's is sent), 2.4.4 (the LTK request), 3.4 (the 30 s timeout) and 3.6 (the responder's
 * keys first, then the initiator's). leresp_start() takes the Pairing Request a central sent and answers it;
 * leresp_receive() takes each SMP PDU after it; leresp_ltk() answers the controller's LE Long Term Key Request; the
 * owner's lepair_ops send PDUs and tell the same LEPAIR_EVENT_* as the central's session does (its encrypt is not
 * called: the central encrypts). The keys are kept in a bt_bond.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_LERESP_H
#define DOS64_DRIVERS_BLUETOOTH_LERESP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "keys.h"
#include "lepair.h"
#include "smp.h"
#include "smpcrypto.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum
    {
        LERESP_IDLE,
        LERESP_PUBLIC_KEY,    ///< Secure Connections: the Pairing Response sent; the initiator's public key waited for.
        LERESP_USER_PASSKEY,  ///< The user types the initiator's passkey; its first confirm value may come meanwhile.
        LERESP_CONFIRM,       ///< The initiator's Pairing Confirm waited for.
        LERESP_RANDOM,        ///< DOS64's Pairing Confirm sent; the initiator's Pairing Random waited for.
        LERESP_USER_CONFIRM,  ///< Numeric Comparison: the user's answer waited for; the DHKey check may come meanwhile.
        LERESP_DHKEY_CHECK,   ///< The initiator's DHKey Check waited for.
        LERESP_ENCRYPTING,    ///< The controller's LTK request and the encryption waited for.
        LERESP_KEYS,          ///< DOS64's keys sent; the initiator's waited for.
        LERESP_DONE,
        LERESP_FAILED,
    } leresp_state;

    typedef struct
    {
        const lepair_ops *ops;
        void             *context;
        leresp_state      state;
        uint64_t          now, deadline;

        uint8_t     ia[6], ra[6];  ///< The initiator's (the peer's) and the responder's (DOS64's), as HCI sends them.
        bool        iat, rat;      ///< Whether each is random.
        uint8_t     preq[7], pres[7];
        smp_pairing pairing;

        uint8_t  private_key[SMP_P256_SIZE], public_key[SMP_PUBLIC_SIZE], peer_key[SMP_PUBLIC_SIZE];
        uint8_t  dhkey[SMP_P256_SIZE];
        uint8_t  local_nonce[16], peer_nonce[16], peer_confirm[16], peer_check[16];
        bool     have_confirm;  ///< A confirm value came while the user typed the passkey.
        bool     have_check;    ///< The initiator's DHKey Check came while the user compared the numbers.
        bool     confirmed;     ///< The user said the numbers are the same.
        uint8_t  tk[16];
        uint32_t passkey;
        int      round;                 ///< Passkey Entry's, of Secure Connections: 0 to 19.
        uint8_t  mac_key[16], key[16];  ///< f5's MacKey and LTK; legacy pairing's STK in key.
        uint8_t  expected;              ///< SMP_DIST_*: the initiator's keys still to come.

        /** Keys the initiator sent before the controller said the link is encrypted, taken once it does. */
        uint8_t early[LEPAIR_EARLY_MAX][LEPAIR_EARLY_SIZE];
        uint8_t early_length[LEPAIR_EARLY_MAX];
        uint8_t early_count;

        /**
         * The keys kept: address, controller, name and kind are the owner's to fill. Legacy pairing's LTK is the one
         * DOS64 distributed, marked BT_LTK_PERIPHERAL: the initiator encrypts with it when DOS64 is its peripheral.
         */
        bt_bond bond;
    } leresp;

    /**
     * Starts a session: DOS64's address @p ra (random when @p rat), the responder's, and the initiator's @p ia (random
     * when @p iat), as the connection was made. Nothing is sent yet.
     */
    void leresp_init(leresp *s, const lepair_ops *ops, void *context, const uint8_t ra[6], bool rat,
                     const uint8_t ia[6], bool iat);

    /**
     * Takes the initiator's Pairing Request, @p length bytes of @p request, at @p now, and answers it with DOS64's
     * features @p own: its IO capability, AuthReq and largest key size, and the keys each side may distribute, of
     * which the response keeps those the request asked for.
     */
    void leresp_start(leresp *s, uint64_t now, const smp_features *own, const uint8_t *request, size_t length);

    /** Takes an SMP PDU the initiator sent, at @p now. */
    void leresp_receive(leresp *s, uint64_t now, const uint8_t *data, size_t length);

    /** The user's answer to LEPAIR_EVENT_COMPARE. */
    void leresp_confirm(leresp *s, uint64_t now, bool yes);

    /** The passkey the user typed for LEPAIR_EVENT_ENTER, 0 to 999999. */
    void leresp_passkey(leresp *s, uint64_t now, uint32_t passkey);

    /**
     * The controller's LE Long Term Key Request, with its @p ediv and @p rand: the key to answer with in @p ltk, or
     * false when the session has none for them (a negative reply), which fails it.
     */
    bool leresp_ltk(leresp *s, uint64_t now, uint16_t ediv, const uint8_t rand[8], uint8_t ltk[16]);

    /** How the encryption the initiator started went: HCI's @p status, and whether it is on. */
    void leresp_encrypted(leresp *s, uint64_t now, uint8_t status, bool on);

    /** Ends a session at @p now when its timeout has passed. */
    void leresp_tick(leresp *s, uint64_t now);

    /** Gives a session up, sending Pairing Failed with @p reason (SMP_ERR_*) when it was going on. */
    void leresp_cancel(leresp *s, uint8_t reason);

    /** Whether a session goes on: not idle, done or failed. */
    bool leresp_active(const leresp *s);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_BLUETOOTH_LERESP_H