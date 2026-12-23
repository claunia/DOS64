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
#define HCI_LINK_KEY_REQUEST_REPLY              HCI_OPCODE(0x01, 0x000B)
#define HCI_LINK_KEY_REQUEST_NEGATIVE_REPLY     HCI_OPCODE(0x01, 0x000C)
#define HCI_PIN_CODE_REQUEST_NEGATIVE_REPLY     HCI_OPCODE(0x01, 0x000E)
#define HCI_AUTHENTICATION_REQUESTED            HCI_OPCODE(0x01, 0x0011)
#define HCI_SET_CONNECTION_ENCRYPTION           HCI_OPCODE(0x01, 0x0013)
#define HCI_IO_CAPABILITY_REQUEST_REPLY         HCI_OPCODE(0x01, 0x002B)
#define HCI_USER_CONFIRMATION_REPLY             HCI_OPCODE(0x01, 0x002C)
#define HCI_USER_CONFIRMATION_NEGATIVE_REPLY    HCI_OPCODE(0x01, 0x002D)
#define HCI_USER_PASSKEY_REPLY                  HCI_OPCODE(0x01, 0x002E)
#define HCI_USER_PASSKEY_NEGATIVE_REPLY         HCI_OPCODE(0x01, 0x002F)
#define HCI_IO_CAPABILITY_NEGATIVE_REPLY        HCI_OPCODE(0x01, 0x0034)
#define HCI_SETUP_SYNCHRONOUS                   HCI_OPCODE(0x01, 0x0028)
#define HCI_ACCEPT_SYNCHRONOUS                  HCI_OPCODE(0x01, 0x0029)
#define HCI_REJECT_SYNCHRONOUS                  HCI_OPCODE(0x01, 0x002A)
#define HCI_ENHANCED_SETUP_SYNCHRONOUS          HCI_OPCODE(0x01, 0x003D)
#define HCI_ENHANCED_ACCEPT_SYNCHRONOUS         HCI_OPCODE(0x01, 0x003E)
#define HCI_SET_EVENT_MASK                      HCI_OPCODE(0x03, 0x0001)
#define HCI_RESET                               HCI_OPCODE(0x03, 0x0003)
#define HCI_WRITE_LOCAL_NAME                    HCI_OPCODE(0x03, 0x0013)
#define HCI_WRITE_PAGE_TIMEOUT                  HCI_OPCODE(0x03, 0x0018)
#define HCI_WRITE_SCAN_ENABLE                   HCI_OPCODE(0x03, 0x001A)
#define HCI_WRITE_CLASS_OF_DEVICE               HCI_OPCODE(0x03, 0x0024)
#define HCI_READ_VOICE_SETTING                  HCI_OPCODE(0x03, 0x0025)
#define HCI_WRITE_VOICE_SETTING                 HCI_OPCODE(0x03, 0x0026)
#define HCI_WRITE_INQUIRY_MODE                  HCI_OPCODE(0x03, 0x0045)
#define HCI_WRITE_SIMPLE_PAIRING_MODE           HCI_OPCODE(0x03, 0x0056)
#define HCI_WRITE_LE_HOST_SUPPORT               HCI_OPCODE(0x03, 0x006D)
#define HCI_WRITE_SECURE_CONNECTIONS_HOST       HCI_OPCODE(0x03, 0x007A)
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
#define HCI_LE_ENABLE_ENCRYPTION                HCI_OPCODE(0x08, 0x0019)
#define HCI_LE_LTK_REQUEST_NEGATIVE_REPLY       HCI_OPCODE(0x08, 0x001B)
#define HCI_LE_PARAMETER_REQUEST_REPLY          HCI_OPCODE(0x08, 0x0020)
#define HCI_LE_PARAMETER_REQUEST_NEGATIVE_REPLY HCI_OPCODE(0x08, 0x0021)
#define HCI_LE_EXTENDED_CREATE_CONNECTION       HCI_OPCODE(0x08, 0x0043)

