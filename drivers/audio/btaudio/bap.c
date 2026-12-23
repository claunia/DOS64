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
 * @file bap.c
 * @brief BTAUDIO.SYS's LE Audio client (D386): BAP's unicast client over GATT, with PACS, ASCS, VCS and CSIS.
 */

#include "bap.h"

#include <string.h>

#define BAP_JOB_READ 1
#define BAP_JOB_CCC  2

/// What a job's value is.
#define WHAT_SINK_PAC         1
#define WHAT_SOURCE_PAC       2
#define WHAT_SINK_LOCATIONS   3
#define WHAT_SOURCE_LOCATIONS 4
#define WHAT_AVAILABLE        5
#define WHAT_SUPPORTED        6
#define WHAT_ASE              7
#define WHAT_VOLUME           8
#define WHAT_SIZE             9
#define WHAT_RANK             10
#define WHAT_REQUIRED         0x80  ///< A job whose failure fails the set-up.

/// Discovery's steps.
enum
{
    STEP_SERVICES = 1,
    STEP_PACS,
    STEP_ASCS,
    STEP_VCS,
    STEP_CSIS,
    STEP_PACS_DESCRIPTORS,
    STEP_ASCS_DESCRIPTORS,
    STEP_VCS_DESCRIPTORS,
    STEP_JOBS,
    STEP_DONE,
};

/// LC3's Codec_ID: coding format 06h, no company or vendor codec.
static const uint8_t lc3_codec_id[5] = {0x06, 0, 0, 0, 0};

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t le24(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16; }

static uint32_t le32(const uint8_t *p) { return le24(p) | (uint32_t)p[3] << 24; }

static uint8_t *put16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    return p + 2;
}

static uint8_t *put24(uint8_t *p, uint32_t v)
{
    p[2] = (uint8_t)(v >> 16);
    return put16(p, v) + 1;
}

static void fail(bap *b, uint8_t error)
{
    if(b->failed) return;

    b->failed = true;
    b->error  = error;
    b->callback(b->context, b, BAP_EVENT_FAILED);
}

// ----- The LC3 codec's records

uint8_t bap_rate_code(uint32_t rate)
{
    switch(rate)
    {
        case 8000:
            return 0x01;
        case 16000:
            return 0x03;
        case 24000:
            return 0x05;
        case 32000:
            return 0x06;
        case 48000:
            return 0x08;
        default:
            return 0;
    }
}

size_t bap_lc3_config(uint8_t *out, uint32_t rate, uint32_t duration, uint32_t allocation, uint16_t octets)
{
    uint8_t *p = out;

    *p++ = 2;
    *p++ = 0x01;  // Sampling_Frequency.
    *p++ = bap_rate_code(rate);
    *p++ = 2;
    *p++ = 0x02;  // Frame_Duration: 0 for 7.5 ms, 1 for 10 ms.
    *p++ = duration == 7500 ? 0 : 1;

    // Audio_Channel_Allocation, left out for mono.
    if(allocation)
    {
        *p++ = 5;
        *p++ = 0x03;
        p    = put16(put16(p, allocation), allocation >> 16);
    }

    *p++ = 3;
    *p++ = 0x04;  // Octets_Per_Codec_Frame.
    p    = put16(p, octets);
    *p++ = 2;
    *p++ = 0x05;  // Codec_Frame_Blocks_Per_SDU.
    *p++ = 1;
    return (size_t)(p - out);
}

bool bap_parse_pac(const uint8_t *value, size_t length, bap_caps *caps)
{
    if(length < 1) return false;

    size_t at = 1;

    for(unsigned r = 0; r < value[0]; r++)
    {
        if(at + 6 > length) return false;

        const uint8_t *codec = value + at;
        size_t         cl    = value[at + 5];

        at += 6;

        if(at + cl + 1 > length) return false;

        bool lc3 = !memcmp(codec, lc3_codec_id, 5);

        // The capabilities' LTVs: of the first LC3 record, the others' added to them.
        for(size_t i = 0; lc3 && i < cl;)
        {
            const uint8_t *ltv = value + at + i;
            size_t         n   = ltv[0];

            if(!n || i + 1 + n > cl) return false;

            if(!caps->present)
            {
                caps->counts = 1;
                caps->frames = 1;
            }

            switch(ltv[1])
            {
                case 0x01:
                    if(n >= 3) caps->rates |= le16(ltv + 2);
                    break;
                case 0x02:
                    if(n >= 2) caps->durations |= ltv[2] & 0x03;
                    break;
                case 0x03:
                    if(n >= 2) caps->counts |= ltv[2];
                    break;
                case 0x04:
                    if(n >= 5)
                    {
                        uint16_t lo = le16(ltv + 2), hi = le16(ltv + 4);

                        if(!caps->octets_max || lo < caps->octets_min) caps->octets_min = lo;
                        if(hi > caps->octets_max) caps->octets_max = hi;
                    }
                    break;
                case 0x05:
                    if(n >= 2 && ltv[2] > caps->frames) caps->frames = ltv[2];
                    break;
                default:
                    break;
            }

            caps->present = true;
            i += 1 + n;
        }

        if(lc3 && !cl && !caps->present)
        {
            caps->present = true;
            caps->counts  = 1;
            caps->frames  = 1;
        }

        at += cl;

        size_t ml = value[at];

        at += 1 + ml;

        if(at > length) return false;
    }

    return true;
}

