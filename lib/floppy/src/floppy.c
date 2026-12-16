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
 * @file floppy.c
 * @brief Floppy disk formats, the drives that take them, and FORMAT's choice of one.
 *
 * The gap lengths are those of the 82077AA's data sheet and of common practice: GAP3 for reading and writing is what
 * the controller waits after a sector's ID before its data, GAP3 for formatting is the space left between sectors.
 */

#include <base/string.h>

#include <floppy/floppy.h>

static const floppy_format formats[] = {
    { 160, 40, 1,  8, 0xFE, 1, false},
    { 180, 40, 1,  9, 0xFC, 1, false},
    { 320, 40, 2,  8, 0xFF, 1, false},
    { 360, 40, 2,  9, 0xFD, 1, false},
    { 720, 80, 2,  9, 0xF9, 1, false},
    {1200, 80, 2, 15, 0xF9, 1, false},
    {1440, 80, 2, 18, 0xF0, 1, false},
    {1680, 80, 2, 21, 0xF0, 2,  true},
    {2880, 80, 2, 36, 0xF0, 1, false},
};

#define FORMAT_COUNT (sizeof(formats) / sizeof(formats[0]))

const floppy_format *floppy_formats(size_t *count)
{
    *count = FORMAT_COUNT;
    return formats;
}

const floppy_format *floppy_format_find(uint16_t kib)
{
    for(size_t i = 0; i < FORMAT_COUNT; i++)
        if(formats[i].kib == kib) return &formats[i];

    return NULL;
}

const floppy_format *floppy_format_shaped(uint8_t cylinders, uint8_t heads, uint8_t sectors)
{
    for(size_t i = 0; i < FORMAT_COUNT; i++)
        if(formats[i].cylinders == cylinders && formats[i].heads == heads && formats[i].sectors == sectors)
            return &formats[i];

    return NULL;
}

uint32_t floppy_format_sectors(const floppy_format *format)
{ return (uint32_t)format->cylinders * format->heads * format->sectors; }

uint16_t floppy_drive_kib(floppy_drive drive)
{
    switch(drive)
    {
        case FLOPPY_DRIVE_360K:
            return 360;
        case FLOPPY_DRIVE_1200K:
            return 1200;
        case FLOPPY_DRIVE_720K:
            return 720;
        case FLOPPY_DRIVE_1440K:
            return 1440;
        case FLOPPY_DRIVE_2880K:
            return 2880;
        default:
            return 0;
    }
}

const char *floppy_drive_name(floppy_drive drive)
{
    switch(drive)
    {
        case FLOPPY_DRIVE_360K:
            return "5.25\" 360K";
        case FLOPPY_DRIVE_1200K:
            return "5.25\" 1.2M";
        case FLOPPY_DRIVE_720K:
            return "3.5\" 720K";
        case FLOPPY_DRIVE_1440K:
            return "3.5\" 1.44M";
        case FLOPPY_DRIVE_2880K:
            return "3.5\" 2.88M";
        default:
            return "none";
    }
}

bool floppy_mode_for(floppy_drive drive, const floppy_format *format, floppy_mode *mode)
{
    bool forty = format->cylinders == 40;

    *mode = (floppy_mode){.format = format, .gap_rw = 0x2A, .gap_format = 0x50};

    switch(drive)
    {
        case FLOPPY_DRIVE_360K:
            if(!forty) return false;

            mode->rate = FLOPPY_RATE_250K;
            return true;

        case FLOPPY_DRIVE_1200K:
            // Double-density disks spin at 360 rpm, which makes their 250 kbit/s 300.
            if(forty)
            {
                mode->rate        = FLOPPY_RATE_300K;
                mode->double_step = true;
                mode->gap_rw      = 0x23;
                return true;
            }

            if(format->kib != 1200) return false;

            mode->rate       = FLOPPY_RATE_500K;
            mode->gap_rw     = 0x1B;
            mode->gap_format = 0x54;
            return true;

        case FLOPPY_DRIVE_720K:
        case FLOPPY_DRIVE_1440K:
        case FLOPPY_DRIVE_2880K:
            if(format->kib == 720)
            {
                mode->rate = FLOPPY_RATE_250K;
                return true;
            }

            if(drive == FLOPPY_DRIVE_720K) return false;

            if(format->kib == 1440)
            {
                mode->rate       = FLOPPY_RATE_500K;
                mode->gap_rw     = 0x1B;
                mode->gap_format = 0x6C;
                return true;
            }

            if(format->kib == 1680)
            {
                mode->rate       = FLOPPY_RATE_500K;
                mode->gap_rw     = 0x1C;
                mode->gap_format = 0x0C;
                return true;
            }

            if(format->kib == 2880 && drive == FLOPPY_DRIVE_2880K)
            {
                mode->rate       = FLOPPY_RATE_1M;
                mode->gap_rw     = 0x1B;
                mode->gap_format = 0x53;
                return true;
            }

            return false;

        default:
            return false;
    }
}

