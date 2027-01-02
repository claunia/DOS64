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
 * @file fat_format.c
 * @brief Formatting FAT12, FAT16 and FAT32 volumes.
 *
 * The layout follows the FAT specification: the cluster size comes from the volume size, the FATs are sized to cover
 * every cluster, and the cluster count decides the FAT type, as it does when mounting. Floppies of standard sizes
 * get
 * the layout DOS gave them. The boot sector carries a short program telling BIOS machines that the disk does not
 * boot.
 */

#include <base/string.h>

#include <fs/format.h>

#include "format_common.h"

/** The layout DOS gives floppies of standard sizes. */
typedef struct
{
    uint32_t sectors;
    uint8_t  sectors_per_cluster;
    uint16_t root_entries;
    uint8_t  media;
    uint8_t  sectors_per_track;
    uint8_t  heads;
} floppy_layout;

static const floppy_layout floppies[] = {
    { 320, 1,  64, 0xFE,  8, 1}, // 160 KiB
    { 360, 1,  64, 0xFC,  9, 1}, // 180 KiB
    { 640, 2, 112, 0xFF,  8, 2}, // 320 KiB
    { 720, 2, 112, 0xFD,  9, 2}, // 360 KiB
    {1440, 2, 112, 0xF9,  9, 2}, // 720 KiB
    {2400, 1, 224, 0xF9, 15, 2}, // 1.2 MiB
    {2880, 1, 224, 0xF0, 18, 2}, // 1.44 MiB
    {3360, 4,  16, 0xF0, 21, 2}, // 1.68 MiB DMF
    {5760, 2, 240, 0xF0, 36, 2}, // 2.88 MiB
};

/** Cluster sizes by volume size, from the FAT specification: the first row whose limit the volume does not pass. */
typedef struct
{
    uint64_t up_to;  ///< Volume size in bytes.
    uint32_t cluster_size;
} cluster_row;

static const cluster_row fat16_clusters[] = {
    { 16ull << 20,  1024},
    {128ull << 20,  2048},
    {256ull << 20,  4096},
    {512ull << 20,  8192},
    {  1ull << 30, 16384},
    {  2ull << 30, 32768},
    {  UINT64_MAX, 65536},
};

static const cluster_row fat32_clusters[] = {
    {260ull << 20,   512},
    {  8ull << 30,  4096},
    { 16ull << 30,  8192},
    { 32ull << 30, 16384},
    {  UINT64_MAX, 32768},
};

static uint32_t cluster_size_for(const cluster_row *rows, uint64_t bytes)
{
    while(bytes > rows->up_to) rows++;

    return rows->cluster_size;
}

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

/** The layout being written, in sectors of the device. */
typedef struct
{
    uint32_t type;
    uint32_t bytes_per_sector;
    uint32_t sectors_per_cluster;
    uint32_t reserved;
    uint32_t fats;
    uint32_t fat_sectors;
    uint32_t fat_minimum;  ///< Sectors a FAT has at least, when the options ask for more than the volume needs.
    uint32_t root_entries;
    uint32_t root_sectors;
    uint32_t clusters;
    uint64_t total;
} layout;

/** Sizes the FATs for a cluster size and returns the resulting cluster count. */
static uint32_t fit(layout *l)
{
    uint32_t bits = l->type == 12 ? 12 : l->type == 16 ? 16 : 32;

    l->root_sectors = (l->root_entries * 32 + l->bytes_per_sector - 1) / l->bytes_per_sector;
    l->fat_sectors  = l->fat_minimum ? l->fat_minimum : 1;

    for(;;)
    {
        uint64_t metadata = l->reserved + (uint64_t)l->fats * l->fat_sectors + l->root_sectors;

        if(metadata >= l->total) return 0;

        uint64_t clusters = (l->total - metadata) / l->sectors_per_cluster;

        if(clusters > 0x0FFFFFF5) clusters = 0x0FFFFFF5;

        uint64_t needed = ((clusters + 2) * bits / 8 + l->bytes_per_sector - 1) / l->bytes_per_sector;

        if(needed <= l->fat_sectors)
        {
            l->clusters = (uint32_t)clusters;
            return l->clusters;
        }

        l->fat_sectors = (uint32_t)needed;
    }
}

/** The type the cluster count makes, as the driver decides when mounting. */
static uint32_t type_of(uint32_t clusters) { return clusters < 4085 ? 12 : clusters < 65525 ? 16 : 32; }

