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
 * @file edid.c
 * @brief A display's EDID, as VESA's EDID 1.x base block describes it.
 */

#include <string.h>

#include "edid.h"

static unsigned le16(const uint8_t *p) { return (unsigned)p[0] | (unsigned)p[1] << 8; }

/** A descriptor's text, its 13 bytes ended by a line feed or padded with spaces. */
static void descriptor_text(const uint8_t *d, char out[14])
{
    int n = 0;

    for(int i = 5; i < 18 && d[i] != 0x0A && d[i]; i++) out[n++] = d[i] >= 0x20 && d[i] < 0x7F ? (char)d[i] : '?';

    while(n && out[n - 1] == ' ') n--;

    out[n] = '\0';
}

bool edid_parse(const uint8_t *edid, size_t size, edid_info *info)
{
    static const uint8_t header[8] = {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};

    memset(info, 0, sizeof(*info));

    if(size < 128 || memcmp(edid, header, sizeof(header))) return false;

    uint8_t sum = 0;

    for(int i = 0; i < 128; i++) sum = (uint8_t)(sum + edid[i]);

    info->checksum_ok = sum == 0;

    // The maker's three letters, five bits each, 'A' as 1, in a big-endian word.
    unsigned id = (unsigned)edid[8] << 8 | edid[9];

    for(int i = 0; i < 3; i++) info->maker[i] = (char)('A' - 1 + (id >> (10 - 5 * i) & 0x1F));

    info->product    = (uint16_t)le16(&edid[10]);
    info->serial     = (uint32_t)le16(&edid[12]) | (uint32_t)le16(&edid[14]) << 16;
    info->model_year = edid[16] == 0xFF;
    info->week       = info->model_year ? 0 : edid[16];
    info->year       = 1990u + edid[17];
    info->version    = edid[18];
    info->revision   = edid[19];
    info->digital    = edid[20] & 0x80;
    info->width_cm   = edid[21];
    info->height_cm  = edid[22];
    info->extensions = edid[126];

    // The four descriptors: detailed timings, the first the preferred mode, and texts.
    for(int at = 54; at < 126; at += 18)
    {
        const uint8_t *d = &edid[at];

        if(le16(d))
        {
            if(info->width) continue;

            unsigned clock = le16(d) * 10;  // kHz.
            unsigned ha = d[2] | (d[4] & 0xF0u) << 4, hb = d[3] | (d[4] & 0x0Fu) << 8;
            unsigned va = d[5] | (d[7] & 0xF0u) << 4, vb = d[6] | (d[7] & 0x0Fu) << 8;
            uint64_t total = (uint64_t)(ha + hb) * (va + vb);

            info->width           = ha;
            info->height          = va;
            info->clock_khz       = clock;
            info->refresh_centihz = total ? (unsigned)((uint64_t)clock * 100000 / total) : 0;
        }
        else if(d[3] == 0xFC)
            descriptor_text(d, info->name);
        else if(d[3] == 0xFF)
            descriptor_text(d, info->serial_text);
    }

    return true;
}