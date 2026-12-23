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
 * @file uac.c
 * @brief USB Audio Class 1 and 2: descriptors, samples and volumes, touching no device (D348).
 *
 * Written from the USB Device Class Definition for Audio Devices, releases 1.0 and 2.0, and for Audio Data Formats.
 */

#include <string.h>

#include "uac.h"

#define DESCRIPTOR_INTERFACE   0x04
#define DESCRIPTOR_ENDPOINT    0x05
#define DESCRIPTOR_ASSOCIATION 0x0B
#define DESCRIPTOR_CS_IF       0x24
#define DESCRIPTOR_CS_EP       0x25

#define CLASS_AUDIO        0x01
#define SUBCLASS_CONTROL   0x01
#define SUBCLASS_STREAMING 0x02

// Audio control interface descriptors' subtypes, the same in both releases up to the feature unit.
#define AC_HEADER          0x01
#define AC_INPUT_TERMINAL  0x02
#define AC_OUTPUT_TERMINAL 0x03
#define AC_MIXER           0x04
#define AC_SELECTOR        0x05
#define AC_FEATURE         0x06
#define AC1_PROCESSING     0x07
#define AC1_EXTENSION      0x08
#define AC2_EFFECT         0x07
#define AC2_PROCESSING     0x08
#define AC2_EXTENSION      0x09
#define AC2_CLOCK_SOURCE   0x0A
#define AC2_CLOCK_SELECTOR 0x0B
#define AC2_CLOCK_MULTIPLY 0x0C
#define AC2_RATE_CONVERTER 0x0D

#define AS_GENERAL     0x01
#define AS_FORMAT_TYPE 0x02

#define TERMINAL_STREAMING 0x0101  ///< USB streaming; 0x01xx are all USB's own.

#define ENTITIES 64
#define SOURCES  8

/** A terminal, unit or clock of the audio control interface. */
typedef struct
{
    uint8_t     id;
    uint8_t     subtype;
    uint16_t    type;  ///< A terminal's.
    uint8_t     clock;
    uint8_t     source_count;
    uint8_t     sources[SOURCES];
    uac_feature feature;
} entity;

typedef struct
{
    uint8_t version;
    entity  entities[ENTITIES];
    int     count;
} topology;

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t le24(const uint8_t *p) { return (uint32_t)(p[0] | p[1] << 8 | p[2] << 16); }

static uint32_t le32(const uint8_t *p) { return le24(p) | (uint32_t)p[3] << 24; }

static const entity *find(const topology *t, uint8_t id, uint8_t subtype)
{
    for(int i = 0; i < t->count; i++)
        if(t->entities[i].id == id && (!subtype || t->entities[i].subtype == subtype)) return &t->entities[i];

    return NULL;
}

/** Adds @p count sources from @p list to @p e. */
static void sources(entity *e, const uint8_t *list, unsigned count)
{
    for(unsigned i = 0; i < count && e->source_count < SOURCES; i++) e->sources[e->source_count++] = list[i];
}

/** A feature unit's controls: @p size bytes for each of @p count channels from @p controls, master first. */
static void features(entity *e, uint8_t version, const uint8_t *controls, unsigned size, unsigned count)
{
    for(unsigned c = 0; c < count && c < UAC_FEATURES; c++)
    {
        uint32_t bits = 0;

        for(unsigned b = 0; b < size && b < 4; b++) bits |= (uint32_t)controls[c * size + b] << (8 * b);

        // UAC 1: a bit each, mute, volume, and automatic gain the seventh. UAC 2: two bits each, 11b when the host
        // may set it, automatic gain the seventh pair.
        e->feature.mute[c]   = version == 1 ? bits & 1 : (bits & 3) == 3;
        e->feature.volume[c] = version == 1 ? bits >> 1 & 1 : (bits >> 2 & 3) == 3;
        e->feature.agc[c]    = version == 1 ? bits >> 6 & 1 : (bits >> 12 & 3) == 3;
    }

    e->feature.unit = e->id;
}

