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
 * @file avdtp.c
 * @brief AVDTP's packets for BTAUDIO.SYS (D358, D372).
 *
 * Written from AVDTP 1.3, sections 7.2.1 and 8.2 to 8.21, and A2DP 1.3.2, section 4.3. A signalling message is kept
 * in its single packet's form, a header byte (transaction label, packet type, message type), the signal identifier,
 * then the parameters; avdtp_packet() cuts one too long for the MTU into start, continue and end packets, and
 * avdtp_receive() puts them together again.
 */

#include "avdtp.h"

static uint8_t header(uint8_t label, uint8_t packet, uint8_t type)
{ return (uint8_t)((label & 0x0F) << 4 | (packet & 3) << 2 | (type & 3)); }

static void copy(uint8_t *to, const uint8_t *from, size_t length)
{
    for(size_t i = 0; i < length; i++) to[i] = from[i];
}

size_t avdtp_build(uint8_t *out, size_t size, uint8_t label, uint8_t type, uint8_t signal, const uint8_t *params,
                   size_t length)
{
    if(size < 2 + length) return 0;

    out[0] = header(label, AVDTP_PACKET_SINGLE, type);
    out[1] = signal & 0x3F;
    copy(out + 2, params, length);
    return 2 + length;
}

size_t avdtp_discover(uint8_t *out, size_t size, uint8_t label)
{ return avdtp_build(out, size, label, AVDTP_COMMAND, AVDTP_DISCOVER, NULL, 0); }

size_t avdtp_seid_command(uint8_t *out, size_t size, uint8_t label, uint8_t signal, uint8_t seid)
{
    uint8_t param = (uint8_t)(seid << 2);

    return avdtp_build(out, size, label, AVDTP_COMMAND, signal, &param, 1);
}

size_t avdtp_set_configuration(uint8_t *out, size_t size, uint8_t label, uint8_t acp_seid, uint8_t int_seid,
                               const uint8_t sbc[4], bool delay_reporting)
{
    uint8_t params[16];
    size_t  n = 0;

    params[n++] = (uint8_t)(acp_seid << 2);
    params[n++] = (uint8_t)(int_seid << 2);
    params[n++] = AVDTP_MEDIA_TRANSPORT;
    params[n++] = 0;
    params[n++] = AVDTP_MEDIA_CODEC;
    params[n++] = 6;
    params[n++] = AVDTP_MEDIA_AUDIO << 4;
    params[n++] = AVDTP_CODEC_SBC;

    for(unsigned i = 0; i < 4; i++) params[n++] = sbc[i];

    if(delay_reporting)
    {
        params[n++] = AVDTP_DELAY_REPORTING;
        params[n++] = 0;
    }

    return avdtp_build(out, size, label, AVDTP_COMMAND, AVDTP_SET_CONFIGURATION, params, n);
}

size_t avdtp_delay_report(uint8_t *out, size_t size, uint8_t label, uint8_t seid, uint16_t delay)
{
    uint8_t params[3] = {(uint8_t)(seid << 2), (uint8_t)(delay >> 8), (uint8_t)delay};

    return avdtp_build(out, size, label, AVDTP_COMMAND, AVDTP_DELAY_REPORT, params, 3);
}

unsigned avdtp_packets(size_t length, size_t mtu)
{
    if(length < 2 || mtu < 4) return 0;

    if(length <= mtu) return 1;

    // The start packet carries mtu - 3 bytes of parameters, each continue and the end packet up to mtu - 1.
    size_t rest    = length - 2 - (mtu - 3);
    size_t packets = 1 + (rest + mtu - 2) / (mtu - 1);

    return packets > 255 ? 0 : (unsigned)packets;
}

size_t avdtp_packet(const uint8_t *message, size_t length, size_t mtu, unsigned index, uint8_t *out, size_t size)
{
    unsigned packets = avdtp_packets(length, mtu);

    if(packets == 0 || index >= packets) return 0;

    if(packets == 1)
    {
        if(size < length) return 0;

        copy(out, message, length);
        return length;
    }

    uint8_t label = message[0] >> 4, type = message[0] & 3;

    if(index == 0)
    {
        if(size < mtu) return 0;

        out[0] = header(label, AVDTP_PACKET_START, type);
        out[1] = (uint8_t)packets;
        out[2] = message[1];
        copy(out + 3, message + 2, mtu - 3);
        return mtu;
    }

    size_t offset = 2 + (mtu - 3) + (index - 1) * (mtu - 1);
    size_t part   = length - offset < mtu - 1 ? length - offset : mtu - 1;

    if(size < 1 + part) return 0;

    out[0] = header(label, index + 1 == packets ? AVDTP_PACKET_END : AVDTP_PACKET_CONTINUE, type);
    copy(out + 1, message + offset, part);
    return 1 + part;
}