static void parse_ase(bap *b, uint16_t handle, const uint8_t *v, size_t n)
{
    bap_ase *a = NULL;

    for(int i = 0; i < b->ase_count && !a; i++)
        if(b->ases[i].handle == handle) a = &b->ases[i];

    if(!a || n < 2) return;

    a->id    = v[0];
    a->state = v[1];

    if(a->state == BAP_ASE_CODEC && n >= 2 + 19)
    {
        const uint8_t *p = v + 2;

        a->framing       = p[0];
        a->phy           = p[1];
        a->rtn           = p[2];
        a->latency       = le16(p + 3);
        a->delay_min     = le24(p + 5);
        a->delay_max     = le24(p + 8);
        a->preferred_min = le24(p + 11);
        a->preferred_max = le24(p + 14);
    }
}

// ----- The configuration

static uint16_t octets_for(uint32_t rate, uint32_t duration, const bap_caps *caps)
{
    uint32_t octets = rate / 400 * duration / 10000;  // 120 at 48 kHz in 10 ms: 96 kbit/s; 40 at 16 kHz: 32.

    if(rate == 48000 && duration == 7500) octets = 90;

    if(caps->octets_max)
    {
        if(octets > caps->octets_max) octets = caps->octets_max;
        if(octets < caps->octets_min) octets = caps->octets_min;
    }

    return (uint16_t)octets;
}

static uint32_t best_rate(uint16_t rates)
{
    // 48 kHz first; the microphone takes the highest of 48, 32, 24 and 16 kHz.
    static const struct
    {
        uint16_t bit;
        uint32_t rate;
    } order[] = {
        {0x80, 48000},
        {0x20, 32000},
        {0x10, 24000},
        {0x04, 16000},
    };

    for(unsigned i = 0; i < sizeof(order) / sizeof(order[0]); i++)
        if(rates & order[i].bit) return order[i].rate;

    return 0;
}

static uint32_t lowest_bit(uint32_t v) { return v & (~v + 1); }

static bool choose(bap *b)
{
    bap_config *c        = &b->config;
    bap_ase    *sinks[2] = {NULL, NULL}, *source = NULL;
    int         sink_count = 0;

    memset(c, 0, sizeof(*c));

    for(int i = 0; i < b->ase_count; i++)
    {
        b->ases[i].used = false;

        if(b->ases[i].sink && sink_count < 2)
            sinks[sink_count++] = &b->ases[i];
        else if(!b->ases[i].sink && !source)
            source = &b->ases[i];
    }

    if(!sink_count || !b->sink.present) return false;

    uint8_t durations = b->sink.durations ? b->sink.durations : 0x02;

    if(source && b->source.present && (b->source.durations ? b->source.durations : 0x02) & durations)
        durations &= b->source.durations ? b->source.durations : 0x02;
    else
        source = NULL;

    c->duration = durations & 0x02 ? 10000 : 7500;
    c->rate     = best_rate(b->sink.rates);

    if(!c->rate) return false;

    c->octets = octets_for(c->rate, c->duration, &b->sink);

    uint32_t locations = b->sink_location_bits;
    bool     both      = (locations & BAP_LOCATION_FRONT_LEFT) && (locations & BAP_LOCATION_FRONT_RIGHT);

    if(sink_count >= 2 && both)
    {
        // An ASE a channel, each on its own CIS, as earbuds or headphones of two ASEs take them.
        sinks[0]->allocation = BAP_LOCATION_FRONT_LEFT;
        sinks[1]->allocation = BAP_LOCATION_FRONT_RIGHT;
        sinks[0]->cis        = 0;
        sinks[1]->cis        = 1;
        sinks[0]->channels = sinks[1]->channels = 1;
        sinks[0]->used = sinks[1]->used = true;
        c->sink_ases                    = 2;
        c->channels                     = 2;
        c->cises                        = 2;
        c->sdu[0] = c->sdu[1] = c->octets;
    }
    else if(both && (b->sink.counts & 0x02) && b->sink.frames >= 2)
    {
        // One ASE of both channels: each SDU has the left channel's frame, then the right's.
        sinks[0]->allocation = BAP_LOCATION_FRONT_LEFT | BAP_LOCATION_FRONT_RIGHT;
        sinks[0]->cis        = 0;
        sinks[0]->channels   = 2;
        sinks[0]->used       = true;
        c->sink_ases         = 1;
        c->channels          = 2;
        c->cises             = 1;
        c->sdu[0]            = (uint16_t)(2 * c->octets);
    }
    else
    {
        sinks[0]->allocation = lowest_bit(locations);
        sinks[0]->cis        = 0;
        sinks[0]->channels   = 1;
        sinks[0]->used       = true;
        c->sink_ases         = 1;
        c->channels          = 1;
        c->cises             = 1;
        c->sdu[0]            = c->octets;
    }

    if(source && (c->source_rate = best_rate(b->source.rates)))
    {
        source->allocation = lowest_bit(b->source_location_bits);
        source->cis        = 0;
        source->channels   = 1;
        source->used       = true;
        c->source_octets   = octets_for(c->source_rate, c->duration, &b->source);
        c->source_sdu      = c->source_octets;
    }

    return true;
}