/** Reads a descriptor of the audio control interface into @p t. */
static void control_descriptor(topology *t, const uint8_t *d)
{
    uint8_t length = d[0], subtype = d[2];

    if(subtype == AC_HEADER || length < 5 || t->count == ENTITIES) return;

    entity *e = &t->entities[t->count];

    memset(e, 0, sizeof(*e));
    e->id      = d[3];
    e->subtype = subtype;

    bool v2 = t->version == 2;

    if(subtype == AC_INPUT_TERMINAL && length >= 8)
    {
        e->type  = le16(d + 4);
        e->clock = v2 ? d[7] : 0;
    }
    else if(subtype == AC_OUTPUT_TERMINAL && length >= 9)
    {
        e->type  = le16(d + 4);
        e->clock = v2 ? d[8] : 0;
        sources(e, d + 7, 1);
    }
    else if((subtype == AC_MIXER || subtype == AC_SELECTOR || (v2 && subtype == AC2_CLOCK_SELECTOR)) &&
            length >= 5u + d[4])
        sources(e, d + 5, d[4]);
    else if(subtype == AC_FEATURE && length >= 6)
    {
        sources(e, d + 4, 1);

        if(!v2 && length > 7 && d[5])
            features(e, 1, d + 6, d[5], (length - 7u) / d[5]);
        else if(v2)
            features(e, 2, d + 5, 4, (length - 6u) / 4);
    }
    else if(!v2 && (subtype == AC1_PROCESSING || subtype == AC1_EXTENSION) && length >= 7u + d[6])
        sources(e, d + 7, d[6]);
    else if(v2 && (subtype == AC2_PROCESSING || subtype == AC2_EXTENSION) && length >= 7u + d[6])
        sources(e, d + 7, d[6]);
    else if(v2 && subtype == AC2_EFFECT && length >= 7)
        sources(e, d + 6, 1);
    else if(v2 && (subtype == AC2_CLOCK_MULTIPLY || subtype == AC2_RATE_CONVERTER) && length >= 5)
        sources(e, d + 4, 1);
    else if(!(v2 && subtype == AC2_CLOCK_SOURCE))
        return;

    t->count++;
}

/**
 * Walks back from entity @p from to terminal @p to through the units' sources: true when it reaches it, with the first
 * feature unit on the way in @p feature.
 */
static bool path(const topology *t, uint8_t from, uint8_t to, int depth, uac_feature *feature)
{
    const entity *e = find(t, from, 0);

    if(!e || depth > 16) return false;
    if(from == to) return true;

    for(unsigned s = 0; s < e->source_count; s++)
    {
        uac_feature found = {0};

        if(path(t, e->sources[s], to, depth + 1, &found))
        {
            *feature = e->subtype == AC_FEATURE && e->feature.unit ? e->feature : found;
            return true;
        }
    }

    return false;
}

/**
 * The clock source a terminal's clock leads to, through selectors (their first input) and multipliers; @p selector, the
 * first selector on the way, which has to be told to take that input, or 0.
 */
static uint8_t clock_source(const topology *t, uint8_t id, uint8_t *selector)
{
    *selector = 0;

    for(int depth = 0; id && depth < 8; depth++)
    {
        const entity *e = find(t, id, 0);

        if(!e) return 0;
        if(e->subtype == AC2_CLOCK_SOURCE) return id;
        if(e->subtype == AC2_CLOCK_SELECTOR && !*selector) *selector = id;

        id = e->source_count ? e->sources[0] : 0;
    }

    return 0;
}

/** The packet's bytes at most for a setting's endpoint: its packets in a service interval. */
static uint32_t packet_most(const uac_setting *s)
{ return (uint32_t)(s->max_packet & 0x7FF) * (1u + (s->max_packet >> 11 & 3)); }

/** Microframes between a setting's packets. */
static uint32_t microframes(const uac_setting *s, bool high_speed)
{
    uint32_t exponent = s->interval ? s->interval - 1u : 0;

    if(exponent > 3 && high_speed) exponent = 3;  // A packet a frame is as far apart as audio goes.

    return high_speed ? 1u << exponent : 8;
}

bool uac_takes(const uac_setting *s, uint32_t rate)
{
    if(s->continuous) return rate >= s->rates[0] && rate <= s->rates[1];

    for(unsigned i = 0; i < s->rate_count; i++)
        if(s->rates[i] == rate) return true;

    return false;
}

/** Whether a setting's endpoint carries @p rate's packets: their frames, rounded up. */
static bool carries(const uac_setting *s, uint32_t rate, bool high_speed)
{
    uint32_t frames = (rate * microframes(s, high_speed) + 7999) / 8000;

    return frames * uac_frame_bytes(s) <= packet_most(s);
}

/** How well a setting suits: its best rate first, then two channels, more than one, and 16-bit samples. */
static int score(const uac_setting *s, bool high_speed)
{
    static const uint32_t preferred[] = UAC_PREFERRED_RATES;
    int                   rank        = -1;

    for(unsigned i = 0; i < sizeof(preferred) / sizeof(preferred[0]) && rank < 0; i++)
        if(uac_takes(s, preferred[i]) && carries(s, preferred[i], high_speed)) rank = (int)i;

    if(rank < 0) return -1;

    return (16 - rank) << 8 | (s->channels == 2) << 7 | (s->channels > 1) << 6 | (s->subframe == 2) << 5;
}

