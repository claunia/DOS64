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
 * @file image.c
 * @brief DR-DOS DISKCOPY's disk image footer, and the geometry of raw images (D184).
 */

#include "image.h"

#include <string.h>

static const char signature[] = "DiskImage 2.01 (C) 1990,1991 Digital Research Inc.";

/** The standard floppy formats, with the BPB DOS gave each. */
static const struct
{
    img_geometry geometry;
    uint8_t      cluster, media;
    uint16_t     root, fat;
} standard[] = {
    { {40, 1, 8, 512}, 1, 0xFE,  64, 1},
    { {40, 1, 9, 512}, 1, 0xFC,  64, 2},
    { {40, 2, 8, 512}, 2, 0xFF, 112, 1},
    { {40, 2, 9, 512}, 2, 0xFD, 112, 2},
    { {80, 2, 9, 512}, 2, 0xF9, 112, 3},
    {{80, 2, 15, 512}, 1, 0xF9, 224, 7},
    {{80, 2, 18, 512}, 1, 0xF0, 224, 9},
    {{80, 2, 36, 512}, 2, 0xF0, 240, 9},
};

#define STANDARD (sizeof(standard) / sizeof(standard[0]))

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p) { return (uint32_t)get16(p) | (uint32_t)get16(p + 2) << 16; }

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

uint32_t img_sectors(const img_geometry *g) { return (uint32_t)g->cylinders * g->heads * g->sectors; }

/** The total sectors a boot sector's BPB gives, 0 when it has none that makes sense. */
static uint32_t bpb_sectors(const uint8_t *boot)
{
    uint16_t size = get16(boot + 11), small = get16(boot + 19);

    if(size < 128 || size > 4096 || (size & (size - 1)) || !boot[13] || !boot[16] || !get16(boot + 24) ||
       !get16(boot + 26) || get16(boot + 26) > 2)
        return 0;

    return small ? small : get32(boot + 32);
}

/** Whether the boot sector's BPB describes a disk of @p g. */
static bool bpb_fits(const uint8_t *boot, const img_geometry *g)
{
    return boot && bpb_sectors(boot) == img_sectors(g) && get16(boot + 11) == g->sector_size &&
           get16(boot + 24) == g->sectors && get16(boot + 26) == g->heads;
}

bool img_read_footer(const uint8_t footer[IMG_FOOTER], uint64_t file_size, img_geometry *g, uint8_t *device_type)
{
    // "DiskImage n.nn (C) years Digital Research Inc", whatever the version and years.
    if(memcmp(footer, "DiskImage ", 10) || !memchr(footer, '\0', IMG_SIGNATURE)) return false;

    if(!strstr((const char *)footer, "Digital Research Inc")) return false;

    const uint8_t *record = footer + IMG_SIGNATURE;

    g->cylinders   = get16(record + 4);
    g->sector_size = get16(record + 7);
    g->heads       = (uint8_t)get16(record + 22);
    g->sectors     = (uint8_t)get16(record + 20);
    *device_type   = record[1];

    uint16_t total = get16(record + 15);

    return g->cylinders && g->heads && g->sectors && g->sector_size && img_sectors(g) == total &&
           (uint64_t)total * g->sector_size + IMG_FOOTER == file_size;
}

void img_write_footer(uint8_t footer[IMG_FOOTER], const img_geometry *g, uint8_t device_type, const uint8_t *boot)
{
    uint8_t *record = footer + IMG_SIGNATURE;

    memset(footer, 0, IMG_FOOTER);
    memcpy(footer, signature, sizeof(signature));

    record[0] = 5;  // Special functions: the BPB given, every sector of a track the same size.
    record[1] = device_type;
    put16(record + 2, 2);  // Attributes, as DR-DOS's DISKCOPY wrote them.
    put16(record + 4, g->cylinders);

    // The BPB, bytes per sector to heads; the hidden and large sector counts stay 0.
    if(bpb_fits(boot, g))
        memcpy(record + 7, boot + 11, 17);
    else
    {
        size_t s = 0;

        while(s < STANDARD && img_sectors(&standard[s].geometry) < img_sectors(g)) s++;

        if(s == STANDARD) s = 4;  // Larger than any: the 720K's.

        put16(record + 7, g->sector_size);
        record[9] = standard[s].cluster;
        put16(record + 10, 1);
        record[12] = 2;
        put16(record + 13, standard[s].root);
        put16(record + 15, (uint16_t)img_sectors(g));
        record[17] = standard[s].media;
        put16(record + 18, standard[s].fat);
        put16(record + 20, g->sectors);
        put16(record + 22, g->heads);
    }

    if(img_sectors(g) > 0xFFFF) put16(record + 15, 0);

    // The track layout: its number of sectors, their entries left empty as DR-DOS left them.
    put16(record + 38, g->sectors);
    memcpy(record + IMG_RECORD, record, IMG_RECORD);
}

bool img_guess_geometry(uint64_t size, const uint8_t *boot, img_geometry *g)
{
    uint32_t total = boot ? bpb_sectors(boot) : 0;

    if(total && (uint64_t)total * get16(boot + 11) == size)
    {
        uint32_t track = (uint32_t)get16(boot + 24) * get16(boot + 26);

        if(track && total % track == 0 && total / track <= 255 && get16(boot + 24) <= 255)
        {
            g->cylinders   = (uint16_t)(total / track);
            g->heads       = (uint8_t)get16(boot + 26);
            g->sectors     = (uint8_t)get16(boot + 24);
            g->sector_size = get16(boot + 11);
            return true;
        }
    }

    for(size_t s = 0; s < STANDARD; s++)
        if((uint64_t)img_sectors(&standard[s].geometry) * 512 == size)
        {
            *g = standard[s].geometry;
            return true;
        }

    return false;
}

uint8_t img_device_type(uint16_t drive_kib)
{
    switch(drive_kib)
    {
        case 1200:
            return 1;
        case 720:
            return 2;
        case 1440:
            return 7;
        case 2880:
            return 9;
        default:
            return 0;  // 360K and smaller.
    }
}