void bap_cig(const bap *b, bap_cig_params *out)
{
    memset(out, 0, sizeof(*out));
    out->interval = b->config.duration;
    out->phy      = 2;
    out->count    = b->config.cises;
    out->sdu[0]   = b->config.sdu[0];
    out->sdu[1]   = b->config.sdu[1];

    bool sink_seen = false, source_seen = false;

    for(int i = 0; i < b->ase_count; i++)
    {
        const bap_ase *a = &b->ases[i];

        if(!a->used) continue;

        if(a->framing) out->framing = 1;
        if(!(a->phy & 0x02)) out->phy = 1;

        uint16_t latency = a->latency ? a->latency : 20;

        if(a->sink)
        {
            out->rtn     = sink_seen && out->rtn > a->rtn ? out->rtn : a->rtn;
            out->latency = sink_seen && out->latency < latency ? out->latency : latency;
            sink_seen    = true;
        }
        else
        {
            out->source_rtn         = a->rtn;
            out->source_latency     = latency;
            out->source_sdu[a->cis] = b->config.source_sdu;
            source_seen             = true;
        }
    }

    if(!source_seen) out->source_latency = out->latency;

    // Max_Transport_Latency's range, 5 to 4000 ms.
    if(out->latency < 5) out->latency = 5;
    if(out->source_latency < 5) out->source_latency = 5;
}

static uint32_t presentation_delay(const bap_ase *a)
{
    uint32_t lo = a->preferred_min ? a->preferred_min : a->delay_min;
    uint32_t hi = a->preferred_max ? a->preferred_max : a->delay_max;
    uint32_t pd = 40000;

    if(hi && pd > hi) pd = hi;
    if(pd < lo) pd = lo;

    return pd;
}

// ----- ASE Control Point operations

static bool in(const bap_ase *a, unsigned states) { return states & (1u << a->state); }

#define S(x) (1u << (x))