/// Events (volume 4, part E, 7.7).
#define HCI_EV_INQUIRY_COMPLETE                0x01
#define HCI_EV_INQUIRY_RESULT                  0x02
#define HCI_EV_CONNECTION_COMPLETE             0x03
#define HCI_EV_CONNECTION_REQUEST              0x04
#define HCI_EV_DISCONNECTION_COMPLETE          0x05
#define HCI_EV_AUTHENTICATION_COMPLETE         0x06
#define HCI_EV_REMOTE_NAME_COMPLETE            0x07
#define HCI_EV_ENCRYPTION_CHANGE               0x08
#define HCI_EV_COMMAND_COMPLETE                0x0E
#define HCI_EV_COMMAND_STATUS                  0x0F
#define HCI_EV_HARDWARE_ERROR                  0x10
#define HCI_EV_ROLE_CHANGE                     0x12
#define HCI_EV_COMPLETED_PACKETS               0x13
#define HCI_EV_PIN_CODE_REQUEST                0x16
#define HCI_EV_LINK_KEY_REQUEST                0x17
#define HCI_EV_LINK_KEY_NOTIFICATION           0x18
#define HCI_EV_INQUIRY_RESULT_RSSI             0x22
#define HCI_EV_SYNC_CONNECTION_COMPLETE        0x2C
#define HCI_EV_SYNC_CONNECTION_CHANGED         0x2D
#define HCI_EV_EXTENDED_INQUIRY_RESULT         0x2F
#define HCI_EV_ENCRYPTION_KEY_REFRESH          0x30
#define HCI_EV_IO_CAPABILITY_REQUEST           0x31
#define HCI_EV_IO_CAPABILITY_RESPONSE          0x32
#define HCI_EV_USER_CONFIRMATION_REQUEST       0x33
#define HCI_EV_USER_PASSKEY_REQUEST            0x34
#define HCI_EV_SIMPLE_PAIRING_COMPLETE         0x36
#define HCI_EV_USER_PASSKEY_NOTIFICATION       0x3B
#define HCI_EV_KEYPRESS_NOTIFICATION           0x3C
#define HCI_EV_LE_META                         0x3E
#define HCI_LE_EV_CONNECTION_COMPLETE          0x01
#define HCI_LE_EV_ADVERTISING_REPORT           0x02
#define HCI_LE_EV_CONNECTION_UPDATE            0x03
#define HCI_LE_EV_LTK_REQUEST                  0x05
#define HCI_LE_EV_PARAMETER_REQUEST            0x06
#define HCI_LE_EV_ENHANCED_CONNECTION_COMPLETE 0x0A

/// Error codes (volume 1, part F), as statuses and reasons.
#define HCI_ERROR_UNKNOWN_CONNECTION      0x02
#define HCI_ERROR_PAGE_TIMEOUT            0x04
#define HCI_ERROR_AUTHENTICATION_FAILURE  0x05
#define HCI_ERROR_KEY_MISSING             0x06
#define HCI_ERROR_CONNECTION_TIMEOUT      0x08
#define HCI_ERROR_COMMAND_DISALLOWED      0x0C
#define HCI_ERROR_LIMITED_RESOURCES       0x0D
#define HCI_ERROR_SECURITY_REJECTED       0x0E
#define HCI_ERROR_UNACCEPTABLE_ADDRESS    0x0F
#define HCI_ERROR_REMOTE_USER             0x13
#define HCI_ERROR_LOCAL_HOST              0x16
#define HCI_ERROR_REPEATED_ATTEMPTS       0x17
#define HCI_ERROR_PAIRING_NOT_ALLOWED     0x18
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
#define HCI_COMMANDS_WRITE_SECURE_CONNECTIONS_HOST(c) HCI_FEATURE(c, 32, 3)
#define HCI_COMMANDS_ENHANCED_SETUP_SYNCHRONOUS(c)    HCI_FEATURE(c, 29, 3)
#define HCI_COMMANDS_ENHANCED_ACCEPT_SYNCHRONOUS(c)   HCI_FEATURE(c, 29, 4)

/// LMP features of synchronous links (volume 2, part C, 3.3).
#define HCI_FEATURE_SCO(f)         HCI_FEATURE(f, 1, 3)
#define HCI_FEATURE_HV3(f)         HCI_FEATURE(f, 1, 5)
#define HCI_FEATURE_TRANSPARENT(f) HCI_FEATURE(f, 2, 3)
#define HCI_FEATURE_ESCO(f)        HCI_FEATURE(f, 3, 7)
#define HCI_FEATURE_EDR_ESCO_2M(f) HCI_FEATURE(f, 5, 5)

/// Synchronous links' packet types, as Setup Synchronous Connection takes them: the basic rate's allowed when set, the
/// EDR ones (NO_*) not allowed when set (volume 4, part E, 7.1.26).
#define HCI_SCO_HV1     0x0001
#define HCI_SCO_HV2     0x0002
#define HCI_SCO_HV3     0x0004
#define HCI_SCO_EV3     0x0008
#define HCI_SCO_EV4     0x0010
#define HCI_SCO_EV5     0x0020
#define HCI_SCO_NO_2EV3 0x0040
#define HCI_SCO_NO_3EV3 0x0080
#define HCI_SCO_NO_2EV5 0x0100
#define HCI_SCO_NO_3EV5 0x0200
#define HCI_SCO_NO_EDR  0x03C0