static void fill_boot_sector(uint8_t *boot, const layout *l, const fs_fat_format_options *o, uint32_t serial)
{
    uint32_t code = l->type == 32 ? 90 : 62, extended = l->type == 32 ? 64 : 36;

    base_memset(boot, 0, l->bytes_per_sector);
    boot[0] = 0xEB;
    boot[1] = (uint8_t)(code - 2);
    boot[2] = 0x90;
    base_memcpy(boot + 3, "DOS64   ", 8);
    put16(boot + 11, l->bytes_per_sector);
    boot[13] = (uint8_t)l->sectors_per_cluster;
    put16(boot + 14, l->reserved);
    boot[16] = (uint8_t)l->fats;
    put16(boot + 17, l->root_entries);

    if(l->total < 0x10000 && l->type != 32)
        put16(boot + 19, (uint32_t)l->total);
    else
        put32(boot + 32, (uint32_t)l->total);

    boot[21] = o->media;
    put16(boot + 24, o->sectors_per_track);
    put16(boot + 26, o->heads);
    put32(boot + 28, (uint32_t)o->hidden);

    if(l->type == 32)
    {
        put32(boot + 36, l->fat_sectors);
        put32(boot + 44, 2);  // Root directory cluster.
        put16(boot + 48, 1);  // FSInfo sector.
        put16(boot + 50, 6);  // Backup boot sector.
    }
    else
        put16(boot + 22, l->fat_sectors);

    boot[extended]     = o->drive;
    boot[extended + 2] = 0x29;
    put32(boot + extended + 3, serial);
    base_memcpy(boot + extended + 7, "NO NAME    ", 11);
    base_memcpy(boot + extended + 18, l->type == 12 ? "FAT12   " : l->type == 16 ? "FAT16   " : "FAT32   ", 8);

    fs_boot_program(boot + code, code);
    boot[510] = 0x55;
    boot[511] = 0xAA;
}

static void fill_fsinfo(uint8_t *sector, const layout *l)
{
    base_memset(sector, 0, l->bytes_per_sector);
    put32(sector, 0x41615252);
    put32(sector + 484, 0x61417272);
    put32(sector + 488, l->clusters - 1);  // The root directory has cluster 2.
    put32(sector + 492, 3);
    put32(sector + 508, 0xAA550000);
}