/** Writes an operation on the used ASEs (of @p sink and/or source) in @p states: its length, 0 when none is. */
static size_t operation(bap *b, uint8_t op, unsigned states, bool sinks, bool sources, uint8_t *out)
{
    uint8_t  value[ATT_VALUE_MAX];
    uint8_t *p = value + 2;
    unsigned n = 0;

    bap_cig_params cig;

    bap_cig(b, &cig);

    for(int i = 0; i < b->ase_count; i++)
    {
        bap_ase *a = &b->ases[i];

        if(!a->used || !in(a, states) || (a->sink ? !sinks : !sources)) continue;

        *p++ = a->id;

        switch(op)
        {
            case BAP_OP_CONFIG_CODEC:
            {
                uint32_t rate   = a->sink ? b->config.rate : b->config.source_rate;
                uint16_t octets = a->sink ? b->config.octets : b->config.source_octets;

                *p++ = 0x02;  // Target latency: balanced.
                *p++ = 0x02;  // Target PHY: 2M.
                memcpy(p, lc3_codec_id, 5);
                p += 5;

                size_t len = bap_lc3_config(p + 1, rate, b->config.duration, a->allocation, octets);

                *p = (uint8_t)len;
                p += 1 + len;
                break;
            }
            case BAP_OP_CONFIG_QOS:
                *p++ = b->cig_id;
                *p++ = a->cis;
                p    = put24(p, b->config.duration);
                *p++ = cig.framing;
                *p++ = cig.phy;
                p    = put16(p, a->sink ? b->config.sdu[a->cis] : b->config.source_sdu);
                *p++ = a->sink ? cig.rtn : cig.source_rtn;
                p    = put16(p, a->sink ? cig.latency : cig.source_latency);
                p    = put24(p, presentation_delay(a));
                break;
            case BAP_OP_ENABLE:
            {
                uint16_t available = a->sink ? b->available_sink : b->available_source;
                uint16_t first     = a->sink ? BAP_CONTEXT_MEDIA : BAP_CONTEXT_CONVERSATION;
                uint16_t second    = a->sink ? BAP_CONTEXT_CONVERSATION : BAP_CONTEXT_MEDIA;
                uint16_t context   = available & first ? first : available & second ? second : BAP_CONTEXT_UNSPECIFIED;

                *p++ = 4;  // Metadata: Streaming_Audio_Contexts.
                *p++ = 3;
                *p++ = 0x02;
                p    = put16(p, context);
                break;
            }
            default:
                break;
        }

        n++;
    }

    if(!n) return 0;

    value[0] = op;
    value[1] = (uint8_t)n;

    // Each ASE named waits for its notification.
    for(int i = 0; i < b->ase_count; i++)
    {
        bap_ase *a = &b->ases[i];

        if(a->used && in(a, states) && (a->sink ? sinks : sources)) a->waiting = true;
    }

    b->waiting_op = op;
    return gatt_write(&b->gatt, b->control, value, (size_t)(p - value), out);
}

static bool all(const bap *b, unsigned states, bool sinks, bool sources)
{
    bool any = false;

    for(int i = 0; i < b->ase_count; i++)
    {
        const bap_ase *a = &b->ases[i];

        if(!a->used || (a->sink ? !sinks : !sources)) continue;

        if(!in(a, states)) return false;

        any = true;
    }

    return any;
}

static bool some(const bap *b, unsigned states, bool sinks, bool sources)
{
    for(int i = 0; i < b->ase_count; i++)
    {
        const bap_ase *a = &b->ases[i];

        if(a->used && (a->sink ? sinks : sources) && in(a, states)) return true;
    }

    return false;
}

static bool notified_all(const bap *b)
{
    for(int i = 0; i < b->ase_count; i++)
        if(b->ases[i].waiting) return false;

    return true;
}

static size_t stream_step(bap *b, uint8_t *out)
{
    size_t n;

    if(b->release)
    {
        if((n = operation(b, BAP_OP_DISABLE, S(BAP_ASE_ENABLING) | S(BAP_ASE_STREAMING), true, true, out))) return n;
        if((n = operation(b, BAP_OP_RECEIVER_STOP, S(BAP_ASE_DISABLING), false, true, out))) return n;
        if((n = operation(b, BAP_OP_RELEASE, S(BAP_ASE_CODEC) | S(BAP_ASE_QOS), true, true, out))) return n;

        if(!b->released_told && all(b, S(BAP_ASE_IDLE) | S(BAP_ASE_CODEC), true, true))
        {
            b->released_told = true;
            b->release       = false;
            b->cig_ready = b->cig_asked = b->cis_ready = b->cis_asked = false;
            b->callback(b->context, b, BAP_EVENT_RELEASED);
        }

        return 0;
    }

    if(b->want)
    {
        b->stopped_told = false;

        if(!b->cig_ready)
        {
            // Configured for a CIG gone: configured again, back in the Codec Configured state.
            if((n = operation(b, BAP_OP_CONFIG_CODEC, S(BAP_ASE_IDLE) | S(BAP_ASE_QOS), true, true, out))) return n;

            if(all(b, S(BAP_ASE_CODEC), true, true) && !b->cig_asked)
            {
                b->cig_asked = true;
                b->callback(b->context, b, BAP_EVENT_CIG);
            }

            return 0;
        }

        if((n = operation(b, BAP_OP_CONFIG_CODEC, S(BAP_ASE_IDLE), true, true, out))) return n;
        if((n = operation(b, BAP_OP_CONFIG_QOS, S(BAP_ASE_CODEC), true, true, out))) return n;
        if((n = operation(b, BAP_OP_ENABLE, S(BAP_ASE_QOS), true, true, out))) return n;

        if(!all(b, S(BAP_ASE_ENABLING) | S(BAP_ASE_STREAMING), true, true)) return 0;

        if(!b->cis_ready)
        {
            if(!b->cis_asked)
            {
                b->cis_asked = true;
                b->callback(b->context, b, BAP_EVENT_CIS);
            }

            return 0;
        }

        // DOS64 receives a source ASE's audio: it says when it is ready to.
        if((n = operation(b, BAP_OP_RECEIVER_START, S(BAP_ASE_ENABLING), false, true, out))) return n;

        if(all(b, S(BAP_ASE_STREAMING), true, true) && !b->streaming_told)
        {
            b->streaming_told = true;
            b->callback(b->context, b, BAP_EVENT_STREAMING);
        }

        return 0;
    }

    if((n = operation(b, BAP_OP_DISABLE, S(BAP_ASE_ENABLING) | S(BAP_ASE_STREAMING), true, true, out))) return n;
    if((n = operation(b, BAP_OP_RECEIVER_STOP, S(BAP_ASE_DISABLING), false, true, out))) return n;

    if(!b->stopped_told && !some(b, S(BAP_ASE_ENABLING) | S(BAP_ASE_STREAMING) | S(BAP_ASE_DISABLING), true, true))
    {
        b->stopped_told   = true;
        b->streaming_told = false;
        b->cis_asked      = false;
        b->callback(b->context, b, BAP_EVENT_STOPPED);
    }

    return 0;
}

