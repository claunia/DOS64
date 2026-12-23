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
 * @file leiso.c
 * @brief BTAUDIO.SYS's HCI commands and events of LE's connected isochronous channels (D386).
 */

#include "leiso.h"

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

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t le24(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16; }

size_t leiso_set_cig(uint8_t *out, uint8_t cig_id, const bap_cig_params *cig)
{
    uint8_t *p = out;

    *p++ = cig_id;
    p    = put24(p, cig->interval);  // C to P.
    p    = put24(p, cig->interval);  // P to C: the same, as BAP's settings have it.
    *p++ = 0;                        // Worst_Case_SCA: 251 to 500 ppm.
    *p++ = 0;                        // Packing: sequential.
    *p++ = cig->framing;
    p    = put16(p, cig->latency);
    p    = put16(p, cig->source_latency);
    *p++ = cig->count;

    for(unsigned i = 0; i < cig->count && i < 2; i++)
    {
        *p++ = (uint8_t)i;  // CIS_ID.
        p    = put16(p, cig->sdu[i]);
        p    = put16(p, cig->source_sdu[i]);
        *p++ = cig->phy;
        *p++ = cig->phy;
        *p++ = cig->rtn;
        *p++ = cig->source_rtn;
    }

    return (size_t)(p - out);
}

size_t leiso_create_cis(uint8_t *out, unsigned count, const uint16_t *cis, const uint16_t *acl)
{
    uint8_t *p = out;

    *p++ = (uint8_t)count;

    for(unsigned i = 0; i < count; i++)
    {
        p = put16(p, cis[i]);
        p = put16(p, acl[i]);
    }

    return (size_t)(p - out);
}

size_t leiso_setup_path(uint8_t *out, uint16_t handle, uint8_t direction)
{
    uint8_t *p = put16(out, handle);

    *p++ = direction;
    *p++ = 0x00;  // Data_Path_ID: HCI.
    *p++ = 0x03;  // Codec_ID: transparent, the LC3 frames the host's.
    *p++ = 0;
    *p++ = 0;
    *p++ = 0;
    *p++ = 0;
    p    = put24(p, 0);  // Controller_Delay.
    *p++ = 0;            // No codec configuration.
    return (size_t)(p - out);
}

size_t leiso_remove_path(uint8_t *out, uint16_t handle, uint8_t directions)
{
    uint8_t *p = put16(out, handle);

    *p++ = directions;
    return (size_t)(p - out);
}

size_t leiso_remove_cig(uint8_t *out, uint8_t cig_id)
{
    out[0] = cig_id;
    return 1;
}

size_t leiso_disconnect(uint8_t *out, uint16_t handle, uint8_t reason)
{
    uint8_t *p = put16(out, handle);

    *p++ = reason;
    return (size_t)(p - out);
}

int leiso_cig_handles(const uint8_t *reply, size_t length, uint8_t *cig_id, uint16_t *handles, int max)
{
    if(length < 2 || length < 2 + (size_t)reply[1] * 2) return -1;

    *cig_id = reply[0];

    int n = reply[1] < max ? reply[1] : max;

    for(int i = 0; i < n; i++) handles[i] = le16(reply + 2 + 2 * i) & 0x0FFF;

    return n;
}

bool leiso_cis_established(const uint8_t *event, size_t length, leiso_cis *out)
{
    // The LE Meta event's code and length, its subevent, then 28 bytes of parameters (more in the second version).
    if(length < 3 + 28 || event[0] != 0x3E || (event[2] != 0x19 && event[2] != 0x2A) || event[1] + 2u != length)
        return false;

    const uint8_t *p = event + 3;

    out->status         = p[0];
    out->handle         = le16(p + 1) & 0x0FFF;
    out->cig_sync_delay = le24(p + 3);
    out->cis_sync_delay = le24(p + 6);
    out->latency_c_to_p = le24(p + 9);
    out->latency_p_to_c = le24(p + 12);
    out->phy_c_to_p     = p[15];
    out->phy_p_to_c     = p[16];
    out->nse            = p[17];
    out->bn_c_to_p      = p[18];
    out->bn_p_to_c      = p[19];
    out->ft_c_to_p      = p[20];
    out->ft_p_to_c      = p[21];
    out->max_pdu_c_to_p = le16(p + 22);
    out->max_pdu_p_to_c = le16(p + 24);
    out->iso_interval   = le16(p + 26);
    return true;
}

bool leiso_disconnected(const uint8_t *event, size_t length, uint16_t *handle, uint8_t *reason)
{
    if(length < 6 || event[0] != 0x05 || event[1] < 4 || event[2] != 0) return false;

    *handle = le16(event + 3) & 0x0FFF;
    *reason = event[5];
    return true;
}