void avdtp_assembler_reset(avdtp_assembler *assembler)
{
    assembler->length    = 0;
    assembler->remaining = 0;
    assembler->size      = 0;
}

int avdtp_receive(avdtp_assembler *assembler, const uint8_t *packet, size_t length, avdtp_message *message)
{
    if(length < 1) return -1;

    uint8_t label = packet[0] >> 4, kind = packet[0] >> 2 & 3, type = packet[0] & 3;

    switch(kind)
    {
        case AVDTP_PACKET_SINGLE:
            // A single packet may come between a fragmented message's (an Abort may, 8.3): that one goes on.
            if(length < 2 || (packet[1] & 0x3F) == 0) return -1;

            message->label  = label;
            message->type   = type;
            message->signal = packet[1] & 0x3F;
            message->params = packet + 2;
            message->length = length - 2;
            return 1;
        case AVDTP_PACKET_START:
            avdtp_assembler_reset(assembler);

            if(length < 3 || packet[1] < 2 || (packet[2] & 0x3F) == 0 || length - 3 > AVDTP_MESSAGE_MAX) return -1;

            assembler->label     = label;
            assembler->type      = type;
            assembler->signal    = packet[2] & 0x3F;
            assembler->remaining = (uint8_t)(packet[1] - 1);
            assembler->size      = length;
            assembler->length    = length - 3;
            copy(assembler->buffer, packet + 3, length - 3);
            return 0;
        default:
        {
            bool end = kind == AVDTP_PACKET_END;

            if(assembler->remaining == 0) return -1;

            if(label != assembler->label || length > assembler->size || end != (assembler->remaining == 1) ||
               assembler->length + length - 1 > AVDTP_MESSAGE_MAX)
            {
                avdtp_assembler_reset(assembler);
                return -1;
            }

            copy(assembler->buffer + assembler->length, packet + 1, length - 1);
            assembler->length += length - 1;
            assembler->remaining--;

            if(!end) return 0;

            message->label  = assembler->label;
            message->type   = assembler->type;
            message->signal = assembler->signal;
            message->params = assembler->buffer;
            message->length = assembler->length;
            return 1;
        }
    }
}

unsigned avdtp_parse_discover(const avdtp_message *message, avdtp_sep *seps, unsigned max)
{
    unsigned count = 0;

    for(size_t i = 0; i + 1 < message->length && count < max; i += 2)
    {
        const uint8_t *p = message->params + i;

        seps[count].seid       = p[0] >> 2;
        seps[count].in_use     = (p[0] & 0x02) != 0;
        seps[count].media_type = p[1] >> 4;
        seps[count].tsep       = p[1] >> 3 & 1;
        count++;
    }

    return count;
}

bool avdtp_parse_capabilities(const uint8_t *params, size_t length, avdtp_capabilities *capabilities)
{
    *capabilities = (avdtp_capabilities){0};

    for(size_t i = 0; i < length;)
    {
        if(length - i < 2) return false;

        uint8_t        category = params[i], losc = params[i + 1];
        const uint8_t *data = params + i + 2;

        if(length - i - 2 < losc) return false;

        switch(category)
        {
            case AVDTP_MEDIA_TRANSPORT:
                capabilities->media_transport = true;
                break;
            case AVDTP_REPORTING:
                capabilities->reporting = true;
                break;
            case AVDTP_CONTENT_PROTECTION:
                capabilities->content_protection = true;
                break;
            case AVDTP_DELAY_REPORTING:
                capabilities->delay_reporting = true;
                break;
            case AVDTP_MEDIA_CODEC:
                if(losc < 2) return false;

                capabilities->codec      = true;
                capabilities->media_type = data[0] >> 4;
                capabilities->codec_type = data[1];

                if(capabilities->media_type == AVDTP_MEDIA_AUDIO && capabilities->codec_type == AVDTP_CODEC_SBC &&
                   losc >= 6)
                {
                    copy(capabilities->sbc, data + 2, 4);
                    capabilities->has_sbc = true;
                }
                break;
            default:
                break;
        }

        i += 2 + (size_t)losc;
    }

    return true;
}

