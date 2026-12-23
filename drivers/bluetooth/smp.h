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
 * @file smp.h
 * @brief Bluetooth's Security Manager Protocol, what touches no connection (D358, D371): its commands built and taken
 * apart, and the pairing method chosen from both sides' features.
 *
 * Written from the Bluetooth Core Specification 5.4, volume 3, part H: 2.3.5.1 (the method), 3.3, 3.5 and 3.6 (the
 * commands). Multi-byte values are kept as SMP sends them, their least significant byte first.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_SMP_H
#define DOS64_DRIVERS_BLUETOOTH_SMP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define SMP_CID 0x0006  ///< The fixed L2CAP channel of SMP on LE-U (0x0007 on ACL-U).

/// The commands' codes (3.3).
#define SMP_PAIRING_REQUEST       0x01
#define SMP_PAIRING_RESPONSE      0x02
#define SMP_PAIRING_CONFIRM       0x03
#define SMP_PAIRING_RANDOM        0x04
#define SMP_PAIRING_FAILED        0x05
#define SMP_ENCRYPTION_INFO       0x06
#define SMP_CENTRAL_ID            0x07
#define SMP_IDENTITY_INFO         0x08
#define SMP_IDENTITY_ADDRESS      0x09
#define SMP_SIGNING_INFO          0x0A
#define SMP_SECURITY_REQUEST      0x0B
#define SMP_PAIRING_PUBLIC_KEY    0x0C
#define SMP_PAIRING_DHKEY_CHECK   0x0D
#define SMP_KEYPRESS_NOTIFICATION 0x0E

/// IO capabilities (table 3.4).
#define SMP_IO_DISPLAY_ONLY     0x00
#define SMP_IO_DISPLAY_YES_NO   0x01
#define SMP_IO_KEYBOARD_ONLY    0x02
#define SMP_IO_NO_INPUT_OUTPUT  0x03
#define SMP_IO_KEYBOARD_DISPLAY 0x04

/// AuthReq's bits (figure 3.3).
#define SMP_AUTH_BONDING  0x01  ///< Bonding_Flags 01; 00 is no bonding, 10 and 11 reserved.
#define SMP_AUTH_MITM     0x04
#define SMP_AUTH_SC       0x08  ///< LE Secure Connections.
#define SMP_AUTH_KEYPRESS 0x10
#define SMP_AUTH_CT2      0x20  ///< h7 supported.

/// The keys distributed (3.6.1).
#define SMP_DIST_ENC  0x01  ///< LTK, EDIV and Rand (legacy pairing), or nothing over LE with Secure Connections.
#define SMP_DIST_ID   0x02  ///< IRK and identity address.
#define SMP_DIST_SIGN 0x04  ///< CSRK.
#define SMP_DIST_LINK 0x08  ///< A BR/EDR link key derived from the LTK.

#define SMP_KEY_SIZE_MIN 7
#define SMP_KEY_SIZE_MAX 16

/// Pairing Failed's reasons (table 3.7).
#define SMP_ERR_PASSKEY_ENTRY_FAILED      0x01
#define SMP_ERR_OOB_NOT_AVAILABLE         0x02
#define SMP_ERR_AUTH_REQUIREMENTS         0x03
#define SMP_ERR_CONFIRM_VALUE_FAILED      0x04
#define SMP_ERR_PAIRING_NOT_SUPPORTED     0x05
#define SMP_ERR_ENCRYPTION_KEY_SIZE       0x06
#define SMP_ERR_COMMAND_NOT_SUPPORTED     0x07
#define SMP_ERR_UNSPECIFIED               0x08
#define SMP_ERR_REPEATED_ATTEMPTS         0x09
#define SMP_ERR_INVALID_PARAMETERS        0x0A
#define SMP_ERR_DHKEY_CHECK_FAILED        0x0B
#define SMP_ERR_NUMERIC_COMPARISON_FAILED 0x0C
#define SMP_ERR_BREDR_PAIRING_IN_PROGRESS 0x0D
#define SMP_ERR_CROSS_TRANSPORT           0x0E
#define SMP_ERR_KEY_REJECTED              0x0F

/// Keypress notifications (table 3.8).
#define SMP_KEYPRESS_STARTED   0
#define SMP_KEYPRESS_ENTERED   1
#define SMP_KEYPRESS_ERASED    2
#define SMP_KEYPRESS_CLEARED   3
#define SMP_KEYPRESS_COMPLETED 4

#define SMP_PACKET_MAX 65  ///< The longest command: Pairing Public Key's code and 64 bytes.

