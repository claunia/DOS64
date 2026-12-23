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
 * @file hci.h
 * @brief Bluetooth's Host Controller Interface, what touches no controller (D358, D359, D370): commands built, packets
 * put together from a transport's bytes, and events taken apart: inquiry results, LE advertising reports, extended
 * inquiry responses and advertising data, remote names, connections made and taken, completed packets; ACL packets
 * built and taken apart.
 *
 * Written from the Bluetooth Core Specification 5.4, volume 4, part E (HCI), and volume 3, part C, section 11, with
 * the Core Specification Supplement, part A (the data types of EIR and advertising data). Addresses are kept as HCI
 * sends them, their least significant byte first.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_HCI_H
#define DOS64_DRIVERS_BLUETOOTH_HCI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/// The kinds of packets, as UART's transport numbers them: what a transport hands the layer and is asked to send.
#define HCI_COMMAND_PACKET 1
#define HCI_ACL_PACKET     2
#define HCI_SCO_PACKET     3
#define HCI_EVENT_PACKET   4

#define HCI_COMMAND_HEADER 3     ///< Opcode and parameters' length.
#define HCI_EVENT_HEADER   2     ///< Event code and parameters' length.
#define HCI_ACL_HEADER     4     ///< Handle and flags, and the data's length.
#define HCI_EVENT_MAX      257   ///< An event's header and its 255 bytes of parameters.
#define HCI_ACL_MAX        1028  ///< An ACL packet put together at most: its header and 1024 bytes of data.

#define HCI_OPCODE(ogf, ocf) ((uint16_t)((ogf) << 10 | (ocf)))

/// Commands (volume 4, part E, 7).
#define HCI_INQUIRY                             HCI_OPCODE(0x01, 0x0001)
#define HCI_INQUIRY_CANCEL                      HCI_OPCODE(0x01, 0x0002)
#define HCI_CREATE_CONNECTION                   HCI_OPCODE(0x01, 0x0005)
#define HCI_DISCONNECT                          HCI_OPCODE(0x01, 0x0006)
#define HCI_CREATE_CONNECTION_CANCEL            HCI_OPCODE(0x01, 0x0008)
#define HCI_ACCEPT_CONNECTION_REQUEST           HCI_OPCODE(0x01, 0x0009)
#define HCI_REJECT_CONNECTION_REQUEST           HCI_OPCODE(0x01, 0x000A)
#define HCI_REMOTE_NAME_REQUEST                 HCI_OPCODE(0x01, 0x0019)
#define HCI_REMOTE_NAME_REQUEST_CANCEL          HCI_OPCODE(0x01, 0x001A)
#define HCI_SET_EVENT_MASK                      HCI_OPCODE(0x03, 0x0001)
#define HCI_RESET                               HCI_OPCODE(0x03, 0x0003)
#define HCI_WRITE_LOCAL_NAME                    HCI_OPCODE(0x03, 0x0013)
#define HCI_WRITE_PAGE_TIMEOUT                  HCI_OPCODE(0x03, 0x0018)
#define HCI_WRITE_SCAN_ENABLE                   HCI_OPCODE(0x03, 0x001A)
#define HCI_WRITE_CLASS_OF_DEVICE               HCI_OPCODE(0x03, 0x0024)
#define HCI_WRITE_INQUIRY_MODE                  HCI_OPCODE(0x03, 0x0045)
#define HCI_WRITE_LE_HOST_SUPPORT               HCI_OPCODE(0x03, 0x006D)
#define HCI_READ_LOCAL_VERSION                  HCI_OPCODE(0x04, 0x0001)
#define HCI_READ_LOCAL_COMMANDS                 HCI_OPCODE(0x04, 0x0002)
#define HCI_READ_LOCAL_FEATURES                 HCI_OPCODE(0x04, 0x0003)
#define HCI_READ_BUFFER_SIZE                    HCI_OPCODE(0x04, 0x0005)
#define HCI_READ_BD_ADDR                        HCI_OPCODE(0x04, 0x0009)
#define HCI_LE_SET_EVENT_MASK                   HCI_OPCODE(0x08, 0x0001)
#define HCI_LE_READ_BUFFER_SIZE                 HCI_OPCODE(0x08, 0x0002)
#define HCI_LE_SET_SCAN_PARAMETERS              HCI_OPCODE(0x08, 0x000B)
#define HCI_LE_SET_SCAN_ENABLE                  HCI_OPCODE(0x08, 0x000C)
#define HCI_LE_CREATE_CONNECTION                HCI_OPCODE(0x08, 0x000D)
#define HCI_LE_CREATE_CONNECTION_CANCEL         HCI_OPCODE(0x08, 0x000E)
#define HCI_LE_CONNECTION_UPDATE                HCI_OPCODE(0x08, 0x0013)
#define HCI_LE_PARAMETER_REQUEST_REPLY          HCI_OPCODE(0x08, 0x0020)
#define HCI_LE_PARAMETER_REQUEST_NEGATIVE_REPLY HCI_OPCODE(0x08, 0x0021)
#define HCI_LE_EXTENDED_CREATE_CONNECTION       HCI_OPCODE(0x08, 0x0043)

