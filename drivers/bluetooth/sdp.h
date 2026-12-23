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
 * @file sdp.h
 * @brief Bluetooth's Service Discovery Protocol, its client's pure half (D358, D373): data elements taken apart, the
 * ServiceSearchAttributeRequest built and its responses put together across their continuation states, and what
 * DOS64 needs of a record: a HID device's report descriptor, PSMs and flags, an A2DP sink's AVDTP PSM and versions.
 *
 * Written from the Bluetooth Core Specification 5.4, volume 3, part B (SDP), the Assigned Numbers (UUIDs and the
 * attribute IDs), the Human Interface Device Profile 1.1.1, section 5.3 (its SDP attributes), and the Advanced Audio
 * Distribution Profile 1.3, section 5.3 (the sink's record). SDP is big-endian. Nothing here touches L2CAP: the
 * caller sends the PDUs built and hands over the PDUs received.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_SDP_H
#define DOS64_DRIVERS_BLUETOOTH_SDP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/// The PSM of SDP's L2CAP channel.
#define SDP_PSM 0x0001

/// Data element types (part B, 3.2).
#define SDP_NIL         0
#define SDP_UINT        1
#define SDP_INT         2
#define SDP_UUID        3
#define SDP_TEXT        4
#define SDP_BOOL        5
#define SDP_SEQUENCE    6
#define SDP_ALTERNATIVE 7
#define SDP_URL         8

/// PDU IDs (part B, 4.2).
#define SDP_ERROR_RESPONSE                    0x01
#define SDP_SERVICE_SEARCH_REQUEST            0x02
#define SDP_SERVICE_SEARCH_RESPONSE           0x03
#define SDP_SERVICE_ATTRIBUTE_REQUEST         0x04
#define SDP_SERVICE_ATTRIBUTE_RESPONSE        0x05
#define SDP_SERVICE_SEARCH_ATTRIBUTE_REQUEST  0x06
#define SDP_SERVICE_SEARCH_ATTRIBUTE_RESPONSE 0x07

#define SDP_PDU_HEADER       5   ///< PDU ID, transaction ID and parameters' length.
#define SDP_CONTINUATION_MAX 16  ///< Bytes of a continuation state.
#define SDP_PATTERN_MAX      12  ///< UUIDs of a ServiceSearchPattern.
#define SDP_RANGES_MAX       16  ///< Attribute IDs or ranges a query asks for.
#define SDP_DEPTH_MAX        8   ///< Sequences nested, at most, in what sdp_validate() accepts.

/// Universal attribute IDs (part B, 5.1).
#define SDP_ATTR_SERVICE_RECORD_HANDLE          0x0000
#define SDP_ATTR_SERVICE_CLASS_ID_LIST          0x0001
#define SDP_ATTR_PROTOCOL_DESCRIPTOR_LIST       0x0004
#define SDP_ATTR_BROWSE_GROUP_LIST              0x0005
#define SDP_ATTR_PROFILE_DESCRIPTOR_LIST        0x0009
#define SDP_ATTR_ADDITIONAL_PROTOCOL_DESCRIPTOR 0x000D
#define SDP_ATTR_SERVICE_NAME                   0x0100  ///< With the primary language's base, 0x0100.

/// The HID profile's attributes (HID 1.1.1, 5.3).
#define SDP_ATTR_HID_PARSER_VERSION       0x0201
#define SDP_ATTR_HID_DEVICE_SUBCLASS      0x0202
#define SDP_ATTR_HID_COUNTRY_CODE         0x0203
#define SDP_ATTR_HID_VIRTUAL_CABLE        0x0204
#define SDP_ATTR_HID_RECONNECT_INITIATE   0x0205
#define SDP_ATTR_HID_DESCRIPTOR_LIST      0x0206
#define SDP_ATTR_HID_LANGID_BASE_LIST     0x0207
#define SDP_ATTR_HID_BATTERY_POWER        0x0209
#define SDP_ATTR_HID_REMOTE_WAKE          0x020A
#define SDP_ATTR_HID_SUPERVISION_TIMEOUT  0x020C
#define SDP_ATTR_HID_NORMALLY_CONNECTABLE 0x020D
#define SDP_ATTR_HID_BOOT_DEVICE          0x020E

/// A2DP's SupportedFeatures, and HFP's, the same attribute.
#define SDP_ATTR_A2DP_SUPPORTED_FEATURES 0x0311
#define SDP_ATTR_SUPPORTED_FEATURES      0x0311

/// The Headset profile's Remote Audio Volume Control, a headset's (HSP 1.2, 5.3).
#define SDP_ATTR_REMOTE_AUDIO_VOLUME 0x0302

/// 16-bit UUIDs of the Assigned Numbers: protocols and service classes.
#define SDP_UUID_SDP                0x0001
#define SDP_UUID_RFCOMM             0x0003
#define SDP_UUID_L2CAP              0x0100
#define SDP_UUID_HIDP               0x0011
#define SDP_UUID_AVDTP              0x0019
#define SDP_UUID_PUBLIC_BROWSE_ROOT 0x1002
#define SDP_UUID_SERIAL_PORT        0x1101
#define SDP_UUID_HEADSET            0x1108  ///< The Headset profile, and a headset's service class.
#define SDP_UUID_HEADSET_AG         0x1112  ///< The Headset profile's audio gateway.
#define SDP_UUID_HANDSFREE          0x111E
#define SDP_UUID_HANDSFREE_AG       0x111F
#define SDP_UUID_HEADSET_HS         0x1131  ///< A headset's service class, HSP 1.2's.
#define SDP_UUID_GENERIC_AUDIO      0x1203
#define SDP_UUID_AUDIO_SOURCE       0x110A
#define SDP_UUID_AUDIO_SINK         0x110B
#define SDP_UUID_ADVANCED_AUDIO     0x110D
#define SDP_UUID_HID                0x1124
#define SDP_UUID_PNP_INFORMATION    0x1200

/// The PSMs HID uses when its record names none (HID 1.1.1, 5.2.2).
#define SDP_HID_CONTROL_PSM   0x0011
#define SDP_HID_INTERRUPT_PSM 0x0013

/// The type of a report descriptor in a HIDDescriptorList, as USB's class descriptor numbers it.
#define SDP_HID_REPORT_DESCRIPTOR 0x22

/// sdp_query_response()'s results, and an Error Response's codes beside them, negated.
#define SDP_QUERY_DONE      0   ///< The whole answer is in the buffer.
#define SDP_QUERY_MORE      1   ///< Send sdp_query_request()'s next PDU.
#define SDP_QUERY_MALFORMED -1  ///< A PDU that is not one, or does not answer the request.
#define SDP_QUERY_TOO_LONG  -2  ///< The answer does not fit the buffer.
#define SDP_QUERY_ERROR     -3  ///< The server answered with an Error Response: see sdp_query's error.

    /** A data element: its type, and where its value is. */
    typedef struct
    {
        uint8_t        type;    ///< SDP_*.
        const uint8_t *data;    ///< Its value, after its header.
        uint32_t       length;  ///< Bytes of its value.
        size_t         size;    ///< Bytes of the element, its header included.
    } sdp_element;

    /**
     * Takes apart the data element at @p p, which has @p length bytes left: its header (type and size descriptor,
     * and the length that follows for the variable sizes), checked against what the type allows and against the bytes
     * there are. Its contents are not looked into: sdp_validate() or sdp_next() check those.
     */
    bool sdp_element_parse(const uint8_t *p, size_t length, sdp_element *out);

    /**
     * Checks a whole data element and everything nested in it, up to SDP_DEPTH_MAX sequences deep: every header valid
     * and every element inside its sequence's bounds, with nothing left over.
     */
    bool sdp_validate(const uint8_t *p, size_t length);

    /**
     * The next element of a sequence or alternative: @p cursor starts at 0, and advances. False at its end, or when
     * the element there is malformed or overruns the sequence.
     */
    bool sdp_next(const sdp_element *sequence, size_t *cursor, sdp_element *out);

    /** An unsigned or signed integer's value, of up to 8 bytes, or a boolean's. False for another type or size. */
    bool sdp_uint(const sdp_element *e, uint64_t *value);
    bool sdp_int(const sdp_element *e, int64_t *value);

    /** A UUID's 128 bits, big-endian, the short ones put in the Bluetooth Base UUID. False for another type. */
    bool sdp_uuid128(const sdp_element *e, uint8_t uuid[16]);

    /** Whether @p e is the UUID whose 16 bits are @p uuid16, whatever its size. */
    bool sdp_uuid_is(const sdp_element *e, uint16_t uuid16);

    /** An attribute's value in a record (a sequence of ID and value pairs). False when it has none. */
    bool sdp_attribute(const sdp_element *record, uint16_t id, sdp_element *value);

    /** Whether a record's ServiceClassIDList holds @p uuid16. */
    bool sdp_record_has_class(const sdp_element *record, uint16_t uuid16);

    /**
     * The PSM and the version of a protocol descriptor list (a sequence of protocols, each a sequence of a UUID and
     * its parameters), carried over L2CAP: the PSM is L2CAP's parameter, and @p version, when not NULL, the first
     * parameter of the protocol @p protocol16 (AVDTP's version), 0 without one. False when the list has no L2CAP or no
     * @p protocol16.
     */
    bool sdp_protocol_psm(const sdp_element *list, uint16_t protocol16, uint16_t *psm, uint16_t *version);

    /** The version of @p profile16 in a record's BluetoothProfileDescriptorList, or 0. */
    uint16_t sdp_profile_version(const sdp_element *record, uint16_t profile16);

    /**
     * Builds a ServiceSearchAttributeRequest in @p out, which has @p room bytes: the pattern's 16-bit UUIDs, the
     * attribute IDs asked for, each of @p ranges an ID range (first << 16 | last; first == last asks for one), the
     * most bytes of attribute lists each response may carry, and the continuation state of the response before, of
     * @p continuation_length bytes (0 for the first request). Its length, 0 when it does not fit or asks too much.
     */
    size_t sdp_search_attribute_request(uint8_t *out, size_t room, uint16_t transaction, const uint16_t *uuids,
                                        size_t uuid_count, const uint32_t *ranges, size_t range_count,
                                        uint16_t max_bytes, const uint8_t *continuation, size_t continuation_length);

    /** A ServiceSearchAttributeRequest's whole exchange: its responses' attribute lists put together. */
    typedef struct
    {
        uint16_t transaction;  ///< The ID of the request sent last.
        uint16_t uuids[SDP_PATTERN_MAX];
        uint8_t  uuid_count;
        uint8_t  range_count;
        uint32_t ranges[SDP_RANGES_MAX];
        uint16_t max_bytes;
        uint8_t  continuation[SDP_CONTINUATION_MAX];
        uint8_t  continuation_length;
        uint16_t error;   ///< An Error Response's ErrorCode, after SDP_QUERY_ERROR.
        uint8_t *buffer;  ///< The attribute lists, their bytes as the server sends them.
        size_t   room;
        size_t   have;
    } sdp_query;

    /**
     * Starts a query of the records holding all of @p uuids for the attribute @p ranges, into @p buffer, of @p room
     * bytes; @p max_bytes is the most each response may carry (the L2CAP MTU's share). False when it asks too much.
     */
    bool sdp_query_init(sdp_query *q, uint8_t *buffer, size_t room, const uint16_t *uuids, size_t uuid_count,
                        const uint32_t *ranges, size_t range_count, uint16_t max_bytes);

    /** The next request to send, with a new transaction ID and the continuation state received last; its length. */
    size_t sdp_query_request(sdp_query *q, uint8_t *out, size_t room);

    /** Takes a response: SDP_QUERY_DONE, SDP_QUERY_MORE, or an error (SDP_QUERY_MALFORMED and the others). */
    int sdp_query_response(sdp_query *q, const uint8_t *pdu, size_t length);

    /**
     * After SDP_QUERY_DONE, the attribute lists as one data element (a sequence of records, each a sequence of ID
     * and value pairs), checked with sdp_validate(). False when they are malformed.
     */
    bool sdp_query_result(const sdp_query *q, sdp_element *lists);

    /** What a HID device's record tells (HID 1.1.1, 5.3). */
    typedef struct
    {
        uint16_t       control_psm;    ///< SDP_HID_CONTROL_PSM when the record names none.
        uint16_t       interrupt_psm;  ///< SDP_HID_INTERRUPT_PSM when the record names none.
        uint16_t       profile_version;
        uint16_t       parser_version;
        uint8_t        subclass;  ///< As a class of device's minor class: 40h keyboard, 80h pointer, 08h gamepad...
        uint8_t        country_code;
        const uint8_t *descriptor;  ///< The report descriptor, in the query's buffer; NULL without one.
        size_t         descriptor_length;
        bool           virtual_cable;
        bool           reconnect_initiate;    ///< The device calls the host back after a disconnection.
        bool           normally_connectable;  ///< It listens for the host's calls (false when not told).
        bool           boot_device;           ///< It speaks the boot protocol.
        bool           battery_power;
        bool           remote_wake;
        uint16_t       supervision_timeout;  ///< Slots; 0 when not told.
    } sdp_hid_info;

    /**
     * Finds the first HID record (its ServiceClassIDList holding 0x1124) with a report descriptor in its
     * HIDDescriptorList and reads it into @p out; what else it lacks stays 0 and false (devices leave out attributes
     * the profile calls mandatory). False when there is none.
     */
    bool sdp_hid_record(const sdp_element *lists, sdp_hid_info *out);

    /** What an A2DP sink's record tells (A2DP 1.3, 5.3). */
    typedef struct
    {
        uint16_t psm;            ///< AVDTP's PSM, 0x0019.
        uint16_t avdtp_version;  ///< 0x0103 for AVDTP 1.3.
        uint16_t a2dp_version;   ///< Of the Advanced Audio Distribution profile, 0x0103 for 1.3; 0 when not told.
        uint16_t features;       ///< Its SupportedFeatures: 1 headphone, 2 speaker, 4 recorder, 8 amplifier.
    } sdp_a2dp_info;

    /** Finds the first A2DP sink's record (Audio Sink, 0x110B) of @p lists. False when there is none. */
    bool sdp_a2dp_sink_record(const sdp_element *lists, sdp_a2dp_info *out);

    /**
     * The RFCOMM server channel of a protocol descriptor list (L2CAP, then RFCOMM with its channel): false when it has
     * none (D383).
     */
    bool sdp_rfcomm_channel(const sdp_element *list, uint8_t *channel);

    /** A service reached over RFCOMM, as sdp_rfcomm_record() finds it. */
    typedef struct
    {
        uint8_t  channel;        ///< Its RFCOMM server channel, 1 to 30.
        uint16_t service_class;  ///< Which of the classes asked for its record has.
        uint16_t version;        ///< Of the profile asked for, in its BluetoothProfileDescriptorList; 0 when not told.
        uint16_t features;       ///< Its SupportedFeatures (HFP's), 0 when it has none.
        bool     remote_volume;  ///< A headset's Remote Audio Volume Control (HSP).
    } sdp_rfcomm_info;

    /**
     * Finds the first record of @p lists whose ServiceClassIDList holds one of the @p count classes, in the order they
     * are given, with an RFCOMM channel; @p profile16 names the profile whose version is wanted. False when none has.
     */
    bool sdp_rfcomm_record(const sdp_element *lists, const uint16_t *classes, int count, uint16_t profile16,
                           sdp_rfcomm_info *out);

    /**
     * Builds a service record reached over RFCOMM channel @p channel, for the server's records: its handle 0 (the
     * server gives it one), the @p count service classes, L2CAP and RFCOMM, the public browse group, profile
     * @p profile16 of @p version, @p name when not NULL (ServiceName), and SupportedFeatures when @p features is not
     * negative. Its bytes, at most @p room, or 0 when they do not fit.
     */
    size_t sdp_rfcomm_service(uint8_t *out, size_t room, const uint16_t *classes, int count, uint8_t channel,
                              uint16_t profile16, uint16_t version, const char *name, int32_t features);

    /// The server's (part B, 4.4): its error codes, and the most bytes of an answer it puts together.
#define SDP_ERROR_INVALID_HANDLE 0x0002
#define SDP_ERROR_INVALID_SYNTAX 0x0003
#define SDP_ERROR_INVALID_SIZE   0x0004
#define SDP_ERROR_INVALID_STATE  0x0005
#define SDP_SERVER_ANSWER_MAX    1024

    /**
     * One of DOS64's own records, as its SDP server gives it: a data element sequence of attribute ID and value pairs,
     * in increasing ID order, the first its ServiceRecordHandle (attribute 0000h, a 32-bit unsigned integer).
     */
    typedef struct
    {
        const uint8_t *data;
        size_t         length;
    } sdp_record;

    /**
     * The server's answer to the request @p request of @p length bytes, made of @p records: a ServiceSearchResponse,
     * a ServiceAttributeResponse or a ServiceSearchAttributeResponse, or an Error Response, with the request's
     * transaction ID. A record matches a ServiceSearchPattern when every UUID of the pattern is somewhere in it. An
     * answer longer than the client takes is given in parts, the continuation state the offset of the next. The bytes
     * written into @p out, at most @p room (SDP_PDU_HEADER + SDP_SERVER_ANSWER_MAX + 3 is enough), or 0 when the
     * request is too short to answer at all.
     */
    size_t sdp_server_answer(const sdp_record *records, int count, const uint8_t *request, size_t length, uint8_t *out,
                             size_t room);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_BLUETOOTH_SDP_H