bool avdtp_parse_delay_report(const avdtp_message *message, uint8_t *seid, uint16_t *delay)
{
    if(message->signal != AVDTP_DELAY_REPORT || message->length < 3) return false;

    *seid  = message->params[0] >> 2;
    *delay = (uint16_t)(message->params[1] << 8 | message->params[2]);
    return true;
}

uint8_t avdtp_error_code(const avdtp_message *message)
{ return message->length > 0 ? message->params[message->length - 1] : 0; }

/** The first of @p order's bits that @p field has, 0 if none. */
static uint8_t first_of(uint8_t field, const uint8_t *order, unsigned count)
{
    for(unsigned i = 0; i < count; i++)
        if(field & order[i]) return order[i];

    return 0;
}

/** Whether exactly one bit of @p mask is set in @p field. */
static bool one_bit(uint8_t field, uint8_t mask)
{
    uint8_t bits = field & mask;

    return bits != 0 && (bits & (bits - 1)) == 0;
}

bool avdtp_sbc_config(const uint8_t element[4], uint8_t bitpool, sbc_config *config)
{
    static const uint8_t frequencies[4] = {AVDTP_SBC_16000, AVDTP_SBC_32000, AVDTP_SBC_44100, AVDTP_SBC_48000};
    static const uint8_t modes[4]  = {AVDTP_SBC_MONO, AVDTP_SBC_DUAL_CHANNEL, AVDTP_SBC_STEREO, AVDTP_SBC_JOINT_STEREO};
    static const uint8_t blocks[4] = {AVDTP_SBC_BLOCKS_4, AVDTP_SBC_BLOCKS_8, AVDTP_SBC_BLOCKS_12, AVDTP_SBC_BLOCKS_16};

    if(!one_bit(element[0], 0xF0) || !one_bit(element[0], 0x0F) || !one_bit(element[1], 0xF0) ||
       !one_bit(element[1], 0x0C) || !one_bit(element[1], 0x03))
        return false;

    for(unsigned i = 0; i < 4; i++)
    {
        if(element[0] & frequencies[i]) config->frequency = (uint8_t)i;

        if(element[0] & modes[i]) config->mode = (uint8_t)i;

        if(element[1] & blocks[i]) config->blocks = (uint8_t)(4 * (i + 1));
    }

    config->subbands   = element[1] & AVDTP_SBC_SUBBANDS_8 ? 8 : 4;
    config->allocation = element[1] & AVDTP_SBC_SNR ? SBC_ALLOCATION_SNR : SBC_ALLOCATION_LOUDNESS;
    config->bitpool    = bitpool;
    config->msbc       = 0;
    return sbc_config_valid(config);
}

bool avdtp_sbc_choose(const uint8_t capabilities[4], uint8_t chosen[4], sbc_config *config)
{
    static const uint8_t frequencies[4] = {AVDTP_SBC_48000, AVDTP_SBC_44100, AVDTP_SBC_32000, AVDTP_SBC_16000};
    static const uint8_t modes[4]  = {AVDTP_SBC_JOINT_STEREO, AVDTP_SBC_STEREO, AVDTP_SBC_DUAL_CHANNEL, AVDTP_SBC_MONO};
    static const uint8_t blocks[4] = {AVDTP_SBC_BLOCKS_16, AVDTP_SBC_BLOCKS_12, AVDTP_SBC_BLOCKS_8, AVDTP_SBC_BLOCKS_4};
    static const uint8_t subbands[2]    = {AVDTP_SBC_SUBBANDS_8, AVDTP_SBC_SUBBANDS_4};
    static const uint8_t allocations[2] = {AVDTP_SBC_LOUDNESS, AVDTP_SBC_SNR};

    uint8_t frequency = first_of(capabilities[0], frequencies, 4), mode = first_of(capabilities[0], modes, 4);
    uint8_t block = first_of(capabilities[1], blocks, 4), subband = first_of(capabilities[1], subbands, 2);
    uint8_t allocation = first_of(capabilities[1], allocations, 2);

    if(!frequency || !mode || !block || !subband || !allocation) return false;

    unsigned minimum = capabilities[2] > SBC_BITPOOL_MIN ? capabilities[2] : SBC_BITPOOL_MIN;
    unsigned maximum = capabilities[3];
    bool     one     = mode == AVDTP_SBC_MONO || mode == AVDTP_SBC_DUAL_CHANNEL;
    unsigned limit   = (one ? 16u : 32u) * (subband == AVDTP_SBC_SUBBANDS_8 ? 8u : 4u);

    // A2DP's high quality (table 4.7): 48 kHz's bitpools are two less than 44.1 kHz's, which the others take.
    unsigned bitpool = (one ? 31u : 53u) - (frequency == AVDTP_SBC_48000 ? 2u : 0u);

    if(limit > SBC_BITPOOL_MAX) limit = SBC_BITPOOL_MAX;

    if(bitpool > maximum) bitpool = maximum;

    if(bitpool > limit) bitpool = limit;

    if(bitpool < minimum) bitpool = minimum;

    if(bitpool > maximum || bitpool > limit) return false;

    chosen[0] = frequency | mode;
    chosen[1] = block | subband | allocation;
    chosen[2] = (uint8_t)minimum;
    chosen[3] = (uint8_t)bitpool;
    return avdtp_sbc_config(chosen, (uint8_t)bitpool, config);
}