/** Reads the descriptors of a streaming interface's alternate setting, from @p d to @p end, into @p s. */
static bool streaming_setting(uint8_t version, const uint8_t *d, const uint8_t *end, uac_setting *s)
{
    bool general = false, format = false;

    for(; d + 2 <= end && d[0] >= 2 && d + d[0] <= end && d[1] != DESCRIPTOR_INTERFACE; d += d[0])
    {
        uint8_t length = d[0], type = d[1];

        if(type == DESCRIPTOR_CS_IF && length >= 4 && d[2] == AS_GENERAL)
        {
            s->terminal = d[3];

            // PCM: UAC 1's format tag 1; UAC 2's type I with PCM among its formats.
            if(version == 1)
                general = length >= 7 && le16(d + 5) == 1;
            else
            {
                general     = length >= 11 && d[5] == 1 && le32(d + 6) & 1;
                s->channels = length >= 11 ? d[10] : 0;
            }
        }
        else if(type == DESCRIPTOR_CS_IF && length >= 6 && d[2] == AS_FORMAT_TYPE && d[3] == 1)
        {
            if(version == 2)
            {
                s->subframe = d[4];
                s->bits     = d[5];

                // The rates are the clock's, asked later: any until then.
                s->continuous = true;
                s->rates[0]   = UAC_RATE_MIN;
                s->rates[1]   = UAC_RATE_MAX;
                format        = true;
            }
            else if(length >= 8)
            {
                s->channels = d[4];
                s->subframe = d[5];
                s->bits     = d[6];

                unsigned count = d[7];

                if(!count && length >= 14)
                {
                    s->continuous = true;
                    s->rates[0]   = le24(d + 8);
                    s->rates[1]   = le24(d + 11);
                }

                for(unsigned i = 0; count && i < count && i < UAC_RATES && 8 + 3 * i + 3 <= length; i++)
                    s->rates[s->rate_count++] = le24(d + 8 + 3 * i);

                format = true;
            }
        }
        else if(type == DESCRIPTOR_ENDPOINT && length >= 7 && (d[3] & 3) == 1)
        {
            // The first isochronous endpoint carries the data; a second, IN, is the first's feedback.
            if(!s->endpoint)
            {
                s->endpoint   = d[2];
                s->sync       = d[3] >> 2 & 3;
                s->max_packet = le16(d + 4);
                s->interval   = d[6];
            }
            else if(!s->feedback && (d[2] & 0x80) && !(s->endpoint & 0x80))
            {
                s->feedback            = d[2];
                s->feedback_max_packet = le16(d + 4);
                s->feedback_interval   = d[6];
            }
        }
        else if(type == DESCRIPTOR_CS_EP && length >= 4 && d[2] == 1 && !s->feedback && version == 1)
            s->rate_control = d[3] & 1;
    }

    return general && format && s->endpoint && s->channels >= 1 && s->channels <= UAC_CHANNELS && s->subframe >= 2 &&
           s->subframe <= 4 && s->bits <= s->subframe * 8 && (s->rate_count || s->continuous);
}

/** Whether interface @p number is one of the function's streaming interfaces. */
static bool ours(const uint8_t *list, unsigned count, uint8_t number)
{
    for(unsigned i = 0; i < count; i++)
        if(list[i] == number) return true;

    return false;
}

