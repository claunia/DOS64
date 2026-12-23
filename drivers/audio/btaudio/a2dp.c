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
 * @file a2dp.c
 * @brief BTAUDIO.SYS's stream: AVDTP's signalling as A2DP's source runs it (D378).
 *
 * Written from AVDTP 1.3, sections 6.3 to 6.12 (the procedures), 8.6 to 8.19 (the signals) and 9 (the stream end
 * point's states), and A2DP 1.3.2, sections 4.2 and 4.3. What DOS64 asks for is done by drive(), each time no command
 * is outstanding: set up (discover, capabilities, configure, open), start, suspend and close, in that order of need.
 */

#include "a2dp.h"

const uint8_t a2dp_source_sbc[4] = {AVDTP_SBC_48000 | 0x0F, 0xF0 | AVDTP_SBC_SUBBANDS_4 | AVDTP_SBC_SUBBANDS_8 | 0x03,
                                    SBC_BITPOOL_MIN, 53};

static void copy(uint8_t *to, const uint8_t *from, size_t length)
{
    for(size_t i = 0; i < length; i++) to[i] = from[i];
}

static void event(a2dp_stream *s, int what)
{
    if(s->ops->event) s->ops->event(s->context, what);
}

static void send(a2dp_stream *s, const uint8_t *packet, size_t length)
{
    if(length && (!s->mtu || length <= s->mtu)) s->ops->send(s->context, packet, length);
}

/** Sends a command of DOS64's, which then waits for its answer. */
static void command(a2dp_stream *s, const uint8_t *packet, size_t length, uint8_t signal, uint64_t now)
{
    s->pending        = true;
    s->pending_signal = signal;
    s->pending_label  = s->label;
    s->deadline       = now + A2DP_TIMEOUT_MS;
    s->label          = (uint8_t)((s->label + 1) & 0x0F);
    send(s, packet, length);
}

static void seid_command(a2dp_stream *s, uint8_t signal, uint8_t seid, uint64_t now)
{
    uint8_t packet[4];

    command(s, packet, avdtp_seid_command(packet, sizeof(packet), s->label, signal, seid), signal, now);
}

/** Forgets the stream: idle, nothing configured. */
static void forget(a2dp_stream *s)
{
    s->state       = A2DP_IDLE;
    s->remote_seid = 0;
    s->delay       = 0;
    s->pending     = false;
}

static void failed(a2dp_stream *s, uint8_t error)
{
    s->state   = A2DP_FAILED;
    s->error   = error;
    s->pending = false;
    s->setup = s->streaming = false;
    event(s, A2DP_EVENT_FAILED);
}

/** Asks the next stream end point that may be an SBC sink for its capabilities; fails when none is left. */
static void next_capabilities(a2dp_stream *s, uint64_t now)
{
    while(s->sep_next < s->sep_count)
    {
        const avdtp_sep *sep = &s->seps[s->sep_next];

        if(!sep->in_use && sep->media_type == AVDTP_MEDIA_AUDIO && sep->tsep == AVDTP_TSEP_SINK)
        {
            s->state = A2DP_CAPABILITIES;
            seid_command(s, s->all_capabilities ? AVDTP_GET_ALL_CAPABILITIES : AVDTP_GET_CAPABILITIES, sep->seid, now);
            return;
        }

        s->sep_next++;
    }

    failed(s, s->error);
}

/** What is wanted, done one command at a time. */
static void drive(a2dp_stream *s, uint64_t now)
{
    if(s->pending || !s->ops) return;

    switch(s->state)
    {
        case A2DP_IDLE:
            if(s->setup && !s->close && s->mtu)
            {
                uint8_t packet[2];

                s->state            = A2DP_DISCOVERING;
                s->sep_count        = 0;
                s->sep_next         = 0;
                s->error            = 0;
                s->all_capabilities = s->avdtp_version >= 0x0103;
                command(s, packet, avdtp_discover(packet, sizeof(packet), s->label), AVDTP_DISCOVER, now);
            }

            break;
        case A2DP_CONFIGURED:
            // The sink configured the stream; it opens it, unless DOS64 must close it.
            if(s->close)
            {
                s->state = A2DP_CLOSING;
                seid_command(s, AVDTP_CLOSE, s->remote_seid, now);
            }

            break;
        case A2DP_OPEN:
            if(s->close)
            {
                s->state = A2DP_CLOSING;
                seid_command(s, AVDTP_CLOSE, s->remote_seid, now);
            }
            else if(s->streaming)
            {
                s->state = A2DP_STARTING;
                seid_command(s, AVDTP_START, s->remote_seid, now);
            }

            break;
        case A2DP_STREAMING:
            if(!s->streaming || s->close)
            {
                s->state = A2DP_SUSPENDING;
                seid_command(s, AVDTP_SUSPEND, s->remote_seid, now);
            }

            break;
        default:
            break;
    }
}

// ----- Answers to DOS64's commands

static void configure(a2dp_stream *s, const avdtp_capabilities *caps, uint64_t now)
{
    // 48 kHz, the mixer's device's rate, which every sink takes.
    uint8_t capabilities[4] = {(uint8_t)(caps->sbc[0] & (AVDTP_SBC_48000 | 0x0F)), caps->sbc[1], caps->sbc[2],
                               caps->sbc[3]};
    uint8_t packet[24];

    // Content protection a sink offers (SCMS-T, as most do) is the source's to ask for: DOS64 does not, and the sink
    // plays without it.
    if(!caps->media_transport || !caps->has_sbc || !avdtp_sbc_choose(capabilities, s->element, &s->config))
    {
        s->sep_next++;
        next_capabilities(s, now);
        return;
    }

    s->remote_seid     = s->seps[s->sep_next].seid;
    s->delay_reporting = caps->delay_reporting;
    s->state           = A2DP_CONFIGURING;
    command(s, packet,
            avdtp_set_configuration(packet, sizeof(packet), s->label, s->remote_seid, A2DP_LOCAL_SEID, s->element,
                                    s->delay_reporting),
            AVDTP_SET_CONFIGURATION, now);
}

static void answer(a2dp_stream *s, const avdtp_message *m, uint64_t now)
{
    bool accepted = m->type == AVDTP_ACCEPT;

    if(!s->pending || m->label != s->pending_label || m->signal != s->pending_signal) return;

    s->pending = false;

    if(!accepted) s->error = m->type == AVDTP_REJECT ? avdtp_error_code(m) : AVDTP_NOT_SUPPORTED_COMMAND;

    switch(m->signal)
    {
        case AVDTP_DISCOVER:
            if(s->state != A2DP_DISCOVERING) break;

            if(!accepted)
            {
                failed(s, s->error);
                break;
            }

            s->sep_count = avdtp_parse_discover(m, s->seps, AVDTP_SEPS_MAX);
            next_capabilities(s, now);
            break;
        case AVDTP_GET_CAPABILITIES:
        case AVDTP_GET_ALL_CAPABILITIES:
        {
            avdtp_capabilities caps;

            if(s->state != A2DP_CAPABILITIES) break;

            // A sink that has no Get All Capabilities, though its record says AVDTP 1.3, is asked the old way.
            if(!accepted && m->signal == AVDTP_GET_ALL_CAPABILITIES &&
               (m->type == AVDTP_GENERAL_REJECT || s->error == AVDTP_NOT_SUPPORTED_COMMAND))
            {
                s->all_capabilities = false;
                next_capabilities(s, now);
                break;
            }

            if(!accepted || !avdtp_parse_capabilities(m->params, m->length, &caps))
            {
                s->sep_next++;
                next_capabilities(s, now);
                break;
            }

            configure(s, &caps, now);
            break;
        }
        case AVDTP_SET_CONFIGURATION:
            if(s->state != A2DP_CONFIGURING) break;

            if(!accepted)
            {
                // Another stream end point may take it.
                s->sep_next++;
                next_capabilities(s, now);
                break;
            }

            s->state = A2DP_OPENING;
            seid_command(s, AVDTP_OPEN, s->remote_seid, now);
            break;
        case AVDTP_OPEN:
            if(s->state != A2DP_OPENING) break;

            if(!accepted)
            {
                failed(s, s->error);
                break;
            }

            // The initiator of Open opens the media channel (6.11).
            s->state = A2DP_MEDIA;
            event(s, A2DP_EVENT_OPEN_MEDIA);
            break;
        case AVDTP_START:
            if(s->state != A2DP_STARTING) break;

            if(accepted)
            {
                s->state = A2DP_STREAMING;
                event(s, A2DP_EVENT_STREAMING);
            }
            else
            {
                // Refused: open still, and not wanted again until asked again.
                s->state     = A2DP_OPEN;
                s->streaming = false;
                event(s, A2DP_EVENT_SUSPENDED);
            }

            break;
        case AVDTP_SUSPEND:
            if(s->state != A2DP_SUSPENDING) break;

            // Refused or not, nothing more is sent.
            s->state = accepted ? A2DP_OPEN : A2DP_STREAMING;

            if(!accepted) s->streaming = true;

            event(s, A2DP_EVENT_SUSPENDED);
            break;
        case AVDTP_CLOSE:
        case AVDTP_ABORT:
            if(s->state != A2DP_CLOSING && s->state != A2DP_ABORTING) break;

            forget(s);
            s->close = false;
            s->setup = s->streaming = false;
            event(s, A2DP_EVENT_CLOSED);
            break;
        default:
            break;
    }

    drive(s, now);
}

// ----- The sink's commands

static void respond(a2dp_stream *s, const avdtp_message *m, uint8_t type, const uint8_t *params, size_t length)
{
    uint8_t packet[32];

    send(s, packet, avdtp_build(packet, sizeof(packet), m->label, type, m->signal, params, length));
}

static void accept(a2dp_stream *s, const avdtp_message *m) { respond(s, m, AVDTP_ACCEPT, NULL, 0); }

/** A reject of the signals whose reject is the error code alone. */
static void reject(a2dp_stream *s, const avdtp_message *m, uint8_t error) { respond(s, m, AVDTP_REJECT, &error, 1); }

/** A reject of Start and Suspend, which name the stream end point first (8.13.3, 8.15.3). */
static void reject_seid(a2dp_stream *s, const avdtp_message *m, uint8_t error)
{
    uint8_t params[2] = {(uint8_t)(A2DP_LOCAL_SEID << 2), error};

    respond(s, m, AVDTP_REJECT, params, 2);
}

/** A reject of Set Configuration and Reconfigure, which name the service category first (8.9.3). */
static void reject_category(a2dp_stream *s, const avdtp_message *m, uint8_t category, uint8_t error)
{
    uint8_t params[2] = {category, error};

    respond(s, m, AVDTP_REJECT, params, 2);
}

/** The capabilities of DOS64's stream end point, or the configuration it has. */
static size_t capabilities(const uint8_t sbc[4], uint8_t *out)
{
    out[0] = AVDTP_MEDIA_TRANSPORT;
    out[1] = 0;
    out[2] = AVDTP_MEDIA_CODEC;
    out[3] = 6;
    out[4] = AVDTP_MEDIA_AUDIO << 4;
    out[5] = AVDTP_CODEC_SBC;
    copy(out + 6, sbc, 4);
    return 10;
}

static bool ours(const avdtp_message *m) { return m->length >= 1 && (m->params[0] >> 2) == A2DP_LOCAL_SEID; }

/** Whether a stream is configured, the sink's or DOS64's. */
static bool configured(const a2dp_stream *s) { return s->state >= A2DP_CONFIGURED && s->state <= A2DP_ABORTING; }

/** The sink configures DOS64's stream end point. */
static void set_configuration(a2dp_stream *s, const avdtp_message *m)
{
    avdtp_capabilities caps;
    uint8_t            element[4];
    sbc_config         config;

    if(m->length < 2 || !ours(m))
    {
        reject_category(s, m, 0, m->length < 2 ? AVDTP_BAD_LENGTH : AVDTP_BAD_ACP_SEID);
        return;
    }

    // One stream: taken when DOS64 has none, and is not configuring one itself.
    if(configured(s) || s->state == A2DP_CONFIGURING)
    {
        reject_category(s, m, 0, AVDTP_SEP_IN_USE);
        return;
    }

    if(!avdtp_parse_capabilities(m->params + 2, m->length - 2, &caps))
    {
        reject_category(s, m, 0, AVDTP_BAD_PAYLOAD_FORMAT);
        return;
    }

    copy(element, caps.sbc, 4);

    if(!caps.has_sbc || !(element[0] & AVDTP_SBC_48000) ||
       !avdtp_sbc_config(element, element[3] < 53 ? element[3] : 53, &config) || element[3] < SBC_BITPOOL_MIN)
    {
        reject_category(s, m, AVDTP_MEDIA_CODEC, AVDTP_UNSUPPORTED_CONFIGURATION);
        return;
    }

    // Whatever DOS64 was discovering is given up.
    s->pending         = false;
    s->remote_seid     = m->params[1] >> 2;
    s->delay_reporting = caps.delay_reporting;
    s->config          = config;
    copy(s->element, element, 4);
    s->state = A2DP_CONFIGURED;
    accept(s, m);
}

static void sink_command(a2dp_stream *s, const avdtp_message *m, uint64_t now)
{
    uint8_t params[16];

    switch(m->signal)
    {
        case AVDTP_DISCOVER:
            params[0] = (uint8_t)(A2DP_LOCAL_SEID << 2 | (configured(s) ? 0x02 : 0));
            params[1] = (uint8_t)(AVDTP_MEDIA_AUDIO << 4 | AVDTP_TSEP_SOURCE << 3);
            respond(s, m, AVDTP_ACCEPT, params, 2);
            break;
        case AVDTP_GET_CAPABILITIES:
        case AVDTP_GET_ALL_CAPABILITIES:
            if(!ours(m))
                reject(s, m, m->length < 1 ? AVDTP_BAD_LENGTH : AVDTP_BAD_ACP_SEID);
            else
                respond(s, m, AVDTP_ACCEPT, params, capabilities(a2dp_source_sbc, params));

            break;
        case AVDTP_SET_CONFIGURATION:
            set_configuration(s, m);
            break;
        case AVDTP_GET_CONFIGURATION:
            if(!ours(m))
                reject(s, m, AVDTP_BAD_ACP_SEID);
            else if(!configured(s))
                reject(s, m, AVDTP_BAD_STATE);
            else
                respond(s, m, AVDTP_ACCEPT, params, capabilities(s->element, params));

            break;
        case AVDTP_OPEN:
            if(!ours(m))
                reject(s, m, AVDTP_BAD_ACP_SEID);
            else if(s->state != A2DP_CONFIGURED)
                reject(s, m, AVDTP_BAD_STATE);
            else
            {
                // The sink opens the media channel.
                s->state = A2DP_MEDIA;
                accept(s, m);
            }

            break;
        case AVDTP_START:
            if(!ours(m))
                reject_seid(s, m, AVDTP_BAD_ACP_SEID);
            else if(s->state != A2DP_OPEN && s->state != A2DP_STARTING)
                reject_seid(s, m, AVDTP_BAD_STATE);
            else
            {
                // Started by the sink: streamed, or suspended at once when nothing plays (drive()).
                s->pending = s->state == A2DP_STARTING ? false : s->pending;
                s->state   = A2DP_STREAMING;
                accept(s, m);
                event(s, A2DP_EVENT_STREAMING);
            }

            break;
        case AVDTP_SUSPEND:
            if(!ours(m))
                reject_seid(s, m, AVDTP_BAD_ACP_SEID);
            else if(s->state != A2DP_STREAMING && s->state != A2DP_SUSPENDING)
                reject_seid(s, m, AVDTP_BAD_STATE);
            else
            {
                // Suspended by the sink: DOS64 does not start it again until the mixer stops and plays again.
                s->pending   = s->state == A2DP_SUSPENDING ? false : s->pending;
                s->state     = A2DP_OPEN;
                s->streaming = false;
                accept(s, m);
                event(s, A2DP_EVENT_SUSPENDED);
            }

            break;
        case AVDTP_CLOSE:
            if(!ours(m))
                reject(s, m, AVDTP_BAD_ACP_SEID);
            else if(!configured(s))
                reject(s, m, AVDTP_BAD_STATE);
            else
            {
                accept(s, m);
                forget(s);
                s->setup = s->streaming = s->close = false;
                event(s, A2DP_EVENT_CLOSED);
            }

            break;
        case AVDTP_ABORT:
            // Never rejected, and not answered for another stream end point (8.16).
            if(!ours(m)) break;

            accept(s, m);

            if(s->state != A2DP_IDLE && s->state != A2DP_FAILED)
            {
                forget(s);
                s->setup = s->streaming = s->close = false;
                event(s, A2DP_EVENT_CLOSED);
            }

            break;
        case AVDTP_DELAY_REPORT:
        {
            uint8_t  seid;
            uint16_t delay;

            if(!avdtp_parse_delay_report(m, &seid, &delay) || seid != A2DP_LOCAL_SEID)
                reject(s, m, m->length < 3 ? AVDTP_BAD_LENGTH : AVDTP_BAD_ACP_SEID);
            else if(!configured(s))
                reject(s, m, AVDTP_BAD_STATE);
            else
            {
                s->delay = delay;
                accept(s, m);
            }

            break;
        }
        case AVDTP_RECONFIGURE:
            reject_category(s, m, AVDTP_MEDIA_CODEC, AVDTP_NOT_SUPPORTED_COMMAND);
            break;
        case AVDTP_SECURITY_CONTROL:
            reject(s, m, configured(s) ? AVDTP_NOT_SUPPORTED_COMMAND : AVDTP_BAD_STATE);
            break;
        default:
            // A signal DOS64 does not know (8.18).
            respond(s, m, AVDTP_GENERAL_REJECT, NULL, 0);
            break;
    }

    drive(s, now);
}

// ----- The driver's side

void a2dp_init(a2dp_stream *s, const a2dp_ops *ops, void *context, uint16_t avdtp_version)
{
    uint8_t *p = (uint8_t *)s;

    for(size_t i = 0; i < sizeof(*s); i++) p[i] = 0;

    s->ops           = ops;
    s->context       = context;
    s->avdtp_version = avdtp_version;
    avdtp_assembler_reset(&s->in);
}

void a2dp_opened(a2dp_stream *s, size_t mtu, uint64_t now)
{
    s->mtu = mtu;
    drive(s, now);
}

void a2dp_reset(a2dp_stream *s)
{
    forget(s);
    s->mtu   = 0;
    s->media = false;
    s->close = false;
    avdtp_assembler_reset(&s->in);
}

void a2dp_want_open(a2dp_stream *s, bool open, uint64_t now)
{
    s->setup = open;
    s->close = !open && s->state != A2DP_IDLE && s->state != A2DP_FAILED;

    if(open && s->state == A2DP_FAILED) s->state = A2DP_IDLE;

    if(!open) s->streaming = false;

    drive(s, now);
}

void a2dp_want_streaming(a2dp_stream *s, bool streaming, uint64_t now)
{
    s->streaming = streaming;

    if(streaming)
    {
        s->setup = true;
        s->close = false;

        if(s->state == A2DP_FAILED) s->state = A2DP_IDLE;
    }

    drive(s, now);
}

void a2dp_receive(a2dp_stream *s, const uint8_t *packet, size_t length, uint64_t now)
{
    avdtp_message m;

    if(avdtp_receive(&s->in, packet, length, &m) != 1) return;

    if(m.type == AVDTP_COMMAND)
        sink_command(s, &m, now);
    else
        answer(s, &m, now);
}

void a2dp_media(a2dp_stream *s, bool open, uint64_t now)
{
    s->media = open;

    if(open && s->state == A2DP_MEDIA)
    {
        s->state = A2DP_OPEN;
        event(s, A2DP_EVENT_READY);
    }
    else if(!open && configured(s) && s->state != A2DP_CLOSING && s->state != A2DP_ABORTING)
    {
        // The media channel went with the stream still configured: aborted, as nothing can stream on it.
        s->state   = A2DP_ABORTING;
        s->pending = false;
        seid_command(s, AVDTP_ABORT, s->remote_seid, now);
        return;
    }

    drive(s, now);
}

void a2dp_tick(a2dp_stream *s, uint64_t now)
{
    if(!s->pending || now < s->deadline) return;

    s->pending = false;

    switch(s->state)
    {
        case A2DP_DISCOVERING:
        case A2DP_CAPABILITIES:
            failed(s, 0);
            break;
        case A2DP_ABORTING:
        case A2DP_CLOSING:
            // Nothing more to ask: forgotten.
            forget(s);
            s->setup = s->streaming = s->close = false;
            event(s, A2DP_EVENT_CLOSED);
            break;
        default:
        {
            bool was_configuring = s->state == A2DP_CONFIGURING || s->state == A2DP_OPENING;

            // Aborted (6.13): a stream that does not answer is gone.
            s->state = A2DP_ABORTING;
            seid_command(s, AVDTP_ABORT, s->remote_seid, now);

            if(was_configuring) s->setup = false;

            break;
        }
    }
}