void avdtp_media_init(avdtp_media *media, uint16_t sequence, uint32_t timestamp, uint32_t ssrc)
{
    media->sequence  = sequence;
    media->timestamp = timestamp;
    media->ssrc      = ssrc;
}

static void put32(uint8_t *out, uint32_t value)
{
    out[0] = (uint8_t)(value >> 24);
    out[1] = (uint8_t)(value >> 16);
    out[2] = (uint8_t)(value >> 8);
    out[3] = (uint8_t)value;
}

/** The RTP header (RFC 3550, 5.1): version 2, no padding, extension or CSRC, marker 0 (A2DP, 4.3.3). */
static void rtp_header(const avdtp_media *media, uint8_t *out)
{
    out[0] = 0x80;
    out[1] = AVDTP_PAYLOAD_TYPE;
    out[2] = (uint8_t)(media->sequence >> 8);
    out[3] = (uint8_t)media->sequence;
    put32(out + 4, media->timestamp);
    put32(out + 8, media->ssrc);
}

#define MEDIA_HEADERS (AVDTP_RTP_HEADER + AVDTP_SBC_PAYLOAD_HEADER)

unsigned avdtp_media_frames(size_t frame_length, size_t mtu)
{
    if(frame_length == 0 || mtu <= MEDIA_HEADERS) return 0;

    size_t frames = (mtu - MEDIA_HEADERS) / frame_length;

    return frames > 15 ? 15 : (unsigned)frames;
}

size_t avdtp_media_packet(avdtp_media *media, const uint8_t *frames, size_t frame_length, unsigned count,
                          unsigned samples, size_t mtu, uint8_t *out, size_t size)
{
    size_t length = MEDIA_HEADERS + count * frame_length;

    if(count == 0 || count > 15 || length > mtu || length > size) return 0;

    rtp_header(media, out);
    out[AVDTP_RTP_HEADER] = (uint8_t)count;
    copy(out + MEDIA_HEADERS, frames, count * frame_length);
    media->sequence++;
    media->timestamp += count * samples;
    return length;
}

unsigned avdtp_media_fragments(size_t frame_length, size_t mtu)
{
    if(frame_length == 0 || mtu <= MEDIA_HEADERS) return 0;

    size_t part = mtu - MEDIA_HEADERS, fragments = (frame_length + part - 1) / part;

    return fragments > 15 ? 0 : (unsigned)fragments;
}

size_t avdtp_media_fragment(avdtp_media *media, const uint8_t *frame, size_t frame_length, unsigned samples, size_t mtu,
                            unsigned index, uint8_t *out, size_t size)
{
    unsigned fragments = avdtp_media_fragments(frame_length, mtu);

    if(fragments == 0 || index >= fragments) return 0;

    size_t part = mtu - MEDIA_HEADERS, offset = index * part;
    size_t piece = frame_length - offset < part ? frame_length - offset : part;
    bool   last  = index + 1 == fragments;

    if(size < MEDIA_HEADERS + piece) return 0;

    rtp_header(media, out);
    out[AVDTP_RTP_HEADER] = (uint8_t)(0x80 | (index == 0 ? 0x40 : 0) | (last ? 0x20 : 0) | (fragments - index));
    copy(out + MEDIA_HEADERS, frame + offset, piece);
    media->sequence++;

    if(last) media->timestamp += samples;

    return MEDIA_HEADERS + piece;
}