bool uac_parse(const uint8_t *config, size_t length, uint8_t control, bool high_speed, uac_function *out)
{
    static topology t;  // Large: kept off the kernel's stack.
    const uint8_t  *end = config + length;
    uint8_t         streaming[32];
    unsigned        streaming_count = 0;
    bool            in_control = false, any = true;
    uac_setting     best[2];
    int             best_score[2] = {-1, -1};

    memset(out, 0, sizeof(*out));
    memset(&t, 0, sizeof(t));
    out->control = control;

    // The control interface: its header, its entities; the streaming interfaces its header or association names.
    uint8_t association_first = 0, association_count = 0;

    for(const uint8_t *d = config; d + 2 <= end && d[0] >= 2 && d + d[0] <= end; d += d[0])
    {
        if(d[1] == DESCRIPTOR_ASSOCIATION && d[0] >= 8 && d[2] <= control && control < d[2] + d[3])
        {
            association_first = d[2];
            association_count = d[3];
        }

        if(d[1] == DESCRIPTOR_INTERFACE && d[0] >= 9)
            in_control = d[2] == control && d[3] == 0 && d[5] == CLASS_AUDIO && d[6] == SUBCLASS_CONTROL;
        else if(in_control && d[1] == DESCRIPTOR_CS_IF && d[0] >= 3)
        {
            if(d[2] == AC_HEADER && d[0] >= 5)
            {
                t.version = le16(d + 3) >= 0x0200 ? 2 : 1;

                if(t.version == 1 && d[0] >= 8)
                {
                    any = false;

                    for(unsigned i = 0; i < d[7] && 8 + i < d[0] && streaming_count < 32; i++)
                        streaming[streaming_count++] = d[8 + i];
                }
            }
            else if(t.version)
                control_descriptor(&t, d);
        }
    }

    if(!t.version) return false;

    out->version = t.version;

    if(t.version == 2 && association_count)
    {
        any = false;

        for(unsigned i = 1; i < association_count && streaming_count < 32; i++)
            streaming[streaming_count++] = (uint8_t)(association_first + i);
    }

    // The streaming interfaces' alternate settings.
    for(const uint8_t *d = config; d + 2 <= end && d[0] >= 2 && d + d[0] <= end; d += d[0])
    {
        if(d[1] != DESCRIPTOR_INTERFACE || d[0] < 9 || d[5] != CLASS_AUDIO || d[6] != SUBCLASS_STREAMING || !d[3] ||
           !d[4])
            continue;

        if(!any && !ours(streaming, streaming_count, d[2])) continue;

        uac_setting s;

        memset(&s, 0, sizeof(s));
        s.interface = d[2];
        s.alternate = d[3];

        if(!streaming_setting(t.version, d + d[0], end, &s)) continue;

        int which = s.endpoint & 0x80 ? 1 : 0;
        int value = score(&s, high_speed);

        if(value > best_score[which])
        {
            best_score[which] = value;
            best[which]       = s;
        }
    }

    // Each direction's path: from the streaming terminal to the device's own, and the feature unit on it.
    for(int which = 0; which < 2; which++)
    {
        if(best_score[which] < 0) continue;

        uac_direction *dir             = which ? &out->record : &out->play;
        uint8_t        stream_terminal = best[which].terminal;

        for(int i = 0; i < t.count && !dir->present; i++)
        {
            const entity *e       = &t.entities[i];
            uac_feature   feature = {0};

            if(which == 0 && e->subtype == AC_OUTPUT_TERMINAL && e->type >> 8 != 0x01 &&
               find(&t, stream_terminal, AC_INPUT_TERMINAL) && path(&t, e->id, stream_terminal, 0, &feature))
            {
                dir->terminal = e->type;
                dir->feature  = feature;
                dir->present  = true;
            }
            else if(which == 1 && e->subtype == AC_INPUT_TERMINAL && e->type >> 8 != 0x01 &&
                    find(&t, stream_terminal, AC_OUTPUT_TERMINAL) && path(&t, stream_terminal, e->id, 0, &feature))
            {
                dir->terminal = e->type;
                dir->feature  = feature;
                dir->present  = true;
            }
        }

        // A function whose topology does not say still plays or records, without a volume.
        if(!dir->present && find(&t, stream_terminal, which ? AC_OUTPUT_TERMINAL : AC_INPUT_TERMINAL))
        {
            dir->terminal = which ? 0x0201 : 0x0301;
            dir->present  = true;
        }

        if(!dir->present) continue;

        const entity *terminal = find(&t, stream_terminal, which ? AC_OUTPUT_TERMINAL : AC_INPUT_TERMINAL);

        dir->setting = best[which];
        dir->clock   = t.version == 2 ? clock_source(&t, terminal->clock, &dir->selector) : 0;
    }

    return out->play.present || out->record.present;
}

uint32_t uac_choose_rate(const uac_function *f, uint32_t *record_rate)
{
    static const uint32_t preferred[] = UAC_PREFERRED_RATES;
    const unsigned        count       = sizeof(preferred) / sizeof(preferred[0]);
    uint32_t              play = 0, record = 0;

    for(unsigned i = 0; i < count && !play; i++)
        if((!f->play.present || uac_takes(&f->play.setting, preferred[i])) &&
           (!f->record.present || uac_takes(&f->record.setting, preferred[i])))
            play = record = preferred[i];

    for(unsigned i = 0; i < count && !play && f->play.present; i++)
        if(uac_takes(&f->play.setting, preferred[i])) play = preferred[i];

    for(unsigned i = 0; i < count && !record && f->record.present; i++)
        if(uac_takes(&f->record.setting, preferred[i])) record = preferred[i];

    *record_rate = f->record.present ? record : 0;
    return f->play.present ? play : record;
}

