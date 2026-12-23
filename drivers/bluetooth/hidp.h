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
 * @file hidp.h
 * @brief The HID profile's protocol over BR/EDR (D358, D373): the messages of its control and interrupt channels built
 * and taken apart, and an input report's payload as USB's HID code takes it.
 *
 * Written from the Human Interface Device Profile 1.1.1, section 3.1 (the HIDP header and its message types). Each
 * message is one L2CAP SDU: a header byte, its type in the high nibble and its parameter in the low one, then its
 * payload. The host sends GET_REPORT, SET_REPORT, GET_PROTOCOL, SET_PROTOCOL and HID_CONTROL on the control channel,
 * and output reports as DATA on the interrupt channel; the device answers with HANDSHAKE or DATA on the control
 * channel and sends its input reports as DATA on the interrupt channel.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_HIDP_H
#define DOS64_DRIVERS_BLUETOOTH_HIDP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/// Message types (HID 1.1.1, 3.1.1); GET_IDLE, SET_IDLE and DATC are deprecated, and taken apart only.
#define HIDP_HANDSHAKE    0x0
#define HIDP_HID_CONTROL  0x1
#define HIDP_GET_REPORT   0x4
#define HIDP_SET_REPORT   0x5
#define HIDP_GET_PROTOCOL 0x6
#define HIDP_SET_PROTOCOL 0x7
#define HIDP_GET_IDLE     0x8
#define HIDP_SET_IDLE     0x9
#define HIDP_DATA         0xA
#define HIDP_DATC         0xB

/// HANDSHAKE's results.
#define HIDP_SUCCESSFUL              0x0
#define HIDP_NOT_READY               0x1
#define HIDP_ERR_INVALID_REPORT_ID   0x2
#define HIDP_ERR_UNSUPPORTED_REQUEST 0x3
#define HIDP_ERR_INVALID_PARAMETER   0x4
#define HIDP_ERR_UNKNOWN             0xE
#define HIDP_ERR_FATAL               0xF

/// HID_CONTROL's operations (NOP and the suspend ones are kept for older devices).
#define HIDP_CONTROL_NOP                  0x0
#define HIDP_CONTROL_HARD_RESET           0x1
#define HIDP_CONTROL_SOFT_RESET           0x2
#define HIDP_CONTROL_SUSPEND              0x3
#define HIDP_CONTROL_EXIT_SUSPEND         0x4
#define HIDP_CONTROL_VIRTUAL_CABLE_UNPLUG 0x5

/// Report types, in GET_REPORT's, SET_REPORT's and DATA's parameter.
#define HIDP_REPORT_OTHER   0x0
#define HIDP_REPORT_INPUT   0x1
#define HIDP_REPORT_OUTPUT  0x2
#define HIDP_REPORT_FEATURE 0x3

/// GET_REPORT's flag: a BufferSize follows.
#define HIDP_GET_REPORT_SIZE 0x8

/// Protocols, in SET_PROTOCOL's parameter and GET_PROTOCOL's answer.
#define HIDP_PROTOCOL_BOOT   0x0
#define HIDP_PROTOCOL_REPORT 0x1

/// The boot protocol's report IDs (HID 1.1.1, 3.3.2): the boot keyboard's and the boot mouse's.
#define HIDP_BOOT_KEYBOARD_ID 1
#define HIDP_BOOT_MOUSE_ID    2

/// The PSMs of the two channels, as SDP's record usually gives them.
#define HIDP_CONTROL_PSM   0x0011
#define HIDP_INTERRUPT_PSM 0x0013

    /** A message taken apart. */
    typedef struct
    {
        uint8_t        type;         ///< HIDP_HANDSHAKE and the others.
        uint8_t        parameter;    ///< The header's low nibble.
        uint8_t        report_type;  ///< GET_REPORT's, SET_REPORT's and DATA's: HIDP_REPORT_*.
        uint8_t        report_id;    ///< GET_REPORT's, when the device has IDs; 0 otherwise.
        uint16_t       buffer_size;  ///< GET_REPORT's, 0 without one.
        const uint8_t *data;         ///< SET_REPORT's and DATA's report, its ID first when it has one.
        size_t         length;
    } hidp_message;

    /**
     * Takes apart a message of @p length bytes. @p report_ids tells whether the device's reports have IDs, which a
     * GET_REPORT then carries. False when its type is reserved or it is shorter than its type needs.
     */
    bool hidp_parse(const uint8_t *message, size_t length, bool report_ids, hidp_message *out);

    /// Messages built: each returns its length, 0 when it does not fit @p room.
    size_t hidp_handshake(uint8_t *out, uint8_t result);
    size_t hidp_control(uint8_t *out, uint8_t operation);
    /** GET_REPORT: @p report_id 0 when the device has no IDs, @p buffer_size 0 for no BufferSize. */
    size_t hidp_get_report(uint8_t *out, uint8_t report_type, uint8_t report_id, uint16_t buffer_size);
    /** SET_REPORT and DATA (@p type): @p report is the report with its ID first, when it has one. */
    size_t hidp_report(uint8_t *out, size_t room, uint8_t type, uint8_t report_type, const uint8_t *report,
                       size_t length);
    size_t hidp_get_protocol(uint8_t *out);
    size_t hidp_set_protocol(uint8_t *out, uint8_t protocol);

    /**
     * An input report on the interrupt channel (or a GET_REPORT's answer on the control channel): its bytes as USB's
     * HID code decodes them, with the ID first when the descriptor has IDs. False for another message.
     */
    bool hidp_input_report(const hidp_message *m, const uint8_t **report, size_t *length);

    /**
     * A boot protocol input report: a keyboard's eight bytes (ID 1) or a mouse's buttons, X and Y, and its wheel when
     * it sends one (ID 2), after the ID. Its ID, 0 for another message or one too short. Only for a device the host
     * put in the boot protocol: in the report protocol, IDs 1 and 2 are the device's own (a DualShock 4's report 1 is
     * ten bytes, which would pass for a keyboard's).
     */
    uint8_t hidp_boot_report(const hidp_message *m, const uint8_t **report, size_t *length);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_BLUETOOTH_HIDP_H