size_t floppy_drive_formats(floppy_drive drive, const floppy_format **out, size_t max)
{
    size_t               n = 0;
    floppy_mode          mode;
    const floppy_format *own = floppy_format_find(floppy_drive_kib(drive));

    if(!own) return 0;

    if(n < max) out[n++] = own;

    for(size_t i = FORMAT_COUNT; i-- > 0 && n < max;)
        if(&formats[i] != own && floppy_mode_for(drive, &formats[i], &mode)) out[n++] = &formats[i];

    return n;
}

const floppy_format *floppy_match(floppy_drive drive, uint8_t rate, uint8_t sectors, uint8_t heads)
{
    floppy_mode mode;

    for(size_t i = 0; i < FORMAT_COUNT; i++)
        if(formats[i].sectors == sectors && formats[i].heads == heads && floppy_mode_for(drive, &formats[i], &mode) &&
           mode.rate == rate)
            return &formats[i];

    return NULL;
}

void floppy_chs(const floppy_format *format, uint32_t lba, uint8_t *cylinder, uint8_t *head, uint8_t *sector)
{
    uint32_t track = lba / format->sectors;

    *sector   = (uint8_t)(lba % format->sectors + 1);
    *head     = (uint8_t)(track % format->heads);
    *cylinder = (uint8_t)(track / format->heads);
}

size_t floppy_track_ids(const floppy_format *format, uint8_t cylinder, uint8_t head, uint8_t *ids)
{
    uint8_t order[64];
    size_t  count = format->sectors, position = 0;

    if(count > sizeof(order)) return 0;

    base_memset(order, 0, sizeof(order));

    // Each sector goes interleave places after the last one, or to the next free place after that.
    for(size_t s = 1; s <= count; s++)
    {
        while(order[position]) position = (position + 1) % count;

        order[position] = (uint8_t)s;
        position        = (position + (format->interleave ? format->interleave : 1)) % count;
    }

    for(size_t i = 0; i < count; i++)
    {
        ids[i * 4]     = cylinder;
        ids[i * 4 + 1] = head;
        ids[i * 4 + 2] = order[i];
        ids[i * 4 + 3] = 2;
    }

    return count;
}

uint16_t floppy_parse_size(const char *text)
{
    uint32_t whole = 0, fraction = 0, places = 0;
    bool     point = false;
    size_t   i     = 0;

    for(; (text[i] >= '0' && text[i] <= '9') || (text[i] == '.' && !point); i++)
    {
        if(text[i] == '.')
            point = true;
        else if(point)
        {
            if(places < 2) fraction = fraction * 10 + (uint32_t)(text[i] - '0');
            places++;
        }
        else if(whole < 100000)
            whole = whole * 10 + (uint32_t)(text[i] - '0');
    }

    if(!i) return 0;

    char unit = (char)base_toupper((unsigned char)text[i]);

    if(unit == 'K' || unit == 'M') i++;
    if(base_toupper((unsigned char)text[i]) == 'B') i++;
    if(text[i]) return 0;

    uint32_t kib;

    // A number with a point, or with M, is in megabytes, as DOS wrote them: 1.2 is 1200 KiB, 1.44 is 1440.
    if(point || unit == 'M')
    {
        if(places == 1) fraction *= 10;

        kib = whole * 1000 + fraction * 10;
    }
    else
        kib = whole;

    return kib <= 0xFFFF && floppy_format_find((uint16_t)kib) ? (uint16_t)kib : 0;
}

floppy_choice floppy_choose(floppy_drive drive, const floppy_request *request, const floppy_format **format)
{
    const floppy_format *f;
    floppy_mode          mode;
    bool                 shaped  = request->tracks || request->sectors;
    bool                 classic = request->one_side || request->four || request->eight;

    *format = NULL;

    if(request->kib && (shaped || classic)) return FLOPPY_CHOICE_INCOMPATIBLE;

    // /T and /N go together, and say what /1, /4 and /8 would.
    if(shaped && (!request->tracks || !request->sectors || request->four || request->eight))
        return FLOPPY_CHOICE_INCOMPATIBLE;

    if(request->kib)
        f = floppy_format_find(request->kib);
    else if(shaped)
        f = request->tracks > 0xFF || request->sectors > 0xFF
                ? NULL
                : floppy_format_shaped((uint8_t)request->tracks, request->one_side ? 1 : 2, (uint8_t)request->sectors);
    else if(classic)
        f = floppy_format_shaped(40, request->one_side ? 1 : 2, request->eight ? 8 : 9);
    else
        f = floppy_format_find(floppy_drive_kib(drive));

    if(!f) return FLOPPY_CHOICE_UNKNOWN;

    if(!floppy_mode_for(drive, f, &mode)) return FLOPPY_CHOICE_UNSUPPORTED;

    *format = f;
    return FLOPPY_CHOICE_OK;
}