/** Chooses the layout. Returns false when the options cannot work on this device. */
static bool plan(const fs_device *device, fs_fat_format_options *o, layout *l)
{
    base_memset(l, 0, sizeof(*l));
    l->bytes_per_sector = device->sector_size;
    l->total            = device->sectors;
    l->fats             = o->fats ? o->fats : 2;
    l->fat_minimum      = o->type == 32 ? 0 : o->fat_sectors;

    if(l->bytes_per_sector < 512 || l->bytes_per_sector > 4096 || (l->bytes_per_sector & (l->bytes_per_sector - 1)))
        return false;

    if(l->total > UINT32_MAX || l->fats > 4) return false;

    uint64_t bytes = l->total * l->bytes_per_sector;

    const floppy_layout *floppy = NULL;

    for(size_t i = 0; i < sizeof(floppies) / sizeof(floppies[0]) && l->bytes_per_sector == 512; i++)
        if(floppies[i].sectors == l->total) floppy = &floppies[i];

    if(floppy && (o->type == 0 || o->type == 12))
    {
        o->type = 12;

        if(!o->cluster_size) o->cluster_size = floppy->sectors_per_cluster * 512u;
        if(!o->root_entries) o->root_entries = floppy->root_entries;
        if(!o->media) o->media = floppy->media;
        if(!o->sectors_per_track) o->sectors_per_track = floppy->sectors_per_track;
        if(!o->heads) o->heads = floppy->heads;
    }

    if(!o->type) o->type = bytes < (16ull << 20) ? 12 : bytes < (512ull << 20) ? 16 : 32;

    if(o->type != 12 && o->type != 16 && o->type != 32) return false;

    l->type     = o->type;
    l->reserved = l->type == 32 ? 32 : 1;

    if(l->type != 32)
    {
        l->root_entries = o->root_entries ? o->root_entries : 512;
        // Whole sectors of entries.
        l->root_entries =
            (l->root_entries * 32 + l->bytes_per_sector - 1) / l->bytes_per_sector * l->bytes_per_sector / 32;
    }

    if(!o->media) o->media = 0xF8;
    if(!o->drive && !floppy) o->drive = 0x80;
    if(!o->sectors_per_track) o->sectors_per_track = 63;
    if(!o->heads) o->heads = 255;

    uint32_t cluster_size = o->cluster_size;
    bool     chosen       = cluster_size != 0;

    if(!chosen)
    {
        if(l->type == 16)
            cluster_size = cluster_size_for(fat16_clusters, bytes);
        else if(l->type == 32)
            cluster_size = cluster_size_for(fat32_clusters, bytes);
        else
            cluster_size = 512;
    }

    if(!chosen && cluster_size < l->bytes_per_sector) cluster_size = l->bytes_per_sector;

    for(;;)
    {
        if(cluster_size < l->bytes_per_sector || cluster_size > 65536 || (cluster_size & (cluster_size - 1)))
            return false;

        l->sectors_per_cluster = cluster_size / l->bytes_per_sector;

        if(l->sectors_per_cluster > 128) return false;

        uint32_t clusters = fit(l);

        if(!clusters) return false;

        uint32_t made = type_of(clusters);

        if(made == l->type) break;

        // A chosen size stays; otherwise the cluster size moves toward the count the type needs.
        if(chosen) return false;

        if(made > l->type)
            cluster_size *= 2;
        else if(cluster_size > l->bytes_per_sector)
            cluster_size /= 2;
        else
            return false;
    }

    return true;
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

fs_status fs_fat_format(const fs_device *device, const fs_fat_format_options *options)
{
    fs_fat_format_options o;
    layout                l;

    if(device->read_only) return FS_READ_ONLY;

    if(options)
        o = *options;
    else
        base_memset(&o, 0, sizeof(o));

    if(!plan(device, &o, &l)) return FS_UNSUPPORTED;

    const uint32_t chunk  = 64;
    uint8_t       *zeros  = device->allocate((size_t)chunk * l.bytes_per_sector);
    uint8_t       *sector = device->allocate(l.bytes_per_sector);
    fs_status      status = FS_OK;

    if(!zeros || !sector)
    {
        if(zeros) device->free(zeros);
        if(sector) device->free(sector);

        return FS_NO_MEMORY;
    }

    base_memset(zeros, 0, (size_t)chunk * l.bytes_per_sector);

    uint64_t root = l.reserved + (uint64_t)l.fats * l.fat_sectors;
    uint64_t end  = root + (l.type == 32 ? l.sectors_per_cluster : l.root_sectors);

    // Reserved sectors, FATs and the root directory start out empty.
    if(!zero_sectors(device, zeros, chunk, 0, end)) status = FS_IO_ERROR;

    // The first FAT entries: the media byte, then an end of chain; FAT32 also ends the root directory's chain.
    for(uint32_t copy = 0; copy < l.fats && status == FS_OK; copy++)
    {
        base_memset(sector, 0, l.bytes_per_sector);

        if(l.type == 12)
        {
            sector[0] = o.media;
            sector[1] = 0xFF;
            sector[2] = 0xFF;
        }
        else if(l.type == 16)
        {
            put16(sector, 0xFF00u | o.media);
            put16(sector + 2, 0xFFFF);
        }
        else
        {
            put32(sector, 0x0FFFFF00u | o.media);
            put32(sector + 4, 0x0FFFFFFF);
            put32(sector + 8, 0x0FFFFFFF);
        }

        if(!device->write(device->context, l.reserved + (uint64_t)copy * l.fat_sectors, 1, sector))
            status = FS_IO_ERROR;
    }

    if(l.type == 32 && status == FS_OK)
    {
        fill_fsinfo(sector, &l);

        if(!device->write(device->context, 1, 1, sector) || !device->write(device->context, 7, 1, sector))
            status = FS_IO_ERROR;
    }

    // The boot sector goes last, so that an interrupted format leaves no volume that looks whole.
    if(status == FS_OK)
    {
        fill_boot_sector(sector, &l, &o, o.serial ? o.serial : fs_serial_from_time(device));

        if(!device->write(device->context, 0, 1, sector) ||
           (l.type == 32 && !device->write(device->context, 6, 1, sector)))
            status = FS_IO_ERROR;
    }

    device->free(zeros);
    device->free(sector);

    if(status != FS_OK || !o.label || !o.label[0]) return status;

    // The label goes through the driver, which checks it and writes both of its copies.
    fs_volume *volume;

    if((status = fs_fat_driver.mount(device, &volume)) != FS_OK) return status;

    status = volume->driver->set_label(volume, o.label);
    fs_fat_driver.unmount(volume);

    return status;
}

/** Reads a little-endian value of @p bytes bytes. */
static uint32_t get_le(const uint8_t *p, uint32_t bytes)
{
    uint32_t v = 0;

    while(bytes--) v = v << 8 | p[bytes];

    return v;
}

/** Changes @p bits bits of the FAT entry at bit @p bit of the FAT starting at sector @p fat, in place on the device. */
static bool set_entry(const fs_device *device, uint8_t *two, uint64_t fat, uint64_t bit, uint32_t bits, uint32_t value)
{
    uint32_t size   = device->sector_size;
    uint64_t byte   = bit / 8;
    uint64_t sector = fat + byte / size;
    uint32_t at     = (uint32_t)(byte % size);
    uint32_t shift  = (uint32_t)(bit % 8);
    uint32_t span   = (shift + bits + 7) / 8;
    bool     both   = at + span > size;

    // An entry of FAT12 may straddle two sectors.
    if(!device->read(device->context, sector, both ? 2 : 1, two)) return false;

    uint64_t old  = get_le(two + at, span);
    uint64_t mask = ((1ull << bits) - 1) << shift;

    old = (old & ~mask) | ((uint64_t)value << shift & mask);

    for(uint32_t i = 0; i < span; i++) two[at + i] = (uint8_t)(old >> (8 * i));

    return device->write(device->context, sector, both ? 2 : 1, two);
}

fs_status fs_fat_mark_bad(const fs_device *device, const uint64_t *sectors, size_t count, uint32_t *marked)
{
    *marked = 0;

    uint8_t *two = device->allocate((size_t)device->sector_size * 2);

    if(!two) return FS_NO_MEMORY;

    fs_status status = FS_OK;

    if(!device->read(device->context, 0, 1, two)) status = FS_IO_ERROR;

    uint32_t bps = get_le(two + 11, 2), spc = two[13], reserved = get_le(two + 14, 2), fats = two[16];
    uint32_t root = get_le(two + 17, 2), fat_size = get_le(two + 22, 2), fsinfo = fat_size ? 0 : get_le(two + 48, 2);
    uint64_t total = get_le(two + 19, 2);

    if(!total) total = get_le(two + 32, 4);
    if(!fat_size) fat_size = get_le(two + 36, 4);

    if(status == FS_OK && (bps != device->sector_size || !spc || !fats || !fat_size)) status = FS_NOT_FS;

    uint64_t data     = reserved + (uint64_t)fats * fat_size + ((uint64_t)root * 32 + bps - 1) / bps;
    uint64_t clusters = status == FS_OK && total > data ? (total - data) / spc : 0;
    uint32_t bits     = clusters < 4085 ? 12 : clusters < 65525 ? 16 : 32;
    uint32_t bad      = bits == 12 ? 0xFF7 : bits == 16 ? 0xFFF7 : 0x0FFFFFF7;

    for(size_t i = 0; i < count && status == FS_OK; i++)
    {
        // Nothing stands in for the boot sector, the FATs or the root directory.
        if(sectors[i] < data)
        {
            status = FS_IO_ERROR;
            break;
        }

        uint64_t cluster = 2 + (sectors[i] - data) / spc;

        // Sectors after the last whole cluster belong to none.
        if(cluster >= clusters + 2) continue;

        // A cluster may hold more than one of the sectors: it is counted once.
        bool again = false;

        for(size_t j = 0; j < i && !again; j++) again = sectors[j] >= data && 2 + (sectors[j] - data) / spc == cluster;

        if(again) continue;

        for(uint32_t copy = 0; copy < fats && status == FS_OK; copy++)
            if(!set_entry(device, two, reserved + (uint64_t)copy * fat_size, cluster * (bits == 32 ? 32 : bits),
                          bits == 32 ? 28 : bits, bad))
                status = FS_IO_ERROR;

        if(status == FS_OK) ++*marked;
    }

    // FAT32 keeps a count of free clusters, which the bad ones leave.
    if(status == FS_OK && *marked && bits == 32 && fsinfo && fsinfo < reserved &&
       device->read(device->context, fsinfo, 1, two) && get_le(two, 4) == 0x41615252)
    {
        uint32_t free = get_le(two + 488, 4);

        if(free != 0xFFFFFFFF && free >= *marked) put32(two + 488, free - *marked);

        if(!device->write(device->context, fsinfo, 1, two)) status = FS_IO_ERROR;
    }

    device->free(two);

    return status;
}