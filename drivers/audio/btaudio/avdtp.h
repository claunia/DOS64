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
 * @file avdtp.h
 * @brief AVDTP's packets for BTAUDIO.SYS, what touches no channel (D358, D372): signalling built, fragmented, put
 * together and taken apart, SBC's codec information element and the configuration chosen from a sink's, and the media
 * packets that carry SBC frames.
 *
 * Written from the Audio/Video Distribution Transport Protocol's specification (AVDTP 1.3), chapters 7.2 and 8, and
 * A2DP 1.3.2's section 4.3 (SBC's codec information element, media packet header and payload). DOS64 is the source
 * (SRC): it discovers the sink's stream end points, asks their capabilities, configures, opens and starts one, and
 * sends it media packets.
 */

#ifndef DOS64_DRIVERS_AUDIO_BTAUDIO_AVDTP_H
#define DOS64_DRIVERS_AUDIO_BTAUDIO_AVDTP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "sbc.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define AVDTP_PSM 0x0019  ///< L2CAP's protocol/service multiplexer of AVDTP, for signalling and media channels alike.

/// Signal identifiers (table 8.6).
#define AVDTP_DISCOVER             0x01
#define AVDTP_GET_CAPABILITIES     0x02
#define AVDTP_SET_CONFIGURATION    0x03
#define AVDTP_GET_CONFIGURATION    0x04
#define AVDTP_RECONFIGURE          0x05
#define AVDTP_OPEN                 0x06
#define AVDTP_START                0x07
#define AVDTP_CLOSE                0x08
#define AVDTP_SUSPEND              0x09
#define AVDTP_ABORT                0x0A
#define AVDTP_SECURITY_CONTROL     0x0B
#define AVDTP_GET_ALL_CAPABILITIES 0x0C
#define AVDTP_DELAY_REPORT         0x0D

/// Message types (table 8.5).
#define AVDTP_COMMAND        0
#define AVDTP_GENERAL_REJECT 1
#define AVDTP_ACCEPT         2
#define AVDTP_REJECT         3

/// Packet types (table 8.4).
#define AVDTP_PACKET_SINGLE   0
#define AVDTP_PACKET_START    1
#define AVDTP_PACKET_CONTINUE 2
#define AVDTP_PACKET_END      3

/// Service categories (table 8.47).
#define AVDTP_MEDIA_TRANSPORT    0x01
#define AVDTP_REPORTING          0x02
#define AVDTP_RECOVERY           0x03
#define AVDTP_CONTENT_PROTECTION 0x04
#define AVDTP_HEADER_COMPRESSION 0x05
#define AVDTP_MULTIPLEXING       0x06
#define AVDTP_MEDIA_CODEC        0x07
#define AVDTP_DELAY_REPORTING    0x08

/// Error codes (8.20.6.2).
#define AVDTP_BAD_HEADER_FORMAT         0x01
#define AVDTP_BAD_LENGTH                0x11
#define AVDTP_BAD_ACP_SEID              0x12
#define AVDTP_SEP_IN_USE                0x13
#define AVDTP_SEP_NOT_IN_USE            0x14
#define AVDTP_BAD_SERV_CATEGORY         0x17
#define AVDTP_BAD_PAYLOAD_FORMAT        0x18
#define AVDTP_NOT_SUPPORTED_COMMAND     0x19
#define AVDTP_INVALID_CAPABILITIES      0x1A
#define AVDTP_UNSUPPORTED_CONFIGURATION 0x29
#define AVDTP_BAD_STATE                 0x31

/// The Assigned Numbers' media type and codec type of SBC audio.
#define AVDTP_MEDIA_AUDIO 0x00
#define AVDTP_CODEC_SBC   0x00

#define AVDTP_TSEP_SOURCE 0
#define AVDTP_TSEP_SINK   1

#define AVDTP_MESSAGE_MAX 512  ///< A signalling message put together at most.
#define AVDTP_SEPS_MAX    32   ///< Stream end points a discovery's answer gives at most kept.

/// SBC's codec information element (A2DP, figure 4.1): the bits of its first two bytes.
#define AVDTP_SBC_16000        0x80
#define AVDTP_SBC_32000        0x40
#define AVDTP_SBC_44100        0x20
#define AVDTP_SBC_48000        0x10
#define AVDTP_SBC_MONO         0x08
#define AVDTP_SBC_DUAL_CHANNEL 0x04
#define AVDTP_SBC_STEREO       0x02
#define AVDTP_SBC_JOINT_STEREO 0x01
#define AVDTP_SBC_BLOCKS_4     0x80
#define AVDTP_SBC_BLOCKS_8     0x40
#define AVDTP_SBC_BLOCKS_12    0x20
#define AVDTP_SBC_BLOCKS_16    0x10
#define AVDTP_SBC_SUBBANDS_4   0x08
#define AVDTP_SBC_SUBBANDS_8   0x04
#define AVDTP_SBC_SNR          0x02
#define AVDTP_SBC_LOUDNESS     0x01