void uac_clock_rates(uac_setting *s, const uint8_t *data, size_t length)
{
    static const uint32_t preferred[] = UAC_PREFERRED_RATES;

    if(length < 2) return;

    unsigned ranges = le16(data);

    s->continuous = false;
    s->rate_count = 0;

    for(unsigned p = 0; p < sizeof(preferred) / sizeof(preferred[0]) && s->rate_count < UAC_RATES; p++)
        for(unsigned r = 0; r < ranges && 2 + 12 * r + 12 <= length; r++)
        {
            uint32_t min = le32(data + 2 + 12 * r), max = le32(data + 6 + 12 * r), step = le32(data + 10 + 12 * r);

            if(preferred[p] >= min && preferred[p] <= max && (!step || (preferred[p] - min) % step == 0))
            {
                s->rates[s->rate_count++] = preferred[p];
                break;
            }
        }
}

void uac_to_device(const uac_setting *s, const int16_t *in, uint8_t *out, uint32_t frames)
{
    unsigned channels = s->channels, size = s->subframe;

    for(uint32_t f = 0; f < frames; f++, in += 2)
        for(unsigned c = 0; c < channels; c++)
        {
            int16_t sample = channels == 1 ? (int16_t)((in[0] + in[1]) / 2) : c < 2 ? in[c] : 0;

            // The sample's 16 bits in the subframe's top bytes, the bytes below them 0.
            for(unsigned b = 0; b + 2 < size; b++) *out++ = 0;

            *out++ = (uint8_t)sample;
            *out++ = (uint8_t)((uint16_t)sample >> 8);
        }
}

void uac_from_device(const uac_setting *s, const uint8_t *in, int16_t *out, uint32_t frames)
{
    unsigned channels = s->channels, size = s->subframe;

    for(uint32_t f = 0; f < frames; f++, in += channels * size, out += 2)
    {
        // The top 16 bits of the first two channels' samples.
        int16_t left  = (int16_t)le16(in + size - 2);
        int16_t right = channels > 1 ? (int16_t)le16(in + 2 * size - 2) : left;

        out[0] = left;
        out[1] = right;
    }
}

uint32_t uac_feedback_step(const uint8_t *data, uint32_t length, bool high_speed, uint32_t microframes,
                           uint32_t nominal)
{
    uint32_t candidates[3] = {0, 0, 0};

    // The format the speed has first; some full speed devices send high speed's.
    if(length >= 3)
    {
        uint32_t full = le24(data) << 2;  // 10.14 frames a frame as 16.16.

        if(length >= 4 && high_speed)
            candidates[0] = (uint32_t)((uint64_t)le32(data) * microframes);
        else
            candidates[0] = (uint32_t)((uint64_t)full * microframes / 8);

        // At full speed, 16.16 frames a frame.
        if(length >= 4) candidates[1] = (uint32_t)((uint64_t)(high_speed ? full : le32(data)) * microframes / 8);

        // At high speed, 16.16 frames a packet, as some devices send it: the Sound BlasterX G5.
        if(length >= 4 && high_speed) candidates[2] = le32(data);
    }

    for(int i = 0; i < 3; i++)
        if(candidates[i] && candidates[i] >= nominal - nominal / 8 && candidates[i] <= nominal + nominal / 8)
            return candidates[i];

    return 0;
}

int16_t uac_volume(unsigned volume, int16_t min, int16_t max, int16_t res, bool gain)
{
    if(min > max) min = max;

    int32_t top    = gain || max <= 0 || min >= 0 ? max : 0;
    int32_t bottom = top - 48 * 256 > min ? top - 48 * 256 : min;
    int32_t value  = volume >= 100 ? top : bottom + (top - bottom) * (int32_t)volume / 100;
    int32_t step   = res > 0 ? res : 1;

    // To the nearest of the unit's steps, which some devices take alone, and within its range.
    value = min + (value - min + step / 2) / step * step;
    return (int16_t)(value > max ? value - step >= min ? value - step : min : value);
}

bool uac_range16(const uint8_t *data, size_t length, int16_t *min, int16_t *max, int16_t *res)
{
    if(length < 8 || !le16(data)) return false;

    *min = (int16_t)le16(data + 2);
    *max = (int16_t)le16(data + 4);
    *res = (int16_t)le16(data + 6);
    return true;
}