/// Voice settings (volume 4, part E, 6.12): 16-bit linear samples in two's complement from the host, and the air's
/// coding.
#define HCI_VOICE_CVSD        0x0060
#define HCI_VOICE_TRANSPARENT 0x0063

/// Air modes, as Synchronous Connection Complete tells them.
#define HCI_AIR_MU_LAW      0x00
#define HCI_AIR_A_LAW       0x01
#define HCI_AIR_CVSD        0x02
#define HCI_AIR_TRANSPARENT 0x03

/// A SCO packet's header: its handle and packet status flag, and its data's length (volume 4, part E, 5.4.3).
#define HCI_SCO_HEADER 3
#define HCI_SCO_MAX    255

/// SCO data's packet status flags, as a controller tells them of what it received.
#define HCI_SCO_CORRECT   0
#define HCI_SCO_INVALID   1  ///< Possibly invalid.
#define HCI_SCO_NO_DATA   2
#define HCI_SCO_PART_LOST 3

/// Secure Simple Pairing's IO capabilities (volume 4, part E, 7.1.29), SMP's first four.
#define HCI_IO_DISPLAY_ONLY    0x00
#define HCI_IO_DISPLAY_YES_NO  0x01
#define HCI_IO_KEYBOARD_ONLY   0x02
#define HCI_IO_NO_INPUT_OUTPUT 0x03

/// Secure Simple Pairing's authentication requirements: their bit 0 asks for MITM protection.
#define HCI_AUTH_NO_BONDING 0x00
#define HCI_AUTH_DEDICATED  0x02
#define HCI_AUTH_GENERAL    0x04
#define HCI_AUTH_MITM       0x01

/// Keypress Notification's types (volume 4, part E, 7.7.49).
#define HCI_KEYPRESS_STARTED   0
#define HCI_KEYPRESS_ENTERED   1
#define HCI_KEYPRESS_ERASED    2
#define HCI_KEYPRESS_CLEARED   3
#define HCI_KEYPRESS_COMPLETED 4

