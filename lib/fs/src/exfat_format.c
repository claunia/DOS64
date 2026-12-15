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
 * @file exfat_format.c
 * @brief Formatting exFAT volumes.
 *
 * The cluster size follows the volume size as Windows chooses it, unless the caller gives one. The FAT starts after
 *  * the main and backup boot regions, and the cluster heap at a cluster boundary after the FAT. The heap begins with
 * the
 *  * allocation bitmap, then the up-case table and the root directory, each described by a FAT chain. The label goes on
 *  * through the driver.
 */

#include <base/string.h>

#include <fs/format.h>

#include "exfat_upcase.h"
#include "format_common.h"

#define ENTRY_SIZE 32

static void put16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, v);
    put16(p + 2, v >> 16);
}

static void put64(uint8_t *p, uint64_t v)
{
    put32(p, (uint32_t)v);
    put32(p + 4, (uint32_t)(v >> 32));
}

static uint32_t shift_of(uint32_t power)
{
    uint32_t shift = 0;

    while((1u << shift) < power) shift++;

    return shift;
}

/** The layout being written, in sectors. */
typedef struct
{
    uint32_t bytes_per_sector;
    uint32_t sectors_per_cluster;
    uint32_t cluster_size;
    uint64_t total;
    uint32_t fat_offset;
    uint32_t fat_length;
    uint32_t heap_offset;
    uint32_t clusters;

    // The first clusters of the heap.
    uint32_t bitmap_clusters;
    uint32_t upcase_clusters;
    uint32_t root_cluster;
} layout;

static uint64_t align(uint64_t value, uint64_t to) { return (value + to - 1) / to * to; }

static bool plan(const fs_device *device, const fs_exfat_format_options *o, layout *l)
{
    base_memset(l, 0, sizeof(*l));
    l->bytes_per_sector = device->sector_size;
    l->total            = device->sectors;

    uint64_t bytes = l->total * l->bytes_per_sector;

    if(l->bytes_per_sector < 512 || l->bytes_per_sector > 4096 || (l->bytes_per_sector & (l->bytes_per_sector - 1)) ||
       bytes < (1u << 20))
        return false;

    l->cluster_size = o->cluster_size           ? o->cluster_size
                      : bytes <= (256ull << 20) ? 4096
                      : bytes <= (32ull << 30)  ? 32768
                                                : 131072;

    if(l->cluster_size < l->bytes_per_sector) l->cluster_size = l->bytes_per_sector;

    if(l->cluster_size > (32u << 20) || (l->cluster_size & (l->cluster_size - 1))) return false;

    l->sectors_per_cluster = l->cluster_size / l->bytes_per_sector;

    // After the main and backup boot regions, at a cluster boundary when clusters are small enough for it.
    l->fat_offset = (uint32_t)align(24, l->sectors_per_cluster <= 256 ? l->sectors_per_cluster : 1);

    // The FAT and the heap depend on one another; a few rounds settle them.
    l->fat_length = 1;

    for(int round = 0; round < 8; round++)
    {
        l->heap_offset = (uint32_t)align(l->fat_offset + l->fat_length, l->sectors_per_cluster);

        if(l->heap_offset >= l->total) return false;

        uint64_t clusters = (l->total - l->heap_offset) / l->sectors_per_cluster;

        if(clusters > 0xFFFFFFF5) clusters = 0xFFFFFFF5;

        l->clusters = (uint32_t)clusters;

        uint32_t needed = (uint32_t)(((uint64_t)l->clusters + 2) * 4 + l->bytes_per_sector - 1) / l->bytes_per_sector;

        if(needed <= l->fat_length) break;

        l->fat_length = needed;
    }

    l->bitmap_clusters = (uint32_t)align((l->clusters + 7) / 8, l->cluster_size) / l->cluster_size;
    l->upcase_clusters = (uint32_t)align(fs_exfat_upcase_units * 2, l->cluster_size) / l->cluster_size;
    l->root_cluster    = 2 + l->bitmap_clusters + l->upcase_clusters;

    return l->clusters > l->bitmap_clusters + l->upcase_clusters + 1;
}

