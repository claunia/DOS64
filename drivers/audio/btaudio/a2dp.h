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
 * @file a2dp.h
 * @brief BTAUDIO.SYS's stream: AVDTP's signalling as A2DP's source runs it, a state machine that touches no channel
 * (D378).
 *
 * Written from AVDTP 1.3 (chapters 6 and 8) and A2DP 1.3.2 (chapter 4). DOS64 is the source: as the initiator it
 * discovers the sink's stream end points, asks their capabilities, configures the first audio sink taking SBC at
 * 48 kHz with avdtp_sbc_choose()'s choice, opens it and starts and suspends it as the mixer plays and stops; as the
 * acceptor it answers what the sink asks of DOS64's one stream end point, an SBC source, so that a sink that sets the
 * stream up itself, as headphones that call their source do, is taken too. One command of DOS64's is outstanding at a
 * time, given A2DP_TIMEOUT_MS before it is aborted. The caller sends what a2dp_ops.send gives on the signalling
 * channel, opens and closes the media channel as the events say, and hands over each packet received.
 */

#ifndef DOS64_DRIVERS_AUDIO_BTAUDIO_A2DP_H
#define DOS64_DRIVERS_AUDIO_BTAUDIO_A2DP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "avdtp.h"
#include "sbc.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define A2DP_LOCAL_SEID 1      ///< DOS64's one stream end point.
#define A2DP_TIMEOUT_MS 4000   ///< A command's answer waited for (AVDTP's TGAVDP100 is up to 3 s).
#define A2DP_RATE       48000  ///< The rate DOS64 sends, which A2DP makes every sink take (4.3.2.1).

    /** Where the stream is. */
    typedef enum
    {
        A2DP_IDLE,          ///< Nothing configured.
        A2DP_DISCOVERING,   ///< Discover sent.
        A2DP_CAPABILITIES,  ///< Get (All) Capabilities sent, one stream end point after the other.
        A2DP_CONFIGURING,   ///< Set Configuration sent.
        A2DP_CONFIGURED,    ///< Configured, not open: the sink configured it and will open it.
        A2DP_OPENING,       ///< Open sent.
        A2DP_MEDIA,         ///< Open accepted: the media channel is being opened.
        A2DP_OPEN,          ///< Open, the media channel too, not streaming.
        A2DP_STARTING,      ///< Start sent.
        A2DP_STREAMING,     ///< Media packets go.
        A2DP_SUSPENDING,    ///< Suspend sent.
        A2DP_CLOSING,       ///< Close sent.
        A2DP_ABORTING,      ///< Abort sent, after a command that had no answer.
        A2DP_FAILED,        ///< Setting it up failed: no sink to take SBC, a refusal, or no answer.
    } a2dp_state;

    /// What a2dp_ops.event tells.
#define A2DP_EVENT_OPEN_MEDIA 1  ///< Open the media channel, to AVDTP's PSM, now: DOS64 opened the stream.
#define A2DP_EVENT_READY      2  ///< Open and the media channel too: the stream may start.
#define A2DP_EVENT_STREAMING  3  ///< Started: send media packets.
#define A2DP_EVENT_SUSPENDED  4  ///< Suspended, by DOS64 or the sink: stop sending.
#define A2DP_EVENT_CLOSED     5  ///< Closed or aborted, by DOS64 or the sink: close the media channel.
#define A2DP_EVENT_FAILED     6  ///< Setting up failed; a2dp_stream.error tells AVDTP's error code, 0 for none.

    typedef struct
    {
        /** Sends one packet on the signalling channel. */
        void (*send)(void *context, const uint8_t *packet, size_t length);
        /** Tells an A2DP_EVENT_*. */
        void (*event)(void *context, int event);
    } a2dp_ops;

    typedef struct
    {
        a2dp_state      state;
        const a2dp_ops *ops;
        void           *context;
        uint16_t        avdtp_version;  ///< The sink's, from SDP: 1.3 has Get All Capabilities.
        size_t          mtu;            ///< The signalling channel's, outgoing.
        avdtp_assembler in;

        // DOS64's command waiting for its answer.
        bool     pending;
        uint8_t  pending_signal, pending_label;
        uint8_t  label;  ///< The next command's.
        uint64_t deadline;

        // What the driver wants: the stream set up, streaming.
        bool setup, streaming, close;

        // Discovery.
        avdtp_sep seps[AVDTP_SEPS_MAX];
        unsigned  sep_count, sep_next;
        bool      all_capabilities;  ///< Get All Capabilities is asked, until refused.

        // The stream.
        uint8_t    remote_seid;
        uint8_t    element[4];  ///< SBC's information element configured.
        sbc_config config;
        bool       delay_reporting;
        uint16_t   delay;  ///< The sink's delay, in tenths of milliseconds, when it reported one.
        bool       media;  ///< The media channel is open.
        uint8_t    error;  ///< AVDTP's error code of the last refusal.
    } a2dp_stream;

    /** Starts a stream, idle, with the sink's AVDTP version from its SDP record (0 when unknown). */
    void a2dp_init(a2dp_stream *s, const a2dp_ops *ops, void *context, uint16_t avdtp_version);

    /** The signalling channel opened, with @p mtu outgoing: what was wanted goes on. */
    void a2dp_opened(a2dp_stream *s, size_t mtu, uint64_t now);

    /** The signalling channel closed: everything is forgotten, the stream idle; no event is told. */
    void a2dp_reset(a2dp_stream *s);

    /** Wants the stream set up and open (or no longer, with @p close, which closes it). */
    void a2dp_want_open(a2dp_stream *s, bool open, uint64_t now);

    /** Wants it streaming, or suspended. Setting it up is wanted too when streaming is. */
    void a2dp_want_streaming(a2dp_stream *s, bool streaming, uint64_t now);

    /** Takes a packet of the signalling channel. */
    void a2dp_receive(a2dp_stream *s, const uint8_t *packet, size_t length, uint64_t now);

    /** The media channel opened, or closed. */
    void a2dp_media(a2dp_stream *s, bool open, uint64_t now);

    /** Gives up on a command whose answer did not come in time. */
    void a2dp_tick(a2dp_stream *s, uint64_t now);

    /** The SBC capabilities DOS64's stream end point offers a sink that asks: 48 kHz, every mode, bitpools 2 to 53. */
    extern const uint8_t a2dp_source_sbc[4];

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_AUDIO_BTAUDIO_A2DP_H