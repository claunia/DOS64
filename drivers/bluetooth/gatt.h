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
 * @file gatt.h
 * @brief The Generic Attribute Profile's client (D358, D373): its procedures as state machines that take the ATT PDUs
 * received and give the next to send, with no transport of their own.
 *
 * Written from the Bluetooth Core Specification 5.4, volume 3, part G, section 4: the MTU exchanged, primary services
 * discovered (all, or by UUID), characteristics and their descriptors discovered, values read (long ones with Read
 * Blob), written (long ones with Prepare and Execute Write), notifications and indications enabled through the Client
 * Characteristic Configuration descriptor and taken as they come, indications confirmed.
 *
 * One procedure runs at a time, as ATT has one request outstanding. A procedure's start function writes its first
 * request in @p out (ATT_MTU_MAX bytes) and returns its length; gatt_receive() takes each PDU the server sends and
 * writes the next to send, returning its length or 0. What is found is told through the callback as it comes, and a
 * GATT_DONE event ends each procedure. The ATT transaction timeout (30 s) is the caller's: gatt_abort() ends the
 * procedure waiting. Requests the server's own client sends are answered as an empty GATT server does.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_GATT_H
#define DOS64_DRIVERS_BLUETOOTH_GATT_H

#include "att.h"

#ifdef __cplusplus
extern "C"
{
#endif

/// Attribute types of GATT's declarations and descriptors (Assigned Numbers).
#define GATT_UUID_PRIMARY_SERVICE   0x2800
#define GATT_UUID_SECONDARY_SERVICE 0x2801
#define GATT_UUID_INCLUDE           0x2802
#define GATT_UUID_CHARACTERISTIC    0x2803
#define GATT_UUID_EXTENDED_PROPS    0x2900
#define GATT_UUID_CCC               0x2902

/// Characteristic properties (part G, 3.3.1.1).
#define GATT_PROP_BROADCAST         0x01
#define GATT_PROP_READ              0x02
#define GATT_PROP_WRITE_NO_RESPONSE 0x04
#define GATT_PROP_WRITE             0x08
#define GATT_PROP_NOTIFY            0x10
#define GATT_PROP_INDICATE          0x20
#define GATT_PROP_SIGNED_WRITE      0x40
#define GATT_PROP_EXTENDED          0x80

/// The Client Characteristic Configuration's bits.
#define GATT_CCC_NOTIFY   0x0001
#define GATT_CCC_INDICATE 0x0002

/// Procedures, in gatt_event's procedure.
#define GATT_IDLE                     0
#define GATT_EXCHANGE_MTU             1
#define GATT_DISCOVER_SERVICES        2
#define GATT_DISCOVER_SERVICE_BY_UUID 3
#define GATT_DISCOVER_CHARACTERISTICS 4
#define GATT_DISCOVER_DESCRIPTORS     5
#define GATT_READ                     6
#define GATT_WRITE                    7
#define GATT_WRITE_LONG               8

/// Events.
#define GATT_SERVICE        1  ///< handle..end, uuid.
#define GATT_CHARACTERISTIC 2  ///< handle (its declaration), value_handle, properties, uuid.
#define GATT_DESCRIPTOR     3  ///< handle, uuid.
#define GATT_VALUE          4  ///< A read's whole value: handle, value, length.
#define GATT_NOTIFICATION   5  ///< handle, value, length.
#define GATT_INDICATION     6  ///< handle, value, length; confirmed by gatt_receive().
#define GATT_DONE           7  ///< procedure, error.

/// GATT_DONE's errors beside ATT's error codes, which they do not overlap.
#define GATT_ERROR_PROTOCOL 0xF0  ///< A PDU that was malformed, or no answer to the request.
#define GATT_ERROR_TIMEOUT  0xF1  ///< gatt_abort().
#define GATT_ERROR_TOO_LONG 0xF2  ///< A value longer than the buffer given.
#define GATT_ERROR_MISMATCH 0xF3  ///< A long write whose Prepare Write Response did not echo what was sent.

    typedef struct
    {
        uint8_t        type;  ///< GATT_SERVICE and the others.
        uint8_t        procedure;
        uint8_t        error;  ///< GATT_DONE's: 0, an ATT error code, or GATT_ERROR_*.
        uint8_t        properties;
        uint16_t       handle;
        uint16_t       end;
        uint16_t       value_handle;
        att_uuid       uuid;
        const uint8_t *value;
        size_t         length;
    } gatt_event;

    typedef void (*gatt_callback)(void *context, const gatt_event *event);

    typedef struct
    {
        uint16_t       mtu;         ///< ATT_MTU, ATT_MTU_DEFAULT until exchanged.
        uint16_t       client_mtu;  ///< What this side can take, offered and given to the server's client.
        uint8_t        procedure;
        uint8_t        request;     ///< The opcode of the request waiting for its answer.
        uint8_t        error;       ///< A long write's error, told once its Execute Write cancelled it.
        uint16_t       next, end;   ///< A discovery's handles still to search.
        uint16_t       handle;      ///< The attribute read or written.
        att_uuid       uuid;        ///< A discovery by UUID's.
        uint8_t       *buffer;      ///< A read's value.
        const uint8_t *source;      ///< A long write's value.
        size_t         room, have;  ///< The buffer's or the value's bytes, and those read or written so far.
        size_t         sent;        ///< A long write's bytes in the Prepare Write Request waiting.
        gatt_callback  callback;
        void          *context;
    } gatt_client;

    /** A client of ATT_MTU_DEFAULT, which can take @p client_mtu (at least 23) when the MTU is exchanged. */
    void gatt_init(gatt_client *c, uint16_t client_mtu, gatt_callback callback, void *context);

    bool gatt_busy(const gatt_client *c);

    size_t gatt_exchange_mtu(gatt_client *c, uint8_t *out);
    size_t gatt_discover_services(gatt_client *c, uint8_t *out);
    size_t gatt_discover_service_by_uuid(gatt_client *c, const att_uuid *uuid, uint8_t *out);
    size_t gatt_discover_characteristics(gatt_client *c, uint16_t start, uint16_t end, uint8_t *out);
    /** Ends at once, with no PDU and its GATT_DONE, when the range is empty (@p start past @p end). */
    size_t gatt_discover_descriptors(gatt_client *c, uint16_t start, uint16_t end, uint8_t *out);
    /** Reads a value whole into @p buffer, of @p room bytes, with Read Blob while each answer fills the MTU. */
    size_t gatt_read(gatt_client *c, uint16_t handle, uint8_t *buffer, size_t room, uint8_t *out);
    /** Writes a value that fits one Write Request; longer ones go with gatt_write_long(). */
    size_t gatt_write(gatt_client *c, uint16_t handle, const uint8_t *value, size_t length, uint8_t *out);
    /** Writes a value of up to ATT_VALUE_MAX bytes with Prepare Write Requests and an Execute Write Request. */
    size_t gatt_write_long(gatt_client *c, uint16_t handle, const uint8_t *value, size_t length, uint8_t *out);
    /** Sets a Client Characteristic Configuration descriptor: GATT_CCC_NOTIFY, GATT_CCC_INDICATE or 0. */
    size_t gatt_configure(gatt_client *c, uint16_t ccc_handle, uint16_t bits, uint8_t *out);
    /** A Write Command, which no procedure waits for: it may be sent at any time. */
    size_t gatt_write_command(const gatt_client *c, uint16_t handle, const uint8_t *value, size_t length, uint8_t *out);

    /** Takes a PDU from the server; writes the next PDU to send into @p out and returns its length, or 0. */
    size_t gatt_receive(gatt_client *c, const uint8_t *pdu, size_t length, uint8_t *out);

    /** Ends the procedure waiting, as its ATT transaction timed out: GATT_DONE with GATT_ERROR_TIMEOUT. */
    void gatt_abort(gatt_client *c);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_BLUETOOTH_GATT_H