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
 * @file xdfvolume.c
 * @brief FORMAT's XDF volumes: the empty FAT12 volume of an XDF diskette, built in memory before it is written.
 *
 * The volume is what IBM's XDF diskettes hold, by their BIOS parameter blocks: 512-byte allocation units, 224 root
 * directory entries, media byte F9h, and FATs of 9, 11 or 22 sectors, which the layout of cylinder 0 counts on. The
 * 3.68M volume has allocation units of two sectors: with one, as XDFCOPY's boot sector for it has, its 7301 allocation
 * units would make it FAT16, whose FAT does not fit in 22 sectors (D597).
 */

#include <stdlib.h>
#include <string.h>

#include <fs/format.h>

#include "xdfvolume.h"

#define ROOT_ENTRIES 224
#define MEDIA        0xF9
#define DRIVE_NUMBER 36  ///< Of a FAT12 boot sector: the BIOS drive number, 0 for a diskette.

/** Sectors in memory, as an fs_device's context. */
typedef struct
{
    uint8_t *sectors;
    uint64_t count;
} memory;

static bool memory_read(void *context, uint64_t sector, uint32_t count, void *buffer)
{
    const memory *m = context;

    if(sector + count > m->count) return false;

    memcpy(buffer, m->sectors + sector * 512, (size_t)count * 512);
    return true;
}

static bool memory_write(void *context, uint64_t sector, uint32_t count, const void *buffer)
{
    const memory *m = context;

    if(sector + count > m->count) return false;

    memcpy(m->sectors + sector * 512, buffer, (size_t)count * 512);
    return true;
}

static fs_device device_of(memory *m, const nls_codepage *codepage, void (*now)(fs_time *time))
{
    return (fs_device){.sector_size = 512,
                       .sectors     = m->count,
                       .read        = memory_read,
                       .write       = memory_write,
                       .context     = m,
                       .allocate    = malloc,
                       .free        = free,
                       .codepage    = codepage,
                       .now         = now};
}

static uint16_t word(const uint8_t *at) { return (uint16_t)(at[0] | at[1] << 8); }

/** Sectors of an allocation unit: one, or as many as keep the volume FAT12. */
static uint32_t cluster_sectors(const xdf_format *format)
{
    uint32_t system = 1 + 2u * format->fat_sectors + ROOT_ENTRIES / 16, sectors = 1;

    while((xdf_total(format) - system) / sectors >= 4085) sectors *= 2;

    return sectors;
}

bool xdf_volume_build(const xdf_format *format, const char *label, const nls_codepage *codepage,
                      void (*now)(fs_time *time), uint8_t *volume)
{
    memory                m       = {volume, xdf_total(format)};
    fs_device             device  = device_of(&m, codepage, now);
    fs_fat_format_options options = {.type              = 12,
                                     .cluster_size      = cluster_sectors(format) * 512,
                                     .root_entries      = ROOT_ENTRIES,
                                     .fat_sectors       = format->fat_sectors,
                                     .label             = label && label[0] ? label : NULL,
                                     .sectors_per_track = format->sectors,
                                     .heads             = XDF_HEADS,
                                     .media             = MEDIA};

    memset(volume, 0, (size_t)m.count * 512);

    // The FATs must be the format's, as cylinder 0's layout has them, and XDF's programs know the volume by them.
    if(fs_fat_format(&device, &options) != FS_OK || xdf_format_of(volume) != format) return false;

    volume[DRIVE_NUMBER] = 0;

    // The clusters with no sector.
    uint64_t none[2 * XDF_MAX_SECTORS];
    size_t   count = 0;

    for(uint32_t lba = 0; lba < 2u * format->sectors; lba++)
    {
        xdf_place place;

        if(xdf_locate(format, lba, false, &place) && place.kind == XDF_NONE) none[count++] = lba;
    }

    return xdf_volume_mark_bad(format, volume, none, count);
}

bool xdf_volume_mark_bad(const xdf_format *format, uint8_t *volume, const uint64_t *sectors, size_t count)
{
    memory    m      = {volume, xdf_total(format)};
    fs_device device = device_of(&m, NULL, NULL);
    uint32_t  marked = 0;

    return !count || fs_fat_mark_bad(&device, sectors, count, &marked) == FS_OK;
}

void xdf_volume_get_info(const xdf_format *format, const uint8_t *volume, xdf_volume_info *info)
{
    uint32_t       per = volume[13], fat = word(volume + 22);
    uint32_t       system = word(volume + 14) + volume[16] * fat + word(volume + 17) / 16;
    const uint8_t *table  = volume + word(volume + 14) * 512u;

    info->cluster_size = per * 512;
    info->clusters     = (xdf_total(format) - system) / per;
    info->bad          = 0;
    info->serial       = (uint32_t)(volume[39] | volume[40] << 8 | volume[41] << 16 | (uint32_t)volume[42] << 24);

    // FAT12's bad cluster mark is FF7h.
    for(uint32_t cluster = 2; cluster < info->clusters + 2; cluster++)
    {
        uint32_t at    = cluster * 3 / 2;
        uint32_t entry = cluster & 1 ? word(table + at) >> 4 : word(table + at) & 0xFFF;

        if(entry == 0xFF7) info->bad++;
    }
}

bool xdf_volume_image(const xdf_format *format, const uint8_t *volume, const nls_codepage *codepage,
                      void (*now)(fs_time *time), uint8_t *image)
{
    // The little volume: one side of eight sectors, a FAT of one and a root directory of one.
    uint8_t               little[XDF_VOLUME_STANDARD * 512];
    memory                m       = {little, XDF_VOLUME_STANDARD};
    fs_device             device  = device_of(&m, codepage, now);
    fs_fat_format_options options = {.type              = 12,
                                     .cluster_size      = 512,
                                     .root_entries      = 16,
                                     .label             = "XDF",
                                     .sectors_per_track = XDF_VOLUME_STANDARD,
                                     .heads             = 1,
                                     .media             = MEDIA};

    memset(little, 0, sizeof(little));

    if(fs_fat_format(&device, &options) != FS_OK) return false;

    little[DRIVE_NUMBER] = 0;

    memcpy(image, volume, (size_t)xdf_total(format) * 512);
    memcpy(image + (1u + format->fat_sectors) * 512, little, sizeof(little));
    return true;
}