/// Events (volume 4, part E, 7.7).
#define HCI_EV_INQUIRY_COMPLETE                0x01
#define HCI_EV_INQUIRY_RESULT                  0x02
#define HCI_EV_CONNECTION_COMPLETE             0x03
#define HCI_EV_CONNECTION_REQUEST              0x04
#define HCI_EV_DISCONNECTION_COMPLETE          0x05
#define HCI_EV_REMOTE_NAME_COMPLETE            0x07
#define HCI_EV_COMMAND_COMPLETE                0x0E
#define HCI_EV_COMMAND_STATUS                  0x0F
#define HCI_EV_HARDWARE_ERROR                  0x10
#define HCI_EV_ROLE_CHANGE                     0x12
#define HCI_EV_COMPLETED_PACKETS               0x13
#define HCI_EV_INQUIRY_RESULT_RSSI             0x22
#define HCI_EV_EXTENDED_INQUIRY_RESULT         0x2F
#define HCI_EV_LE_META                         0x3E
#define HCI_LE_EV_CONNECTION_COMPLETE          0x01
#define HCI_LE_EV_ADVERTISING_REPORT           0x02
#define HCI_LE_EV_CONNECTION_UPDATE            0x03
#define HCI_LE_EV_PARAMETER_REQUEST            0x06
#define HCI_LE_EV_ENHANCED_CONNECTION_COMPLETE 0x0A

/// Error codes (volume 1, part F), as statuses and reasons.
#define HCI_ERROR_UNKNOWN_CONNECTION      0x02
#define HCI_ERROR_PAGE_TIMEOUT            0x04
#define HCI_ERROR_CONNECTION_TIMEOUT      0x08
#define HCI_ERROR_COMMAND_DISALLOWED      0x0C
#define HCI_ERROR_LIMITED_RESOURCES       0x0D
#define HCI_ERROR_UNACCEPTABLE_ADDRESS    0x0F
#define HCI_ERROR_REMOTE_USER             0x13
#define HCI_ERROR_LOCAL_HOST              0x16
#define HCI_ERROR_UNACCEPTABLE_PARAMETERS 0x3B
#define HCI_ERROR_FAILED_TO_ESTABLISH     0x3E

/// ACL packets' header (volume 4, part E, 5.4.2): the handle's 12 bits, then the packet boundary flag's 2.
#define HCI_ACL_START_NO_FLUSH 0  ///< A PDU's first packet, not flushable: LE's, and a host's on BR/EDR.
#define HCI_ACL_CONTINUATION   1  ///< The rest of a PDU.
#define HCI_ACL_START          2  ///< A PDU's first packet, flushable: BR/EDR's.
#define HCI_HANDLE_MAX         0x0EFF

/// Link types of Connection Complete.
#define HCI_LINK_SCO  0
#define HCI_LINK_ACL  1
#define HCI_LINK_ESCO 2