/// Link key types of Link Key Notification: the odd ones of 4 to 8 are unauthenticated, 7 and 8 from P-256.
#define HCI_LINK_KEY_COMBINATION        0x00
#define HCI_LINK_KEY_UNAUTHENTICATED    0x04
#define HCI_LINK_KEY_AUTHENTICATED      0x05
#define HCI_LINK_KEY_CHANGED            0x06
#define HCI_LINK_KEY_UNAUTHENTICATED_SC 0x07
#define HCI_LINK_KEY_AUTHENTICATED_SC   0x08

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

    /**
     * A pairing's or encryption's event, taken apart by hci_pairing_event(): which fields hold something depends on
     * @p code.
     */
    typedef struct
    {
        uint8_t  code;           ///< HCI_EV_*, or HCI_LE_EV_LTK_REQUEST for LE's Long Term Key Request.
        uint8_t  status;         ///< Authentication Complete, Encryption Change, Key Refresh, Simple Pairing Complete.
        uint16_t handle;         ///< Authentication Complete, Encryption Change, Key Refresh, LTK Request.
        uint8_t  address[6];     ///< The events of BR/EDR's pairing, as HCI sends it.
        uint32_t value;          ///< User Confirmation Request's number, User Passkey Notification's passkey.
        uint8_t  io, oob, auth;  ///< IO Capability Response's.
        uint8_t  key[16];        ///< Link Key Notification's link key.
        uint8_t  key_type;       ///< Link Key Notification's HCI_LINK_KEY_*.
        uint8_t  encryption;     ///< Encryption Change's: 0 off, 1 on (E0, or AES-CCM on LE), 2 AES-CCM on BR/EDR.
        uint8_t  keypress;       ///< Keypress Notification's HCI_KEYPRESS_*.
        uint16_t ediv;           ///< LTK Request's.
        uint8_t  rand[8];
    } hci_pairing;

    /**
     * Takes a pairing's or encryption's event apart: Authentication Complete, Encryption Change, PIN Code Request, Link
     * Key Request and Notification, Encryption Key Refresh Complete, IO Capability Request and Response, User
     * Confirmation Request, User Passkey Request and Notification, Keypress Notification, Simple Pairing Complete, and
     * LE's Long Term Key Request. False for another event, or one too short.
     */
    bool hci_pairing_event(const uint8_t *event, size_t length, hci_pairing *out);

    /** Builds Link Key Request Reply's parameters in @p out, 22 bytes. */
    size_t hci_link_key_reply(uint8_t *out, const uint8_t address[6], const uint8_t key[16]);

    /** Builds IO Capability Request Reply's parameters in @p out, 9 bytes: no out-of-band data. */
    size_t hci_io_capability_reply(uint8_t *out, const uint8_t address[6], uint8_t io, uint8_t auth);

    /** Builds User Passkey Request Reply's parameters in @p out, 10 bytes. */
    size_t hci_passkey_reply(uint8_t *out, const uint8_t address[6], uint32_t passkey);

    /** Builds a command's parameters of an address and a byte, as IO Capability Request Negative Reply's: 7 bytes. */
    size_t hci_address_reason(uint8_t *out, const uint8_t address[6], uint8_t reason);

    /** Builds LE Enable Encryption's parameters in @p out, 28 bytes: the LTK, its EDIV and its Rand. */
    size_t hci_le_enable_encryption(uint8_t *out, uint16_t handle, const uint8_t rand[8], uint16_t ediv,
                                    const uint8_t ltk[16]);

    /** Builds a command's parameters of a handle and a byte, as Set Connection Encryption's: 3 bytes. */
    size_t hci_handle_byte(uint8_t *out, uint16_t handle, uint8_t value);

    /** Builds a command: its bytes in @p out, which takes HCI_COMMAND_HEADER + @p length of them; their count. */
    size_t hci_command(uint8_t *out, uint16_t opcode, const void *parameters, uint8_t length);

    /** The event mask DOS64 sets: the events of BR/EDR's inquiry, names, connections and pairing, and LE's. */
    uint64_t hci_event_mask(void);

    /** Packets put together from a stream of bytes, as USB's endpoints give them in pieces. */
    typedef struct
    {
        uint8_t  type;     ///< HCI_EVENT_PACKET, HCI_ACL_PACKET or HCI_SCO_PACKET.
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

    /** Read Buffer Size's SCO buffers: the longest SCO packet's data, and how many the controller holds (D383). */
    bool hci_sco_buffer_size(const uint8_t *parameters, size_t length, uint8_t *sco_length, uint16_t *sco_packets);

    /** A synchronous link's settings, as Setup and Accept Synchronous Connection take them (D383). */
    typedef struct
    {
        uint16_t packet_types;    ///< HCI_SCO_*.
        uint16_t max_latency;     ///< Milliseconds, FFFFh for any.
        uint8_t  retransmission;  ///< 0 none, 1 for power, 2 for quality, FFh any.
        uint16_t voice_setting;   ///< HCI_VOICE_*.
    } hci_sco_settings;

    /** Builds Setup Synchronous Connection's parameters in @p out, 17 bytes: 8000 bytes a second each way. */
    size_t hci_setup_synchronous(uint8_t *out, uint16_t handle, const hci_sco_settings *s);

    /** Builds Accept Synchronous Connection Request's parameters in @p out, 21 bytes. */
    size_t hci_accept_synchronous(uint8_t *out, const uint8_t address[6], const hci_sco_settings *s);

    /**
     * Builds Enhanced Setup Synchronous Connection's parameters in @p out, 59 bytes: the air's coding CVSD, or
     * transparent with @p transparent; the host's 16-bit linear samples at 8 kHz, or its transparent bytes, over HCI.
     */
    size_t hci_enhanced_setup_synchronous(uint8_t *out, uint16_t handle, const hci_sco_settings *s, bool transparent);

    /** Builds Enhanced Accept Synchronous Connection Request's parameters, as the setup's: 63 bytes. */
    size_t hci_enhanced_accept_synchronous(uint8_t *out, const uint8_t address[6], const hci_sco_settings *s,
                                           bool transparent);

    /** A synchronous link made or failed, or changed: Synchronous Connection Complete or Changed. */
    typedef struct
    {
        uint8_t  status;
        uint16_t handle;
        uint8_t  address[6];  ///< Complete's.
        uint8_t  link_type;   ///< HCI_LINK_SCO or HCI_LINK_ESCO; Complete's.
        uint8_t  interval, window;
        uint16_t rx_length, tx_length;
        uint8_t  air_mode;  ///< HCI_AIR_*; Complete's.
        bool     changed;   ///< Changed's.
    } hci_sync_connection;

    /** Takes a Synchronous Connection Complete or Changed event apart: false for another event, or one too short. */
    bool hci_sync_connection_event(const uint8_t *event, size_t length, hci_sync_connection *out);

    /** A SCO packet's handle, packet status flag and data: false when it is too short. */
    bool hci_sco_parse(const uint8_t *packet, size_t length, uint16_t *handle, uint8_t *status, const uint8_t **data,
                       size_t *data_length);

    /** Builds a SCO packet's header for @p length bytes of data on @p handle, in @p out: HCI_SCO_HEADER bytes. */
    size_t hci_sco_header(uint8_t *out, uint16_t handle, uint8_t length);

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