// ----- Discovery

static void add_job(bap *b, uint8_t kind, uint8_t what, uint16_t handle)
{
    if(!handle || b->job_count >= BAP_JOBS) return;

    b->jobs[b->job_count++] = (bap_job){kind, what, handle};
}

static void remember(bap *b, uint16_t value_handle)
{
    if(b->value_count < 31) b->value_handles[b->value_count++] = value_handle;
}

/** The characteristic whose value a descriptor at @p handle follows: the closest value handle before it. */
static uint16_t owner_of(const bap *b, uint16_t handle)
{
    uint16_t best = 0;

    for(int i = 0; i < b->value_count; i++)
        if(b->value_handles[i] < handle && b->value_handles[i] > best) best = b->value_handles[i];

    return best;
}

static void characteristic(bap *b, const gatt_event *e)
{
    uint16_t uuid, v = e->value_handle;

    if(!att_uuid_short(&e->uuid, &uuid)) return;

    remember(b, v);

    switch(uuid)
    {
        case BAP_UUID_SINK_PAC:
            if(!b->sink_pac[0])
                b->sink_pac[0] = v;
            else if(!b->sink_pac[1])
                b->sink_pac[1] = v;
            break;
        case BAP_UUID_SOURCE_PAC:
            if(!b->source_pac[0])
                b->source_pac[0] = v;
            else if(!b->source_pac[1])
                b->source_pac[1] = v;
            break;
        case BAP_UUID_SINK_LOCATIONS:
            b->sink_locations = v;
            break;
        case BAP_UUID_SOURCE_LOCATIONS:
            b->source_locations = v;
            break;
        case BAP_UUID_AVAILABLE:
            b->available = v;
            break;
        case BAP_UUID_SUPPORTED:
            b->supported = v;
            break;
        case BAP_UUID_ASE_CONTROL:
            b->control = v;
            break;
        case BAP_UUID_VOLUME_STATE:
            b->volume_state = v;
            break;
        case BAP_UUID_VOLUME_CONTROL:
            b->volume_control = v;
            break;
        case BAP_UUID_CSIS_SIZE:
            b->set_size = v;
            break;
        case BAP_UUID_CSIS_RANK:
            b->set_rank = v;
            break;
        case BAP_UUID_SINK_ASE:
        case BAP_UUID_SOURCE_ASE:
            if(b->ase_count < BAP_ASES)
                b->ases[b->ase_count++] = (bap_ase){.handle = v, .sink = uuid == BAP_UUID_SINK_ASE};
            break;
        default:
            break;
    }
}

static void descriptor(bap *b, const gatt_event *e)
{
    if(!att_uuid_is(&e->uuid, GATT_UUID_CCC)) return;

    uint16_t owner = owner_of(b, e->handle);

    if(!owner) return;

    if(owner == b->control)
        b->control_ccc = e->handle;
    else if(owner == b->volume_state)
        b->volume_ccc = e->handle;
    else if(owner == b->available)
        b->available_ccc = e->handle;
    else
        for(int i = 0; i < b->ase_count; i++)
            if(b->ases[i].handle == owner && !b->ases[i].ccc) b->ases[i].ccc = e->handle;
}