/// Roles, of LE Connection Complete and Role Change.
#define HCI_ROLE_CENTRAL    0
#define HCI_ROLE_PERIPHERAL 1

/// The General Inquiry Access Code, 0x9E8B33, as Inquiry takes it.
#define HCI_GIAC 0x9E8B33

/// Inquiry's length is in units of 1.28 s, from 1 to 0x30.
#define HCI_INQUIRY_UNIT_MS 1280

/// The LMP features (volume 2, part C, 3.3), byte and bit, as Read Local Supported Features gives them.
#define HCI_FEATURE(features, byte, bit) (((features)[byte] >> (bit)) & 1)
#define HCI_FEATURE_ROLE_SWITCH(f)       HCI_FEATURE(f, 0, 5)
#define HCI_FEATURE_RSSI_INQUIRY(f)      HCI_FEATURE(f, 3, 6)
#define HCI_FEATURE_NO_BREDR(f)          HCI_FEATURE(f, 4, 5)
#define HCI_FEATURE_LE(f)                HCI_FEATURE(f, 4, 6)
#define HCI_FEATURE_EIR(f)               HCI_FEATURE(f, 6, 0)
#define HCI_FEATURE_SSP(f)               HCI_FEATURE(f, 6, 3)

/// The commands a controller has (volume 4, part E, 6.27), octet and bit, as Read Local Supported Commands gives them.
#define HCI_COMMANDS_LE_CREATE_CONNECTION(c)          HCI_FEATURE(c, 26, 4)
#define HCI_COMMANDS_LE_EXTENDED_CREATE_CONNECTION(c) HCI_FEATURE(c, 37, 7)

/// The page timeout DOS64 sets, in slots of 0.625 ms: 5.12 s, the specification's default.
#define HCI_PAGE_TIMEOUT 0x2000

/// Where an address comes from, in bt_heard's address_type.
#define BT_ADDRESS_BREDR     0
#define BT_ADDRESS_LE_PUBLIC 1
#define BT_ADDRESS_LE_RANDOM 2

/// What a bt_heard holds, in its flags.
#define BT_HEARD_RSSI          0x01  ///< rssi was told.
#define BT_HEARD_CLASS         0x02  ///< device_class was told.
#define BT_HEARD_APPEARANCE    0x04  ///< appearance was told.
#define BT_HEARD_NAME          0x08  ///< A name, which may be shortened.
#define BT_HEARD_NAME_COMPLETE 0x10  ///< The whole name.
#define BT_HEARD_CONNECTABLE   0x20  ///< An LE device that takes connections.
#define BT_HEARD_PAGE          0x40  ///< page_scan_repetition_mode and clock_offset were told (BR/EDR).

