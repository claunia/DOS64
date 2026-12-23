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
 * @file att.h
 * @brief Bluetooth's Attribute Protocol (D358, D373): its PDUs built and taken apart, requests, responses,
 * commands, notifications, indications and confirmations, each kept within the MTU.
 *
 * Written from the Bluetooth Core Specification 5.4, volume 3, part F. ATT is little-endian, and so are its 128-bit
 * UUIDs. Builders return the PDU's length, 0 when it does not fit the MTU (or the room given); att_parse() checks
 * each PDU's length against its opcode's layout.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_ATT_H
#define DOS64_DRIVERS_BLUETOOTH_ATT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/// The fixed channel of ATT over LE (volume 3, part A, 2.1), and its PSM over BR/EDR.
#define ATT_CID 0x0004
#define ATT_PSM 0x001F

#define ATT_MTU_DEFAULT 23   ///< LE's ATT_MTU until an exchange (part F, 3.2.8).
#define ATT_MTU_MAX     517  ///< The longest PDU: an opcode, a handle, an offset and 512 bytes, with room.
#define ATT_VALUE_MAX   512  ///< An attribute's longest value.

/// Opcodes (part F, 3.4.8).
#define ATT_ERROR_RSP              0x01
#define ATT_EXCHANGE_MTU_REQ       0x02
#define ATT_EXCHANGE_MTU_RSP       0x03
#define ATT_FIND_INFORMATION_REQ   0x04
#define ATT_FIND_INFORMATION_RSP   0x05
#define ATT_FIND_BY_TYPE_VALUE_REQ 0x06
#define ATT_FIND_BY_TYPE_VALUE_RSP 0x07
#define ATT_READ_BY_TYPE_REQ       0x08
#define ATT_READ_BY_TYPE_RSP       0x09
#define ATT_READ_REQ               0x0A
#define ATT_READ_RSP               0x0B
#define ATT_READ_BLOB_REQ          0x0C
#define ATT_READ_BLOB_RSP          0x0D
#define ATT_READ_MULTIPLE_REQ      0x0E
#define ATT_READ_MULTIPLE_RSP      0x0F
#define ATT_READ_BY_GROUP_TYPE_REQ 0x10
#define ATT_READ_BY_GROUP_TYPE_RSP 0x11
#define ATT_WRITE_REQ              0x12
#define ATT_WRITE_RSP              0x13
#define ATT_PREPARE_WRITE_REQ      0x16
#define ATT_PREPARE_WRITE_RSP      0x17
#define ATT_EXECUTE_WRITE_REQ      0x18
#define ATT_EXECUTE_WRITE_RSP      0x19
#define ATT_HANDLE_VALUE_NTF       0x1B
#define ATT_HANDLE_VALUE_IND       0x1D
#define ATT_HANDLE_VALUE_CFM       0x1E
#define ATT_WRITE_CMD              0x52

/// Error codes (part F, 3.4.1.1).
#define ATT_ERROR_INVALID_HANDLE              0x01
#define ATT_ERROR_READ_NOT_PERMITTED          0x02
#define ATT_ERROR_WRITE_NOT_PERMITTED         0x03
#define ATT_ERROR_INVALID_PDU                 0x04
#define ATT_ERROR_INSUFFICIENT_AUTHENTICATION 0x05
#define ATT_ERROR_REQUEST_NOT_SUPPORTED       0x06
#define ATT_ERROR_INVALID_OFFSET              0x07
#define ATT_ERROR_INSUFFICIENT_AUTHORIZATION  0x08
#define ATT_ERROR_PREPARE_QUEUE_FULL          0x09
#define ATT_ERROR_ATTRIBUTE_NOT_FOUND         0x0A
#define ATT_ERROR_ATTRIBUTE_NOT_LONG          0x0B
#define ATT_ERROR_ENCRYPTION_KEY_SIZE         0x0C
#define ATT_ERROR_INVALID_VALUE_LENGTH        0x0D
#define ATT_ERROR_UNLIKELY                    0x0E
#define ATT_ERROR_INSUFFICIENT_ENCRYPTION     0x0F
#define ATT_ERROR_UNSUPPORTED_GROUP_TYPE      0x10
#define ATT_ERROR_INSUFFICIENT_RESOURCES      0x11

/// Find Information Response's formats.
#define ATT_FORMAT_UUID16  1
#define ATT_FORMAT_UUID128 2