/// What smp_parse() says of a packet besides a Pairing Failed reason.
#define SMP_PARSE_OK     0
#define SMP_PARSE_IGNORE (-1)  ///< A reserved code, which shall be ignored (3.3).

    /** The Pairing Feature Exchange's fields, of a Pairing Request or Response. */
    typedef struct
    {
        uint8_t io;         ///< SMP_IO_*.
        uint8_t oob;        ///< 1 when the other side's OOB data is present.
        uint8_t auth;       ///< SMP_AUTH_*.
        uint8_t key_size;   ///< The largest encryption key size, 7 to 16.
        uint8_t init_dist;  ///< SMP_DIST_*: the initiator's keys.
        uint8_t resp_dist;  ///< SMP_DIST_*: the responder's keys.
    } smp_features;

    /** A command, taken apart or to be built. */
    typedef struct
    {
        uint8_t code;  ///< SMP_*.

        union
        {
            smp_features features;        ///< Pairing Request and Response.
            uint8_t      value[16];       ///< Confirm, Random, DHKey Check; the LTK, IRK or CSRK of key distribution.
            uint8_t      reason;          ///< Pairing Failed: SMP_ERR_*.
            uint8_t      public_key[64];  ///< X then Y, each least significant byte first.
            uint8_t      auth;            ///< Security Request: SMP_AUTH_*.
            uint8_t      keypress;        ///< SMP_KEYPRESS_*.

            struct
            {
                uint16_t ediv;
                uint8_t  rand[8];
            } central_id;

            struct
            {
                uint8_t random;  ///< 0 for a public address, 1 for a static random one.
                uint8_t address[6];
            } identity;
        };
    } smp_packet;

    /** How the two sides authenticate each other (table 2.8). */
    typedef enum
    {
        SMP_METHOD_JUST_WORKS,
        SMP_METHOD_PASSKEY_INITIATOR_INPUTS,  ///< The responder shows the passkey; the initiator's user types it.
        SMP_METHOD_PASSKEY_RESPONDER_INPUTS,  ///< The initiator shows the passkey; the responder's user types it.
        SMP_METHOD_PASSKEY_BOTH_INPUT,        ///< Both users type the same passkey.
        SMP_METHOD_NUMERIC_COMPARISON,        ///< Both show a number, which both users confirm (Secure Connections).
        SMP_METHOD_OOB,
    } smp_method;

    /** What the Pairing Feature Exchange decided. */
    typedef struct
    {
        smp_method method;
        bool       secure_connections;  ///< Both set SC: LE Secure Connections, else legacy pairing.
        bool       authenticated;       ///< The key will be authenticated (MITM protected): not Just Works.
        bool       bonding;             ///< Both asked for bonding: the keys are kept.
        bool       keypress;            ///< Both asked for keypress notifications (Passkey Entry only).
        bool       ct2;                 ///< Both set CT2: key conversions use h7.
        uint8_t    key_size;            ///< The smaller of the two largest key sizes.
        uint8_t    init_dist;           ///< The keys each side distributes: the response's, within the request's.
        uint8_t    resp_dist;
    } smp_pairing;

    /** Builds @p packet into @p out: its length, or 0 when the code is not one this builds or @p size too short. */
    size_t smp_build(const smp_packet *packet, uint8_t *out, size_t size);

    /**
     * Takes a command apart into @p packet: SMP_PARSE_OK, SMP_PARSE_IGNORE for a reserved code, or the Pairing Failed
     * reason to answer with, SMP_ERR_INVALID_PARAMETERS for a wrong length or a value out of its range.
     */
    int smp_parse(const uint8_t *data, size_t length, smp_packet *packet);

    /**
     * The method of @p io_initiator and @p io_responder by table 2.8 alone, as used when a side asked for MITM
     * protection and no OOB data decides; @p secure_connections chooses its LE Secure Connections cells.
     */
    smp_method smp_io_method(uint8_t io_initiator, uint8_t io_responder, bool secure_connections);

    /**
     * Decides the pairing from the @p request the initiator sent and the @p response the responder sent (2.3.5.1,
     * tables 2.6 to 2.8): SMP_PARSE_OK, or SMP_ERR_ENCRYPTION_KEY_SIZE when the key would be shorter than @p
     * min_key_size.
     */
    int smp_negotiate(const smp_features *request, const smp_features *response, uint8_t min_key_size,
                      smp_pairing *out);

    /** A 6-digit passkey as f6 and Passkey Entry's confirm values take it: a 128-bit number. */
    void smp_passkey_value(uint32_t passkey, uint8_t out[16]);

#ifdef __cplusplus
}
#endif

#endif