/** Writes zeros over a range of sectors. */
static bool zero_sectors(const fs_device *device, uint8_t *zeros, uint32_t chunk, uint64_t from, uint64_t to)
{
    while(from < to)
    {
        uint32_t count = to - from < chunk ? (uint32_t)(to - from) : chunk;

        if(!device->write(device->context, from, count, zeros)) return false;

        from += count;
    }

    return true;
}

static bool write_sector(const fs_device *device, uint64_t sector, const uint8_t *data)
{ return device->write(device->context, sector, 1, data); }

static uint64_t cluster_sector(const layout *l, uint32_t cluster)
{ return l->heap_offset + (uint64_t)(cluster - 2) * l->sectors_per_cluster; }

/** The main boot region, written at @p start: the boot sector, eight extended boot sectors, two more and the checksum.
 */
static bool write_boot_region(const fs_device *device, const layout *l, const fs_exfat_format_options *o,
                              uint32_t serial, uint32_t percent, uint8_t *region, uint64_t start)
{
    uint32_t bps = l->bytes_per_sector;

    base_memset(region, 0, 12 * bps);

    uint8_t *boot = region;

    boot[0] = 0xEB;
    boot[1] = 0x76;
    boot[2] = 0x90;
    base_memcpy(boot + 3, "EXFAT   ", 8);
    put64(boot + 64, o->hidden);
    put64(boot + 72, l->total);
    put32(boot + 80, l->fat_offset);
    put32(boot + 84, l->fat_length);
    put32(boot + 88, l->heap_offset);
    put32(boot + 92, l->clusters);
    put32(boot + 96, l->root_cluster);
    put32(boot + 100, serial);
    put16(boot + 104, 0x0100);  // Revision 1.00.
    boot[108] = (uint8_t)shift_of(bps);
    boot[109] = (uint8_t)shift_of(l->sectors_per_cluster);
    boot[110] = 1;
    boot[111] = 0x80;
    boot[112] = (uint8_t)percent;
    fs_boot_program(boot + 120, 120);
    boot[510] = 0x55;
    boot[511] = 0xAA;

    // The extended boot sectors end with their signature.
    for(uint32_t s = 1; s <= 8; s++) put32(region + (s + 1) * bps - 4, 0xAA550000);

    uint32_t checksum = 0;

    for(uint32_t i = 0; i < 11 * bps; i++)
        if(i != 106 && i != 107 && i != 112)
            checksum = ((checksum & 1) ? 0x80000000u : 0) + (checksum >> 1) + region[i];

    for(uint32_t i = 0; i < bps; i += 4) put32(region + 11 * bps + i, checksum);

    return device->write(device->context, start, 12, region);
}