static void value(bap *b, uint8_t what, uint16_t handle, const uint8_t *v, size_t n)
{
    switch(what & ~WHAT_REQUIRED)
    {
        case WHAT_SINK_PAC:
            if(!bap_parse_pac(v, n, &b->sink)) b->sink.present = false;
            break;
        case WHAT_SOURCE_PAC:
            if(!bap_parse_pac(v, n, &b->source)) b->source.present = false;
            break;
        case WHAT_SINK_LOCATIONS:
            if(n >= 4) b->sink_location_bits = le32(v);
            break;
        case WHAT_SOURCE_LOCATIONS:
            if(n >= 4) b->source_location_bits = le32(v);
            break;
        case WHAT_AVAILABLE:
            if(n >= 4)
            {
                b->available_sink   = le16(v);
                b->available_source = le16(v + 2);
            }
            break;
        case WHAT_SUPPORTED:
            if(n >= 4)
            {
                b->supported_sink   = le16(v);
                b->supported_source = le16(v + 2);
            }
            break;
        case WHAT_ASE:
            parse_ase(b, handle, v, n);
            break;
        case WHAT_VOLUME:
            if(n >= 3)
            {
                b->volume       = v[0];
                b->mute         = v[1];
                b->counter      = v[2];
                b->volume_known = true;
            }
            break;
        case WHAT_SIZE:
            if(n >= 1) b->size = v[0];
            break;
        case WHAT_RANK:
            if(n >= 1) b->rank = v[0];
            break;
        default:
            break;
    }
}

static void plan_jobs(bap *b)
{
    b->job_count = b->job_next = 0;
    add_job(b, BAP_JOB_READ, WHAT_SINK_PAC, b->sink_pac[0]);
    add_job(b, BAP_JOB_READ, WHAT_SINK_PAC, b->sink_pac[1]);
    add_job(b, BAP_JOB_READ, WHAT_SOURCE_PAC, b->source_pac[0]);
    add_job(b, BAP_JOB_READ, WHAT_SOURCE_PAC, b->source_pac[1]);
    add_job(b, BAP_JOB_READ, WHAT_SINK_LOCATIONS, b->sink_locations);
    add_job(b, BAP_JOB_READ, WHAT_SOURCE_LOCATIONS, b->source_locations);
    add_job(b, BAP_JOB_READ, WHAT_AVAILABLE, b->available);
    add_job(b, BAP_JOB_READ, WHAT_SUPPORTED, b->supported);
    add_job(b, BAP_JOB_READ, WHAT_VOLUME, b->volume_state);
    add_job(b, BAP_JOB_READ, WHAT_SIZE, b->set_size);
    add_job(b, BAP_JOB_READ, WHAT_RANK, b->set_rank);

    // The notifications the stream needs: a link not encrypted fails them, as the device wants.
    add_job(b, BAP_JOB_CCC, WHAT_REQUIRED, b->control_ccc);

    for(int i = 0; i < b->ase_count; i++)
    {
        add_job(b, BAP_JOB_READ, WHAT_ASE | WHAT_REQUIRED, b->ases[i].handle);
        add_job(b, BAP_JOB_CCC, WHAT_REQUIRED, b->ases[i].ccc);
    }

    add_job(b, BAP_JOB_CCC, 0, b->volume_ccc);
    add_job(b, BAP_JOB_CCC, 0, b->available_ccc);
}

/** Whether a job is under way, its value and its end to be taken. */
static bool job_running(const bap *b) { return b->step == STEP_JOBS && b->job_next < b->job_count; }

/** Discovery's end: what streams chosen, or the device found to be no LE Audio device DOS64 takes. */
static size_t finish(bap *b, uint8_t *out)
{
    bool has_sink = false;

    b->step = STEP_DONE;

    for(int i = 0; i < b->ase_count; i++) has_sink |= b->ases[i].sink;

    if(!has_sink)
    {
        fail(b, BAP_ERROR_NOT_LE_AUDIO);
        return 0;
    }

    if(!choose(b))
    {
        fail(b, BAP_ERROR_NO_CONFIG);
        return 0;
    }

    b->ready = true;
    b->callback(b->context, b, BAP_EVENT_READY);
    return bap_poll(b, out);
}