#define BT_NAME_MAX 64  ///< Bytes of a name kept, UTF-8, cut at a character's boundary, without its NUL.

    /** What one device sent: an inquiry result, an advertising report or a scan response. */
    typedef struct
    {
        uint8_t  address[6];
        uint8_t  address_type;  ///< BT_ADDRESS_*.
        uint8_t  flags;         ///< BT_HEARD_*.
        int8_t   rssi;          ///< dBm.
        uint8_t  page_scan_repetition_mode;
        uint16_t clock_offset;
        uint16_t appearance;
        uint32_t device_class;  ///< Its 24 bits.
        char     name[BT_NAME_MAX + 1];
    } bt_heard;

    /**
     * An LE connection's parameters: its interval, from interval_min to interval_max in units of 1.25 ms, its
     * peripheral latency in connection events, and its supervision timeout in units of 10 ms.
     */
    typedef struct
    {
        uint16_t interval_min, interval_max, latency, timeout;
    } hci_le_parameters;

    /** A connection made or failed: Connection Complete, or LE's Connection Complete or Enhanced Connection Complete.
     */
    typedef struct
    {
        uint8_t           status;
        uint8_t           address_type;  ///< BT_ADDRESS_*.
        uint8_t           link_type;     ///< HCI_LINK_*; HCI_LINK_ACL for LE.
        uint8_t           role;          ///< HCI_ROLE_*: LE's; BR/EDR's Connection Complete does not tell.
        bool              le;
        bool              encrypted;  ///< BR/EDR's.
        uint16_t          handle;
        uint8_t           address[6];
        hci_le_parameters parameters;  ///< LE's: interval_min and interval_max are the interval chosen.
    } hci_connection;

    /** Builds a command: its bytes in @p out, which takes HCI_COMMAND_HEADER + @p length of them; their count. */
    size_t hci_command(uint8_t *out, uint16_t opcode, const void *parameters, uint8_t length);

    /** The event mask DOS64 sets: the events of BR/EDR's inquiry, names, connections and pairing, and LE's. */
    uint64_t hci_event_mask(void);

    /** Packets put together from a stream of bytes, as USB's endpoints give them in pieces. */
    typedef struct
    {
        uint8_t  type;     ///< HCI_EVENT_PACKET or HCI_ACL_PACKET.
        uint16_t have;     ///< Bytes of the packet so far.
        uint16_t need;     ///< Its whole length, once its header is in; 0 before.
        uint16_t skip;     ///< Bytes still to drop of a packet too long to keep.
        uint32_t dropped;  ///< Packets dropped as too long.
        uint8_t  buffer[HCI_ACL_MAX];
    } hci_reassembly;

    typedef void (*hci_packet_function)(void *context, uint8_t type, const uint8_t *packet, size_t length);

    void hci_reassembly_init(hci_reassembly *r, uint8_t type);

    /** Takes @p length bytes of the stream, calling @p function with each packet completed. */
    void hci_reassemble(hci_reassembly *r, const uint8_t *data, size_t length, hci_packet_function function,
                        void *context);

    /**
     * A Command Complete or Command Status event (@p event from its code): its opcode, and its status, the first
     * return parameter of a Command Complete; @p parameters and @p length the return parameters, after the status.
     * False for another event, or one too short.
     */
    bool hci_command_result(const uint8_t *event, size_t length, uint16_t *opcode, uint8_t *status,
                            const uint8_t **parameters, size_t *parameters_length);

    /**
     * An Inquiry Result, Inquiry Result with RSSI or Extended Inquiry Result event: the devices it tells, at most @p
     * max, in @p out; their count, 0 for another event or one too short.
     */
    int hci_inquiry_results(const uint8_t *event, size_t length, bt_heard *out, int max);

    /** An LE Meta event's advertising reports, as hci_inquiry_results(). */
    int hci_advertising_reports(const uint8_t *event, size_t length, bt_heard *out, int max);

    /**
     * A Remote Name Request Complete event: its status, the device's address and its name, cut to BT_NAME_MAX bytes.
     * False for another event, or one too short.
     */
    bool hci_remote_name(const uint8_t *event, size_t length, uint8_t *status, uint8_t address[6],
                         char name[BT_NAME_MAX + 1]);

    /** Builds Create Connection's parameters in @p out, 13 bytes; @p clock_offset has bit 15 set when it is known. */
    size_t hci_create_connection(uint8_t *out, const uint8_t address[6], uint8_t page_scan_repetition_mode,
                                 uint16_t clock_offset, bool role_switch);

    /** Builds Disconnect's parameters in @p out, 3 bytes. */
    size_t hci_disconnect(uint8_t *out, uint16_t handle, uint8_t reason);

    /** The parameters DOS64 asks of an LE connection: 30 to 50 ms, no latency, a timeout of 420 ms. */
    hci_le_parameters hci_le_default_parameters(void);

    /**
     * Whether LE parameters are within the specification's limits (volume 4, part E, 7.8.12): intervals from 7.5 ms
     * to 4 s, the least first, a latency up to 499, and a timeout from 100 ms to 32 s, longer than twice the longest
     * interval times one plus the latency.
     */
    bool hci_le_parameters_valid(const hci_le_parameters *p);

    /**
     * Builds LE Create Connection's parameters in @p out, 25 bytes: to @p address of @p address_type
     * (BT_ADDRESS_LE_PUBLIC or BT_ADDRESS_LE_RANDOM), from DOS64's public address, scanning 30 ms of each 60 ms.
     */
    size_t hci_le_create_connection(uint8_t *out, const uint8_t address[6], uint8_t address_type,
                                    const hci_le_parameters *p);

    /** As hci_le_create_connection(), for LE Extended Create Connection on the 1M PHY: 26 bytes. */
    size_t hci_le_extended_create_connection(uint8_t *out, const uint8_t address[6], uint8_t address_type,
                                             const hci_le_parameters *p);

    /**
     * Builds LE Connection Update's parameters in @p out, 14 bytes, which LE Remote Connection Parameter Request
     * Reply's are too.
     */
    size_t hci_le_connection_update(uint8_t *out, uint16_t handle, const hci_le_parameters *p);

    /**
     * Builds an ACL packet in @p out, its header and @p length bytes of @p data, for @p handle with the packet
     * boundary flag @p boundary (HCI_ACL_*): its size.
     */
    size_t hci_acl(uint8_t *out, uint16_t handle, uint8_t boundary, const uint8_t *data, size_t length);

    /**
     * Takes an ACL packet apart: its handle, boundary flag and data. False when it is shorter than its header says.
     */
    bool hci_acl_parse(const uint8_t *packet, size_t length, uint16_t *handle, uint8_t *boundary, const uint8_t **data,
                       size_t *data_length);

    /** A Connection Complete, LE Connection Complete or LE Enhanced Connection Complete event. */
    bool hci_connection_complete(const uint8_t *event, size_t length, hci_connection *out);

    /** A Disconnection Complete event. */
    bool hci_disconnection_complete(const uint8_t *event, size_t length, uint8_t *status, uint16_t *handle,
                                    uint8_t *reason);

    /** A Connection Request event: who calls, its class of device and the link it asks for. */
    bool hci_connection_request(const uint8_t *event, size_t length, uint8_t address[6], uint32_t *device_class,
                                uint8_t *link_type);

    /** A Role Change event. */
    bool hci_role_change(const uint8_t *event, size_t length, uint8_t *status, uint8_t address[6], uint8_t *role);

    /**
     * A Number of Completed Packets event: its handles and their counts, at most @p max, each handle's fields
     * together as controllers send them; their number, 0 for another event or one too short.
     */
    int hci_completed_packets(const uint8_t *event, size_t length, uint16_t *handles, uint16_t *counts, int max);

    /**
     * An LE Connection Update Complete event: the interval chosen in interval_min and interval_max, the latency and
     * the timeout.
     */
    bool hci_le_connection_update_complete(const uint8_t *event, size_t length, uint8_t *status, uint16_t *handle,
                                           hci_le_parameters *p);

    /** An LE Remote Connection Parameter Request event. */
    bool hci_le_parameter_request(const uint8_t *event, size_t length, uint16_t *handle, hci_le_parameters *p);

    /**
     * Read Buffer Size's return parameters, after the status: the longest ACL packet's data and how many the
     * controller holds. False when they are too short or tell no buffers.
     */
    bool hci_buffer_size(const uint8_t *parameters, size_t length, uint16_t *acl_length, uint16_t *acl_packets);

    /**
     * LE Read Buffer Size's, as hci_buffer_size(): a length of 0 tells LE shares BR/EDR's buffers, and so it returns
     * true with both 0.
     */
    bool hci_le_buffer_size(const uint8_t *parameters, size_t length, uint16_t *acl_length, uint16_t *acl_packets);

    /**
     * Takes the extended inquiry response's or advertising data's structures (Supplement, part A) into @p heard: the
     * names, complete or shortened, the class of device, the appearance.
     */
    void bt_parse_data(const uint8_t *data, size_t length, bt_heard *heard);

    /**
     * Copies a name of @p length bytes, ending at its first NUL, as UTF-8 cut at a character's boundary to fit
     * BT_NAME_MAX bytes; bytes that are not UTF-8, and control characters, become '?'. Its length.
     */
    size_t bt_copy_name(char out[BT_NAME_MAX + 1], const uint8_t *name, size_t length);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_BLUETOOTH_HCI_H