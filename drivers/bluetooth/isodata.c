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
 * @file isodata.c
 * @brief LE's isochronous channels as HCI carries them: ISO data packets and the commands' return parameters (D386).
 */

#include "isodata.h"

static void copy(void *to, const void *from, size_t length)
{
    uint8_t       *t = to;
    const uint8_t *f = from;

    for(size_t i = 0; i < length; i++) t[i] = f[i];
}

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

bool iso_packet_handle(const uint8_t *packet, size_t length, uint16_t *handle)
{
    if(length < ISO_HEADER) return false;

    *handle = le16(packet) & 0x0FFF;
    return true;
}

bool iso_parse(const uint8_t *packet, size_t length, iso_packet *out)
{
    if(length < ISO_HEADER) return false;

    uint16_t first = le16(packet), load = le16(packet + 2);

    // The flags' RFU bit, and the load length's two.
    if((first & 0x8000) || (load & 0xC000) || (size_t)(load & 0x3FFF) != length - ISO_HEADER) return false;

    *out               = (iso_packet){0};
    out->handle        = first & 0x0FFF;
    out->boundary      = (first >> 12) & 3;
    out->has_timestamp = (first >> 14) & 1;

    const uint8_t *p = packet + ISO_HEADER;
    size_t         n = length - ISO_HEADER;

    if(out->has_timestamp)
    {
        if(n < ISO_TIMESTAMP) return false;

        out->timestamp = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
        p += ISO_TIMESTAMP;
        n -= ISO_TIMESTAMP;
    }

    if(out->boundary == ISO_PB_FIRST || out->boundary == ISO_PB_COMPLETE)
    {
        if(n < ISO_SDU_HEADER) return false;

        uint16_t field = le16(p + 2);

        out->sequence   = le16(p);
        out->sdu_length = field & 0x0FFF;
        out->status     = (field >> 14) & 3;
        p += ISO_SDU_HEADER;
        n -= ISO_SDU_HEADER;

        // Bits 12 and 13 are RFU; a complete SDU's length is what follows, unless it was lost.
        if((field & 0x3000) || out->status == 3) return false;

        if(out->boundary == ISO_PB_COMPLETE && out->status != ISO_STATUS_LOST && out->sdu_length != n) return false;
    }
    else if(out->has_timestamp)
        return false;  // Only an SDU's first packet carries the time stamp.

    out->data   = p;
    out->length = n;
    return true;
}

size_t iso_fragment(uint8_t *out, size_t *size, uint16_t handle, uint16_t sequence, const uint8_t *sdu, size_t length,
                    size_t offset, size_t mtu)
{
    bool   first = offset == 0;
    size_t room  = first ? (mtu > ISO_SDU_HEADER ? mtu - ISO_SDU_HEADER : 0) : mtu;
    size_t take  = length - offset < room ? length - offset : room;
    bool   last  = offset + take >= length;
    int    pb    = first ? (last ? ISO_PB_COMPLETE : ISO_PB_FIRST) : (last ? ISO_PB_LAST : ISO_PB_CONTINUE);
    size_t load  = take + (first ? ISO_SDU_HEADER : 0);

    if(!room || offset > length || length > 0x0FFF)
    {
        *size = 0;
        return 0;
    }

    out[0] = (uint8_t)handle;
    out[1] = (uint8_t)((handle >> 8 & 0x0F) | pb << 4);
    out[2] = (uint8_t)load;
    out[3] = (uint8_t)(load >> 8 & 0x3F);

    uint8_t *p = out + ISO_HEADER;

    if(first)
    {
        p[0] = (uint8_t)sequence;
        p[1] = (uint8_t)(sequence >> 8);
        p[2] = (uint8_t)length;
        p[3] = (uint8_t)(length >> 8 & 0x0F);
        p += ISO_SDU_HEADER;
    }

    copy(p, sdu + offset, take);
    *size = ISO_HEADER + load;
    return take;
}

bool iso_reassemble(iso_reassembly *r, const iso_packet *p)
{
    switch(p->boundary)
    {
        case ISO_PB_COMPLETE:
        case ISO_PB_FIRST:
            r->active        = p->boundary == ISO_PB_FIRST;
            r->sequence      = p->sequence;
            r->status        = p->status;
            r->expected      = p->sdu_length;
            r->timestamp     = p->timestamp;
            r->has_timestamp = p->has_timestamp;
            r->length        = 0;

            if(p->sdu_length > ISO_SDU_MAX || p->length > p->sdu_length)
            {
                r->active = false;
                r->status = ISO_STATUS_LOST;
                return p->boundary == ISO_PB_COMPLETE;
            }

            copy(r->sdu, p->data, p->length);
            r->length = p->length;
            return !r->active;
        default:
            if(!r->active) return false;

            if(r->length + p->length > r->expected)
            {
                r->active = false;
                r->status = ISO_STATUS_LOST;
                r->length = 0;
                return true;
            }

            copy(r->sdu + r->length, p->data, p->length);
            r->length += p->length;

            if(p->boundary == ISO_PB_CONTINUE) return false;

            r->active = false;

            if(r->length != r->expected)
            {
                r->status = ISO_STATUS_LOST;
                r->length = 0;
            }

            return true;
    }
}

bool iso_buffer_size(const uint8_t *reply, size_t length, uint16_t *le_mtu, uint8_t *le_packets, uint16_t *iso_mtu,
                     uint8_t *iso_packets)
{
    if(length < 3) return false;

    *le_mtu      = le16(reply);
    *le_packets  = reply[2];
    *iso_mtu     = length >= 6 ? le16(reply + 3) : 0;
    *iso_packets = length >= 6 ? reply[5] : 0;
    return true;
}

int iso_cig_handles(const uint8_t *reply, size_t length, uint8_t *cig, uint16_t *handles, int max)
{
    if(length < 2 || length < 2 + (size_t)reply[1] * 2) return -1;

    int count = reply[1];

    *cig = reply[0];

    for(int i = 0; i < count && i < max; i++) handles[i] = le16(reply + 2 + 2 * i) & 0x0FFF;

    return count < max ? count : max;
}