fs_status fs_exfat_format(const fs_device *device, const fs_exfat_format_options *options)
{
    fs_exfat_format_options o;
    layout                  l;

    if(device->read_only) return FS_READ_ONLY;

    if(options)
        o = *options;
    else
        base_memset(&o, 0, sizeof(o));

    if(!plan(device, &o, &l)) return FS_UNSUPPORTED;

    const uint32_t chunk  = 64;
    uint32_t       bps    = l.bytes_per_sector;
    uint8_t       *zeros  = device->allocate((size_t)chunk * bps);
    uint8_t       *region = device->allocate((size_t)12 * bps);
    fs_status      status = FS_OK;

    if(!zeros || !region)
    {
        if(zeros) device->free(zeros);
        if(region) device->free(region);

        return FS_NO_MEMORY;
    }

    base_memset(zeros, 0, (size_t)chunk * bps);

    uint32_t used = l.bitmap_clusters + l.upcase_clusters + 1;

    // Boot regions, FAT and the clusters of the bitmap, the up-case table and the root directory start out empty.
    if(!zero_sectors(device, zeros, chunk, 0, cluster_sector(&l, l.root_cluster + 1))) status = FS_IO_ERROR;

    uint8_t *sector = region;  // A sector of scratch space until the boot regions are written.

    // The FAT: the media entry, an end of chain, then a chain for each of the three.
    for(uint32_t at = 0; status == FS_OK && at < (used + 2) * 4; at += bps)
    {
        base_memset(sector, 0, bps);

        for(uint32_t i = 0; i < bps / 4 && (at / 4 + i) < used + 2; i++)
        {
            uint32_t cluster = at / 4 + i, value;

            if(cluster == 0)
                value = 0xFFFFFFF8;
            else if(cluster == 1)
                value = 0xFFFFFFFF;
            else if(cluster == 1 + l.bitmap_clusters || cluster == 1 + l.bitmap_clusters + l.upcase_clusters ||
                    cluster == l.root_cluster)
                value = 0xFFFFFFFF;
            else
                value = cluster + 1;

            put32(sector + 4 * i, value);
        }

        if(!write_sector(device, l.fat_offset + at / bps, sector)) status = FS_IO_ERROR;
    }

    // The allocation bitmap: the clusters taken so far.
    for(uint32_t bit = 0; status == FS_OK && bit < used; bit += bps * 8)
    {
        base_memset(sector, 0, bps);

        for(uint32_t i = bit; i < used && i < bit + bps * 8; i++) sector[(i - bit) / 8] |= (uint8_t)(1 << (i % 8));

        if(!write_sector(device, cluster_sector(&l, 2) + bit / (bps * 8), sector)) status = FS_IO_ERROR;
    }

    // The up-case table, in little endian.
    for(uint32_t at = 0; status == FS_OK && at < fs_exfat_upcase_units * 2; at += bps)
    {
        base_memset(sector, 0, bps);

        for(uint32_t i = 0; i < bps / 2 && at / 2 + i < fs_exfat_upcase_units; i++)
            put16(sector + 2 * i, fs_exfat_upcase[at / 2 + i]);

        if(!write_sector(device, cluster_sector(&l, 2 + l.bitmap_clusters) + at / bps, sector)) status = FS_IO_ERROR;
    }

    // The root directory: an empty label, the bitmap and the up-case table.
    if(status == FS_OK)
    {
        base_memset(sector, 0, bps);
        sector[0] = 0x83;

        uint8_t *e = sector + ENTRY_SIZE;

        e[0] = 0x81;
        put32(e + 20, 2);
        put64(e + 24, (l.clusters + 7) / 8);

        e += ENTRY_SIZE;
        e[0] = 0x82;
        put32(e + 4, fs_exfat_upcase_checksum);
        put32(e + 20, 2 + l.bitmap_clusters);
        put64(e + 24, fs_exfat_upcase_units * 2);

        if(!write_sector(device, cluster_sector(&l, l.root_cluster), sector)) status = FS_IO_ERROR;
    }

    // The backup boot region, then the main one, so that an interrupted format leaves no volume that looks whole.
    uint32_t serial  = o.serial ? o.serial : fs_serial_from_time(device);
    uint32_t percent = (uint32_t)((uint64_t)used * 100 / l.clusters);

    if(status == FS_OK && (!write_boot_region(device, &l, &o, serial, percent, region, 12) ||
                           !write_boot_region(device, &l, &o, serial, percent, region, 0)))
        status = FS_IO_ERROR;

    device->free(zeros);
    device->free(region);

    if(status != FS_OK || !o.label || !o.label[0]) return status;

    fs_volume *volume;

    if((status = fs_exfat_driver.mount(device, &volume)) != FS_OK) return status;

    status = volume->driver->set_label(volume, o.label);

    if(status == FS_OK) status = volume->driver->flush(volume);

    fs_exfat_driver.unmount(volume);

    return status;
}