/** The next request of discovery, or of the jobs after it: 0 when there is none. */
static size_t next(bap *b, uint8_t *out)
{
    while(!b->failed)
    {
        size_t n = 0;

        // The jobs: one at a time, each ended by its GATT_DONE, which moves job_next on.
        if(b->step == STEP_JOBS)
        {
            if(b->job_next >= b->job_count) return finish(b, out);

            const bap_job *j = &b->jobs[b->job_next];

            n = j->kind == BAP_JOB_READ ? gatt_read(&b->gatt, j->handle, b->read, sizeof(b->read), out)
                                        : gatt_configure(&b->gatt, j->handle, GATT_CCC_NOTIFY, out);

            if(n) return n;

            b->job_next++;
            continue;
        }

        b->step++;

        switch(b->step)
        {
            case STEP_PACS:
                if(!b->pacs || !b->ascs)
                {
                    fail(b, BAP_ERROR_NOT_LE_AUDIO);
                    return 0;
                }

                n = gatt_discover_characteristics(&b->gatt, b->pacs, b->pacs_end, out);
                break;
            case STEP_ASCS:
                n = gatt_discover_characteristics(&b->gatt, b->ascs, b->ascs_end, out);
                break;
            case STEP_VCS:
                if(b->vcs) n = gatt_discover_characteristics(&b->gatt, b->vcs, b->vcs_end, out);
                break;
            case STEP_CSIS:
                if(b->csis) n = gatt_discover_characteristics(&b->gatt, b->csis, b->csis_end, out);
                break;
            case STEP_PACS_DESCRIPTORS:
                if(!b->control || !b->sink_pac[0])
                {
                    fail(b, BAP_ERROR_NOT_LE_AUDIO);
                    return 0;
                }

                if(b->available) n = gatt_discover_descriptors(&b->gatt, b->available + 1, b->pacs_end, out);
                break;
            case STEP_ASCS_DESCRIPTORS:
                n = gatt_discover_descriptors(&b->gatt, b->ascs + 1, b->ascs_end, out);
                break;
            case STEP_VCS_DESCRIPTORS:
                if(b->vcs) n = gatt_discover_descriptors(&b->gatt, b->vcs + 1, b->vcs_end, out);
                break;
            case STEP_JOBS:
                b->has_volume = b->volume_state && b->volume_control;
                plan_jobs(b);
                continue;
            default:
                return 0;
        }

        // A step with nothing to ask (an empty range, a service absent) goes on to the next.
        if(n) return n;
    }

    return 0;
}

static void gatt_event_of(void *context, const gatt_event *e)
{
    bap *b = context;

    switch(e->type)
    {
        case GATT_SERVICE:
        {
            uint16_t uuid;

            if(!att_uuid_short(&e->uuid, &uuid)) break;

            if(uuid == BAP_UUID_PACS && !b->pacs)
            {
                b->pacs     = e->handle;
                b->pacs_end = e->end;
            }
            else if(uuid == BAP_UUID_ASCS && !b->ascs)
            {
                b->ascs     = e->handle;
                b->ascs_end = e->end;
            }
            else if(uuid == BAP_UUID_VCS && !b->vcs)
            {
                b->vcs     = e->handle;
                b->vcs_end = e->end;
            }
            else if(uuid == BAP_UUID_CSIS && !b->csis)
            {
                b->csis     = e->handle;
                b->csis_end = e->end;
            }
            break;
        }
        case GATT_CHARACTERISTIC:
            characteristic(b, e);
            break;
        case GATT_DESCRIPTOR:
            descriptor(b, e);
            break;
        case GATT_VALUE:
            if(job_running(b))
                value(b, b->jobs[b->job_next].what, e->handle ? e->handle : b->jobs[b->job_next].handle, e->value,
                      e->length);
            else if(e->handle == b->volume_state || b->volume_writing)
                value(b, WHAT_VOLUME, e->handle, e->value, e->length);
            break;
        case GATT_NOTIFICATION:
        case GATT_INDICATION:
            if(e->handle == b->control && e->length >= 2)
            {
                // The operation's response: an ASE refusing it ends the waiting, and the stream.
                unsigned count = e->value[1];

                for(unsigned i = 0; i < count && 2 + 3 * i + 2 < e->length; i++)
                    if(e->value[2 + 3 * i + 1])
                    {
                        b->error = e->value[2 + 3 * i + 1];
                        b->want  = false;

                        for(int a = 0; a < b->ase_count; a++) b->ases[a].waiting = false;

                        b->callback(b->context, b, BAP_EVENT_REFUSED);
                        break;
                    }

                if(e->value[0] == b->waiting_op) b->waiting_op = 0;
            }
            else if(e->handle == b->volume_state && e->length >= 3)
            {
                bool changed = !b->volume_known || b->volume != e->value[0] || b->mute != e->value[1];

                value(b, WHAT_VOLUME, e->handle, e->value, e->length);

                if(changed) b->callback(b->context, b, BAP_EVENT_VOLUME);
            }
            else if(e->handle == b->available && e->length >= 4)
                value(b, WHAT_AVAILABLE, e->handle, e->value, e->length);
            else
                for(int i = 0; i < b->ase_count; i++)
                    if(b->ases[i].handle == e->handle)
                    {
                        parse_ase(b, e->handle, e->value, e->length);
                        b->ases[i].waiting = false;
                    }
            break;
        case GATT_DONE:
            if(b->step < STEP_DONE)
            {
                if(job_running(b))
                {
                    const bap_job *j = &b->jobs[b->job_next];

                    if(e->error && (j->what & WHAT_REQUIRED)) fail(b, e->error);

                    b->job_next++;
                }
                else if(e->error && e->error != ATT_ERROR_ATTRIBUTE_NOT_FOUND)
                    fail(b, e->error);
            }
            else if(e->procedure == GATT_WRITE && e->error)
            {
                if(b->volume_writing)
                {
                    // A change counter out of date: the volume is read again, and set again.
                    b->volume_pending = true;
                    b->volume_known   = false;
                }
                else
                {
                    b->waiting_op = 0;

                    for(int a = 0; a < b->ase_count; a++) b->ases[a].waiting = false;

                    b->error = e->error;
                    b->want  = false;
                    b->callback(b->context, b, BAP_EVENT_REFUSED);
                }
            }

            b->volume_writing = false;
            break;
        default:
            break;
    }
}