#define AVDTP_RTP_HEADER         12  ///< The media packet header without CSRCs (7.2.1).
#define AVDTP_SBC_PAYLOAD_HEADER 1   ///< SBC's media payload header (A2DP, figure 4.3).
#define AVDTP_PAYLOAD_TYPE       96  ///< The RTP payload type sent, the first of the dynamic range.

    /** A signalling message, whole: what avdtp_receive() gives and the builders make. */
    typedef struct
    {
        uint8_t        label;   ///< The transaction label, 0 to 15.
        uint8_t        type;    ///< AVDTP_COMMAND, AVDTP_ACCEPT, AVDTP_REJECT or AVDTP_GENERAL_REJECT.
        uint8_t        signal;  ///< The signal identifier.
        const uint8_t *params;  ///< What follows the signal identifier.
        size_t         length;
    } avdtp_message;

    /** Puts a fragmented message together from its packets, one channel's. */
    typedef struct
    {
        uint8_t buffer[AVDTP_MESSAGE_MAX];
        size_t  length;
        uint8_t label, type, signal;
        uint8_t remaining;  ///< Packets still to come; 0 when no message is being put together.
        size_t  size;       ///< The start packet's length, which no later packet may exceed (8.4.5).
    } avdtp_assembler;

    /** A stream end point, as a discovery answers (table 8.8). */
    typedef struct
    {
        uint8_t seid;
        bool    in_use;
        uint8_t media_type;
        uint8_t tsep;  ///< AVDTP_TSEP_SOURCE or AVDTP_TSEP_SINK.
    } avdtp_sep;

    /** What a stream end point's capabilities, or a configuration, say. */
    typedef struct
    {
        bool    media_transport;
        bool    reporting;
        bool    delay_reporting;
        bool    content_protection;
        bool    codec;       ///< A media codec capability was there.
        uint8_t media_type;  ///< Its media type and codec type.
        uint8_t codec_type;
        uint8_t sbc[4];  ///< SBC's information element, when the codec is SBC with four bytes of it.
        bool    has_sbc;
    } avdtp_capabilities;

    /** A media stream's RTP state: what the next packet's header carries. */
    typedef struct
    {
        uint16_t sequence;
        uint32_t timestamp;  ///< In samples, at the stream's sampling frequency (A2DP, 4.3.3.1).
        uint32_t ssrc;
    } avdtp_media;

    // ---- Signalling: building -------------------------------------------------------------------------------------

    /** A message as one single packet: its header, signal identifier and @p length bytes of @p params. Returns its
     * bytes, 0 if @p size is too small. */
    size_t avdtp_build(uint8_t *out, size_t size, uint8_t label, uint8_t type, uint8_t signal, const uint8_t *params,
                       size_t length);

    /** Discover. */
    size_t avdtp_discover(uint8_t *out, size_t size, uint8_t label);

    /** A command whose only parameter is an ACP SEID: Get (All) Capabilities, Get Configuration, Open, Close, Abort;
     * and Start and Suspend of one stream. */
    size_t avdtp_seid_command(uint8_t *out, size_t size, uint8_t label, uint8_t signal, uint8_t seid);

    /** Set Configuration: the sink's ACP SEID and DOS64's INT SEID, media transport, SBC with @p sbc (one bit set in
     * each of its fields), and delay reporting if asked. */
    size_t avdtp_set_configuration(uint8_t *out, size_t size, uint8_t label, uint8_t acp_seid, uint8_t int_seid,
                                   const uint8_t sbc[4], bool delay_reporting);

    /** Delay Report: the sink's delay in tenths of milliseconds (8.19.1). */
    size_t avdtp_delay_report(uint8_t *out, size_t size, uint8_t label, uint8_t seid, uint16_t delay);

    /** The packets a message of @p length bytes (header included, as avdtp_build() makes it) needs within an L2CAP
     * MTU of @p mtu: 1 if it fits whole, else a start packet, continue packets and an end packet; 0 if it cannot be
     * sent (an MTU under 4 bytes, or more than 255 packets). */
    unsigned avdtp_packets(size_t length, size_t mtu);

    /** Packet @p index of avdtp_packets() of a message: the message itself when it fits, else its start (with the
     * number of packets), continue or end packet. Start and continue packets are @p mtu bytes, the end packet at most
     * that (8.4.5). Returns its bytes, 0 if @p size is too small or @p index too large. */
    size_t avdtp_packet(const uint8_t *message, size_t length, size_t mtu, unsigned index, uint8_t *out, size_t size);

    // ---- Signalling: taking apart ---------------------------------------------------------------------------------

    /** Empties an assembler. */
    void avdtp_assembler_reset(avdtp_assembler *assembler);

    /**
     * Takes one packet of the signalling channel. Returns 1 when a message is whole, in @p message (pointing into the
     * packet for a single one, into the assembler for a fragmented one); 0 when it waits for more packets; -1 for a
     * packet to throw away: too short, a reserved signal, a continue or end packet with no start, a start packet in
     * the middle of another message (which is dropped), more packets than the start said, or one longer than it
     * (8.4.6).
     */
    int avdtp_receive(avdtp_assembler *assembler, const uint8_t *packet, size_t length, avdtp_message *message);

    /** A Discover response's stream end points; returns how many, at most @p max. */
    unsigned avdtp_parse_discover(const avdtp_message *message, avdtp_sep *seps, unsigned max);

    /** The service capabilities of a Get (All) Capabilities response, or of a Set Configuration command's after its
     * two SEIDs. False if one runs past the end. */
    bool avdtp_parse_capabilities(const uint8_t *params, size_t length, avdtp_capabilities *capabilities);

    /** The ACP SEID and delay of a Delay Report command. */
    bool avdtp_parse_delay_report(const avdtp_message *message, uint8_t *seid, uint16_t *delay);

    /** The error code of a reject: its last byte (8.6.3 and on: after the service category or SEID some add). */
    uint8_t avdtp_error_code(const avdtp_message *message);

    // ---- SBC's configuration --------------------------------------------------------------------------------------

    /**
     * Chooses a configuration from a sink's SBC capabilities: 48 kHz, else 44.1, 32 and 16; joint stereo, else
     * stereo, dual channel and mono; 16 blocks, else 12, 8 and 4; 8 subbands, else 4; loudness, else SNR; and the
     * largest bitpool the sink takes up to A2DP's high quality (table 4.7: 53 at 44.1 kHz and 51 at 48 kHz in two
     * channels, 31 and 29 in mono, the same as 48 kHz's below), within what the mode allows. Writes the information
     * element to configure (@p chosen, one bit a field, the sink's minimum bitpool and the one chosen) and the
     * encoder's configuration. False if they share nothing.
     */
    bool avdtp_sbc_choose(const uint8_t capabilities[4], uint8_t chosen[4], sbc_config *config);

    /** The encoder's configuration of a configured information element (one bit a field) with @p bitpool. */
    bool avdtp_sbc_config(const uint8_t element[4], uint8_t bitpool, sbc_config *config);

    // ---- Media packets --------------------------------------------------------------------------------------------

    /** Starts a stream's RTP state: sequence and timestamp from what the caller gives (RFC 3550 wants them random). */
    void avdtp_media_init(avdtp_media *media, uint16_t sequence, uint32_t timestamp, uint32_t ssrc);

    /** How many whole frames of @p frame_length bytes one media packet within @p mtu carries: up to 15, 0 if not even
     * one fits (and frames must be fragmented). */
    unsigned avdtp_media_frames(size_t frame_length, size_t mtu);

    /**
     * A media packet of @p count whole SBC frames of @p frame_length bytes each, @p samples samples a channel each:
     * the RTP header (version 2, payload type 96, the stream's sequence, timestamp and SSRC) and SBC's payload header
     * with the frames' count, then the frames. Advances the sequence by one and the timestamp by the frames' samples.
     * Returns its bytes, 0 if @p count is 0, over 15, or the packet would exceed @p mtu or @p size.
     */
    size_t avdtp_media_packet(avdtp_media *media, const uint8_t *frames, size_t frame_length, unsigned count,
                              unsigned samples, size_t mtu, uint8_t *out, size_t size);

    /** The media packets one frame too long for an MTU is cut into (A2DP, 4.3.4 (b)), 0 if over 15. */
    unsigned avdtp_media_fragments(size_t frame_length, size_t mtu);

    /** Fragment @p index of a frame cut as avdtp_media_fragments() says: all but the last fill the MTU, all carry the
     * frame's timestamp, and the payload header has F, S on the first, L on the last, and the fragments left, this
     * one included. The sequence advances each packet, the timestamp after the last. */
    size_t avdtp_media_fragment(avdtp_media *media, const uint8_t *frame, size_t frame_length, unsigned samples,
                                size_t mtu, unsigned index, uint8_t *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif