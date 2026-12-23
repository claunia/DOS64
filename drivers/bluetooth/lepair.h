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
 * @file lepair.h
 * @brief LE pairing through SMP as the central, the initiator (D358, D374): a state machine without a transport.
 *
 * Written from the Bluetooth Core Specification 5.4, volume 3, part H: 2.3 (the Pairing Feature Exchange), 2.3.5.5
 * (LE legacy pairing's phase 2), 2.3.5.6 (LE Secure Connections' phase 2: public keys, Just Works and Numeric
 * Comparison, Passkey Entry's twenty rounds, the DHKey checks), 2.4.4 (encryption), 3.4 (the 30 s timeout), 3.6 (the
 * keys distributed). lepair_start() sends the Pairing Request; lepair_receive() takes each SMP PDU the peripheral sends
 * on the fixed channel and sends the next; the owner's callbacks send PDUs, start the encryption with a key, and tell
 * what the user must see or do, and how it ended. The keys the peripheral distributes are kept in a bt_bond.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_LEPAIR_H
#define DOS64_DRIVERS_BLUETOOTH_LEPAIR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "keys.h"
#include "smp.h"
#include "smpcrypto.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define LEPAIR_TIMEOUT 30000  ///< Milliseconds SMP waits after the last command it sent (3.4).

/// What lepair_ops.event tells.
#define LEPAIR_EVENT_COMPARE  1  ///< Numeric Comparison: show the number, @p value, and give the user's answer.
#define LEPAIR_EVENT_DISPLAY  2  ///< Passkey Entry: show the passkey, @p value, which the peer's user types.
#define LEPAIR_EVENT_ENTER    3  ///< Passkey Entry: the user types the passkey the peer shows (lepair_passkey()).
#define LEPAIR_EVENT_KEYPRESS 4  ///< The peer's user typed a key: @p value is SMP_KEYPRESS_*.
#define LEPAIR_EVENT_DONE     5  ///< Paired and encrypted, with the keys in the session's bond.
#define LEPAIR_EVENT_FAILED   6  ///< Failed: @p value is an SMP_ERR_* code, or'ed with one of LEPAIR_FAILED_*.

/// What lepair_ops.event's @p value or's to a failure's code.
#define LEPAIR_FAILED_PEER       0x100  ///< The peer sent Pairing Failed with the code.
#define LEPAIR_FAILED_TIMEOUT    0x200  ///< The peer did not answer within LEPAIR_TIMEOUT: no code.
#define LEPAIR_FAILED_ENCRYPTION 0x300  ///< The encryption failed: the code is HCI's status.

    typedef enum
    {
        LEPAIR_IDLE,
        LEPAIR_FEATURES,      ///< Pairing Request sent; the Response waited for.
        LEPAIR_PUBLIC_KEY,    ///< Secure Connections: DOS64's public key sent; the peer's waited for.
        LEPAIR_USER_PASSKEY,  ///< The user types the peer's passkey.
        LEPAIR_CONFIRM,       ///< The peer's Pairing Confirm waited for.
        LEPAIR_RANDOM,        ///< DOS64's Pairing Random sent; the peer's waited for.
        LEPAIR_USER_CONFIRM,  ///< Numeric Comparison: the user's answer waited for.
        LEPAIR_DHKEY_CHECK,   ///< DOS64's DHKey Check sent; the peer's waited for.
        LEPAIR_ENCRYPTING,    ///< The link being encrypted with the STK or the LTK.
        LEPAIR_KEYS,          ///< The peer's keys waited for.
        LEPAIR_DONE,
        LEPAIR_FAILED,
    } lepair_state;

#define LEPAIR_EARLY_MAX  5   ///< Keys kept that came before encryption: as many as a peripheral distributes.
#define LEPAIR_EARLY_SIZE 17  ///< The longest of them: a code and 16 bytes.

    typedef struct
    {
        /** Sends an SMP PDU on the fixed channel. */
        void (*send)(void *context, const uint8_t *pdu, size_t length);

        /** Encrypts the link with @p ltk, its @p ediv and @p rand; lepair_encrypted() tells how it went. */
        void (*encrypt)(void *context, const uint8_t ltk[16], uint16_t ediv, const uint8_t rand[8]);

        /** Tells the owner a LEPAIR_EVENT_*. */
        void (*event)(void *context, int what, uint32_t value);

        smp_random *random;
    } lepair_ops;

    typedef struct
    {
        const lepair_ops *ops;
        void             *context;
        lepair_state      state;
        uint64_t          now, deadline;

        uint8_t     ia[6], ra[6];  ///< The initiator's (DOS64's) and the responder's addresses, as HCI sends them.
        bool        iat, rat;      ///< Whether each is random.
        uint8_t     preq[7], pres[7];
        smp_pairing pairing;

        uint8_t  private_key[SMP_P256_SIZE], public_key[SMP_PUBLIC_SIZE], peer_key[SMP_PUBLIC_SIZE];
        uint8_t  dhkey[SMP_P256_SIZE];
        uint8_t  local_nonce[16], peer_nonce[16], peer_confirm[16];
        uint8_t  tk[16];
        uint32_t passkey;
        int      round;                 ///< Passkey Entry's, of Secure Connections: 0 to 19.
        uint8_t  mac_key[16], key[16];  ///< f5's MacKey and LTK; legacy pairing's STK in key.
        uint8_t  expected;              ///< SMP_DIST_*: the peer's keys still to come.
        bool     have_ltk_value;        ///< Encryption Information came, Central Identification not yet.

        /**
         * Keys that came before the controller said the link is encrypted: the peer sends them as soon as it is, and
         * its ACL data may be handed over before the controller's event. Taken once the event comes.
         */
        uint8_t early[LEPAIR_EARLY_MAX][LEPAIR_EARLY_SIZE];
        uint8_t early_length[LEPAIR_EARLY_MAX];
        uint8_t early_count;

        /** The keys kept: address, controller, name and kind are the owner's to fill. */
        bt_bond bond;
    } lepair;

    /**
     * Starts a session: DOS64's address @p ia (public unless @p iat) and the peer's @p ra (random when @p rat), as the
     * connection was made. Nothing is sent yet.
     */
    void lepair_init(lepair *s, const lepair_ops *ops, void *context, const uint8_t ia[6], bool iat,
                     const uint8_t ra[6], bool rat);

    /**
     * Sends the Pairing Request of @p request at @p now: DOS64's IO capability, AuthReq, key size and the keys each
     * side is asked to distribute. The keys DOS64 distributes, when asked, are random ones: it is never a peripheral.
     */
    void lepair_start(lepair *s, uint64_t now, const smp_features *request);

    /** Takes an SMP PDU the peer sent, at @p now. */
    void lepair_receive(lepair *s, uint64_t now, const uint8_t *data, size_t length);

    /** The user's answer to LEPAIR_EVENT_COMPARE. */
    void lepair_confirm(lepair *s, uint64_t now, bool yes);

    /** The passkey the user typed for LEPAIR_EVENT_ENTER, 0 to 999999. */
    void lepair_passkey(lepair *s, uint64_t now, uint32_t passkey);

    /** How the encryption lepair_ops.encrypt asked for went: HCI's @p status, and whether it is on. */
    void lepair_encrypted(lepair *s, uint64_t now, uint8_t status, bool on);

    /** Ends a session at @p now when its timeout has passed. */
    void lepair_tick(lepair *s, uint64_t now);

    /** Gives a session up, sending Pairing Failed with @p reason (SMP_ERR_*) when it was going on. */
    void lepair_cancel(lepair *s, uint8_t reason);

    /** Whether a session goes on: not idle, done or failed. */
    bool lepair_active(const lepair *s);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_BLUETOOTH_LEPAIR_H