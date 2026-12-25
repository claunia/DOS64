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
 * @file display_timing.c
 * @brief The display's refresh rate worked out from its timings: an EDID's for a resolution, or retraces seen.
 *
 * An EDID's detailed timings give the pixel clock, in 10 kHz units, and the active and blanking pixels and lines, so
 * the rate is exact: 148.5 MHz over 2200 by 1125 is 60 Hz, 148.35 MHz 59.94 Hz. Its standard timings give whole hertz.
 */

#include "dev/display_timing.h"

#define EDID_BLOCK         128
#define EDID_DETAILED      54  ///< The base block's four 18-byte descriptors.
#define EDID_STANDARD      38  ///< Its eight standard timings, two bytes each.
#define EDID_EXTENSIONS    126
#define DETAILED_SIZE      18
#define CEA_EXTENSION      0x02
#define CEA_DETAILED_START 2  ///< The byte of a CEA-861 block that tells where its detailed timings start.

uint32_t display_timing_millihertz(uint64_t pixel_clock, uint32_t htotal, uint32_t vtotal)
{
    uint64_t pixels = (uint64_t)htotal * vtotal;

    if(!pixels) return 0;

    return (uint32_t)((pixel_clock * 1000 + pixels / 2) / pixels);
}

/** A detailed timing descriptor's rate when it is a timing of width by height, not interlaced; 0 otherwise. */
static uint32_t detailed(const uint8_t *d, uint32_t width, uint32_t height)
{
    uint32_t clock = d[0] | (uint32_t)d[1] << 8;

    // A clock of 0 makes it a display descriptor, a name or limits; bit 7 of the flags an interlaced timing.
    if(!clock || d[17] & 0x80) return 0;

    uint32_t hactive = d[2] | (uint32_t)(d[4] & 0xF0) << 4, hblank = d[3] | (uint32_t)(d[4] & 0x0F) << 8;
    uint32_t vactive = d[5] | (uint32_t)(d[7] & 0xF0) << 4, vblank = d[6] | (uint32_t)(d[7] & 0x0F) << 8;

    if(hactive != width || vactive != height) return 0;

    return display_timing_millihertz((uint64_t)clock * 10000, hactive + hblank, vactive + vblank);
}

/** A standard timing's rate when it is one of width by height; 0 otherwise. */
static uint32_t standard(const uint8_t *edid, const uint8_t *s, uint32_t width, uint32_t height)
{
    // 01h 01h marks an entry unused; 0 is no width.
    if(!s[0] || (s[0] == 0x01 && s[1] == 0x01)) return 0;

    uint32_t h = (s[0] + 31U) * 8, v;

    switch(s[1] >> 6)
    {
        case 0:
            v = edid[18] == 1 && edid[19] < 3 ? h : h * 10 / 16;
            break;  // 1:1 before EDID 1.3, then 16:10.
        case 1:
            v = h * 3 / 4;
            break;
        case 2:
            v = h * 4 / 5;
            break;
        default:
            v = h * 9 / 16;
            break;
    }

    return h == width && v == height ? ((s[1] & 0x3FU) + 60) * 1000 : 0;
}

uint32_t display_timing_from_edid(const uint8_t *edid, size_t size, uint32_t width, uint32_t height)
{
    static const uint8_t header[8] = {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};

    if(!edid || size < EDID_BLOCK) return 0;

    for(int i = 0; i < 8; i++)
        if(edid[i] != header[i]) return 0;

    uint32_t rate;

    for(int i = 0; i < 4; i++)
        if((rate = detailed(edid + EDID_DETAILED + i * DETAILED_SIZE, width, height))) return rate;

    size_t extensions = edid[EDID_EXTENSIONS];

    if(extensions > size / EDID_BLOCK - 1) extensions = size / EDID_BLOCK - 1;

    for(size_t e = 1; e <= extensions; e++)
    {
        const uint8_t *block = edid + e * EDID_BLOCK;
        size_t         start = block[CEA_DETAILED_START];

        if(block[0] != CEA_EXTENSION || start < 4) continue;

        // The detailed timings fill the block from there up to its checksum, the first with a clock of 0 ending them.
        for(size_t at = start; at + DETAILED_SIZE < EDID_BLOCK && (block[at] || block[at + 1]); at += DETAILED_SIZE)
            if((rate = detailed(block + at, width, height))) return rate;
    }

    for(int i = 0; i < 8; i++)
        if((rate = standard(edid, edid + EDID_STANDARD + i * 2, width, height))) return rate;

    return 0;
}

uint32_t display_timing_from_retraces(const uint64_t *times, size_t count)
{
    if(count < 3 || times[count - 1] <= times[0]) return 0;

    uint64_t total = times[count - 1] - times[0], mean = total / (count - 1);

    // Every frame within 2% of the others': a bit that changes with something else is not a retrace.
    for(size_t i = 1; i < count; i++)
    {
        uint64_t frame = times[i] - times[i - 1], off = frame > mean ? frame - mean : mean - frame;

        if(times[i] <= times[i - 1] || off * 50 > mean) return 0;
    }

    uint64_t rate = ((count - 1) * 1000000000ULL + total / 2) / total;

    return rate >= DISPLAY_TIMING_LOWEST && rate <= DISPLAY_TIMING_HIGHEST ? (uint32_t)rate : 0;
}