/// Execute Write Request's flags.
#define ATT_EXECUTE_CANCEL 0
#define ATT_EXECUTE_WRITE  1

    /** A UUID, its 128 bits little-endian as ATT sends them; a 16-bit one is in the Bluetooth Base UUID. */
    typedef struct
    {
        uint8_t bytes[16];
    } att_uuid;

    /** The 128 bits of the 16-bit UUID @p uuid16. */
    att_uuid att_uuid16(uint16_t uuid16);

    /** Whether @p uuid is the 16-bit @p uuid16; att_uuid_short() gives its 16 bits, false when it has none. */
    bool att_uuid_is(const att_uuid *uuid, uint16_t uuid16);
    bool att_uuid_short(const att_uuid *uuid, uint16_t *uuid16);
    bool att_uuid_equal(const att_uuid *a, const att_uuid *b);

    /** A PDU taken apart. Which fields hold what depends on its opcode; the others are 0. */
    typedef struct
    {
        uint8_t  opcode;
        uint8_t  request;      ///< An Error Response's request opcode.
        uint8_t  error;        ///< An Error Response's code.
        uint8_t  format;       ///< Find Information Response's format; an Execute Write Request's flags.
        uint8_t  entry;        ///< Bytes of each entry of a Read By Type or Read By Group Type Response.
        uint16_t handle;       ///< The attribute: of an error, a read, a write, a notification or an indication.
        uint16_t start, end;   ///< The handle range of a Find Information, Find By Type Value, Read By (Group) Type.
        uint16_t offset;       ///< Read Blob's and Prepare Write's.
        uint16_t mtu;          ///< Exchange MTU's.
        uint16_t type16;       ///< Find By Type Value's attribute type.
        att_uuid uuid;         ///< Read By Type's and Read By Group Type's attribute type.
        const uint8_t *value;  ///< The value, or the list of entries or handles, after the fixed fields.
        size_t         value_length;
    } att_pdu;

    /**
     * Takes apart a PDU of @p length bytes. False when its opcode is unknown or its length does not fit its layout:
     * too short, a list whose entries do not divide it, a Read By Type's UUID neither 2 nor 16 bytes. Signed Write
     * Commands, the Read Multiple Variable and Multiple Handle Value Notification PDUs of 5.2 are unknown here.
     */
    bool att_parse(const uint8_t *pdu, size_t length, att_pdu *out);

    /** One entry of a response's list, or a handle of a Read Multiple Request. */
    typedef struct
    {
        uint16_t       handle;
        uint16_t       end;   ///< A group's end: Find By Type Value's and Read By Group Type's.
        att_uuid       uuid;  ///< Find Information's.
        const uint8_t *value;
        size_t         value_length;
    } att_entry;

    /**
     * The next entry of a Find Information, Find By Type Value, Read By Type or Read By Group Type Response, or the
     * next handle of a Read Multiple Request: @p cursor starts at 0, and advances. False at the end.
     */
    bool att_next(const att_pdu *pdu, size_t *cursor, att_entry *out);

    /// Requests and commands; each builder writes at most @p mtu bytes.
    size_t att_exchange_mtu(uint8_t *out, uint8_t opcode, uint16_t mtu);
    size_t att_find_information_req(uint8_t *out, uint16_t start, uint16_t end);
    size_t att_find_by_type_value_req(uint8_t *out, uint16_t mtu, uint16_t start, uint16_t end, uint16_t type16,
                                      const uint8_t *value, size_t length);
    /** Read By Type and Read By Group Type requests (@p opcode), with a 16-bit UUID when @p uuid has one. */
    size_t att_read_by_type_req(uint8_t *out, uint8_t opcode, uint16_t start, uint16_t end, const att_uuid *uuid);
    size_t att_read_req(uint8_t *out, uint16_t handle);
    size_t att_read_blob_req(uint8_t *out, uint16_t handle, uint16_t offset);
    size_t att_read_multiple_req(uint8_t *out, uint16_t mtu, const uint16_t *handles, size_t count);
    /** Write Request and Write Command (@p opcode): the value must fit the MTU, no part of it is dropped. */
    size_t att_write(uint8_t *out, uint16_t mtu, uint8_t opcode, uint16_t handle, const uint8_t *value, size_t length);
    /** Prepare Write Request and Response (@p opcode). */
    size_t att_prepare_write(uint8_t *out, uint16_t mtu, uint8_t opcode, uint16_t handle, uint16_t offset,
                             const uint8_t *value, size_t length);
    size_t att_execute_write_req(uint8_t *out, uint8_t flags);
    /** A PDU of its opcode alone: Write Response, Execute Write Response, Handle Value Confirmation. */
    size_t att_opcode_only(uint8_t *out, uint8_t opcode);

    /// Responses, notifications and indications, which a server sends; the client's tests answer with them.
    size_t att_error_rsp(uint8_t *out, uint8_t request, uint16_t handle, uint8_t error);
    /**
     * Read, Read Blob and Read Multiple Responses (@p handle unused), Handle Value Notifications and Indications:
     * the value cut to fit the MTU, as the server does.
     */
    size_t att_value(uint8_t *out, uint16_t mtu, uint8_t opcode, uint16_t handle, const uint8_t *value, size_t length);
    /**
     * Starts a response with a list: Find Information (@p format its format), Find By Type Value (unused), Read By
     * Type or Read By Group Type (@p format each entry's length). Its length so far.
     */
    size_t att_list_start(uint8_t *out, uint8_t opcode, uint8_t format);
    /** Adds @p entry to the list of @p used bytes: the new length, 0 when it does not fit @p mtu. */
    size_t att_list_add(uint8_t *out, size_t used, uint16_t mtu, const att_entry *entry);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_BLUETOOTH_ATT_H