// ----- The interface

void bap_init(bap *b, uint16_t mtu, bap_callback callback, void *context)
{
    memset(b, 0, sizeof(*b));
    gatt_init(&b->gatt, mtu < ATT_MTU_DEFAULT ? ATT_MTU_DEFAULT : mtu, gatt_event_of, b);
    b->gatt.mtu = mtu < ATT_MTU_DEFAULT ? ATT_MTU_DEFAULT : mtu;
    b->callback = callback;
    b->context  = context;
}

size_t bap_start(bap *b, uint8_t *out)
{
    b->step = STEP_SERVICES;
    return gatt_discover_services(&b->gatt, out);
}

size_t bap_receive(bap *b, const uint8_t *pdu, size_t length, uint8_t *out)
{
    bool   was_busy = gatt_busy(&b->gatt);
    size_t n        = gatt_receive(&b->gatt, pdu, length, out);

    // The kernel confirms indications, and answers the device's requests.
    if(n && out[0] == ATT_HANDLE_VALUE_CFM) n = 0;

    if(n || b->failed) return b->failed ? 0 : n;

    if(was_busy && !gatt_busy(&b->gatt) && b->step < STEP_DONE) return next(b, out);

    return bap_poll(b, out);
}

size_t bap_poll(bap *b, uint8_t *out)
{
    if(!b->ready || b->failed || gatt_busy(&b->gatt) || b->waiting_op || !notified_all(b)) return 0;

    size_t n = stream_step(b, out);

    if(n || gatt_busy(&b->gatt) || b->waiting_op) return n;

    if(b->has_volume && b->volume_pending)
    {
        if(!b->volume_known)
        {
            b->volume_writing = true;
            return gatt_read(&b->gatt, b->volume_state, b->read, sizeof(b->read), out);
        }

        uint8_t op[3] = {0x04, b->counter, b->volume_wanted};  // Set Absolute Volume.

        b->volume_pending = false;
        b->volume_writing = true;
        return gatt_write(&b->gatt, b->volume_control, op, sizeof(op), out);
    }

    return 0;
}

void bap_want(bap *b, bool streaming) { b->want = streaming; }

void bap_release(bap *b)
{
    b->want          = false;
    b->release       = true;
    b->released_told = false;
}

void bap_cig_set(bap *b, uint8_t cig_id)
{
    b->cig_id    = cig_id;
    b->cig_ready = true;
}

void bap_cis_up(bap *b, bool up)
{
    b->cis_ready = up;

    if(!up)
    {
        b->cis_asked      = false;
        b->streaming_told = false;
    }
}

void bap_set_volume(bap *b, uint8_t volume)
{
    b->volume_wanted  = volume;
    b->volume_pending = true;
}

void bap_timeout(bap *b)
{
    if(gatt_busy(&b->gatt))
    {
        gatt_abort(&b->gatt);
        return;
    }

    // A Control Point operation whose notifications never came: the stream given up.
    if(b->waiting_op || !notified_all(b))
    {
        b->waiting_op = 0;

        for(int a = 0; a < b->ase_count; a++) b->ases[a].waiting = false;

        b->want = false;
        fail(b, GATT_ERROR_TIMEOUT);
    }
}