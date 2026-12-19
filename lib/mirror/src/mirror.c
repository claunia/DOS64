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
 * @file mirror.c
 * @brief The unformat image's header, tables and MIRORSAV.FIL, and volumes' layouts (D196).
 */

#include <mirror/mirror.h>

#include <base/crc32.h>
#include <base/string.h>

// Magic numbers, compared without their terminating NULs.
static const char image_magic[] = "DOS64 MIRROR.FIL";
static const char save_magic[]  = "DOS64 MIRORSAV  ";

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p) { return (uint32_t)get16(p) | (uint32_t)get16(p + 2) << 16; }

static uint64_t get64(const uint8_t *p) { return (uint64_t)get32(p) | (uint64_t)get32(p + 4) << 32; }

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, (uint16_t)v);
    put16(p + 2, (uint16_t)(v >> 16));
}

static void put64(uint8_t *p, uint64_t v)
{
    put32(p, (uint32_t)v);
    put32(p + 4, (uint32_t)(v >> 32));
}

void mirror_header_write(uint8_t out[MIRROR_HEADER], const mirror_info *info)
{
    base_memset(out, 0, MIRROR_HEADER);
    base_memcpy(out, image_magic, 16);
    put32(out + 16, 1);  // Version.
    put32(out + 20, info->sector_size);
    put64(out + 24, info->volume_sectors);
    put32(out + 32, info->serial);
    out[36] = info->filesystem;
    out[37] = info->by;
    put16(out + 38, info->year);
    out[40] = info->month;
    out[41] = info->day;
    out[42] = info->hour;
    out[43] = info->minute;
    out[44] = info->second;
    base_memcpy(out + 48, info->label, 12);
    out[59] = '\0';
    put32(out + 60, info->range_count);
    put32(out + 64, info->run_count);
    put64(out + 68, info->data_sectors);
    put32(out + 76, info->data_crc);
    put32(out + MIRROR_HEADER - 4, base_crc32(0, out, MIRROR_HEADER - 4));
}

bool mirror_is_header(const uint8_t in[MIRROR_HEADER])
{ return !base_memcmp(in, image_magic, 16) && get32(in + MIRROR_HEADER - 4) == base_crc32(0, in, MIRROR_HEADER - 4); }

bool mirror_header_read(const uint8_t in[MIRROR_HEADER], mirror_info *info)
{
    if(!mirror_is_header(in) || get32(in + 16) != 1) return false;

    base_memset(info, 0, sizeof(*info));
    info->sector_size    = get32(in + 20);
    info->volume_sectors = get64(in + 24);
    info->serial         = get32(in + 32);
    info->filesystem     = in[36];
    info->by             = in[37];
    info->year           = get16(in + 38);
    info->month          = in[40];
    info->day            = in[41];
    info->hour           = in[42];
    info->minute         = in[43];
    info->second         = in[44];
    base_memcpy(info->label, in + 48, 12);
    info->label[11]    = '\0';
    info->range_count  = get32(in + 60);
    info->run_count    = get32(in + 64);
    info->data_sectors = get64(in + 68);
    info->data_crc     = get32(in + 76);

    uint32_t s = info->sector_size;

    return s >= 512 && s <= 4096 && !(s & (s - 1)) && info->range_count && info->range_count <= MIRROR_RANGES_MAX &&
           info->run_count && info->run_count <= MIRROR_RUNS_MAX;
}

uint64_t mirror_table_sectors(uint32_t count, uint32_t sector_size)
{ return ((uint64_t)count * 16 + sector_size - 1) / sector_size; }

uint64_t mirror_data_start(const mirror_info *info)
{
    uint64_t header = (MIRROR_HEADER + info->sector_size - 1) / info->sector_size;

    return header + mirror_table_sectors(info->range_count, info->sector_size) +
           mirror_table_sectors(info->run_count, info->sector_size);
}

uint64_t mirror_image_sectors(const mirror_info *info) { return mirror_data_start(info) + info->data_sectors; }

void mirror_table_write(uint8_t *out, const mirror_range *ranges, uint32_t count, uint32_t sector_size)
{
    base_memset(out, 0, (size_t)(mirror_table_sectors(count, sector_size) * sector_size));

    for(uint32_t i = 0; i < count; i++)
    {
        put64(out + i * 16, ranges[i].sector);
        put64(out + i * 16 + 8, ranges[i].count);
    }
}

void mirror_table_read(const uint8_t *in, mirror_range *ranges, uint32_t count)
{
    for(uint32_t i = 0; i < count; i++) ranges[i] = (mirror_range){get64(in + i * 16), get64(in + i * 16 + 8)};
}

bool mirror_save_write(uint8_t out[MIRROR_HEADER], const mirror_range *runs, uint32_t count)
{
    // The magic, the count, the runs, and the checksum at the end.
    if(24 + (size_t)count * 16 > MIRROR_HEADER - 4) return false;

    base_memset(out, 0, MIRROR_HEADER);
    base_memcpy(out, save_magic, 16);
    put32(out + 16, 1);
    put32(out + 20, count);

    for(uint32_t i = 0; i < count; i++)
    {
        put64(out + 24 + i * 16, runs[i].sector);
        put64(out + 32 + i * 16, runs[i].count);
    }

    put32(out + MIRROR_HEADER - 4, base_crc32(0, out, MIRROR_HEADER - 4));
    return true;
}

bool mirror_save_read(const uint8_t in[MIRROR_HEADER], mirror_range *runs, uint32_t max, uint32_t *count)
{
    if(base_memcmp(in, save_magic, 16) || get32(in + 16) != 1 ||
       get32(in + MIRROR_HEADER - 4) != base_crc32(0, in, MIRROR_HEADER - 4))
        return false;

    *count = get32(in + 20);

    if(!*count || *count > max || 24 + (size_t)*count * 16 > MIRROR_HEADER - 4) return false;

    for(uint32_t i = 0; i < *count; i++) runs[i] = (mirror_range){get64(in + 24 + i * 16), get64(in + 32 + i * 16)};

    return true;
}

bool mirror_layout_read(const uint8_t *boot, size_t length, mirror_layout *layout)
{
    base_memset(layout, 0, sizeof(*layout));

    if(length < 512 || boot[510] != 0x55 || boot[511] != 0xAA) return false;

    // exFAT: its name, its sizes as powers of two, and where its cluster heap starts.
    if(!base_memcmp(boot + 3, "EXFAT   ", 8))
    {
        uint8_t shift = boot[108], cluster_shift = boot[109];

        if(shift < 9 || shift > 12 || cluster_shift > 25 - shift) return false;

        layout->filesystem      = MIRROR_EXFAT;
        layout->sector_size     = 1u << shift;
        layout->sectors         = get64(boot + 72);
        layout->system_sectors  = get32(boot + 88);
        layout->cluster_sectors = 1u << cluster_shift;
        layout->serial          = get32(boot + 100);
        return layout->system_sectors < layout->sectors;
    }

    // FAT: the BPB's sizes, and which FAT the clusters' count makes it.
    uint32_t bytes = get16(boot + 11), per_cluster = boot[13], reserved = get16(boot + 14), fats = boot[16];
    uint32_t root = get16(boot + 17), small = get16(boot + 19), fat_small = get16(boot + 22);
    uint32_t fat   = fat_small ? fat_small : get32(boot + 36);
    uint64_t total = small ? small : get32(boot + 32);

    if(bytes < 512 || bytes > 4096 || (bytes & (bytes - 1)) || !per_cluster || (per_cluster & (per_cluster - 1)) ||
       !reserved || !fats || !fat || !total)
        return false;

    uint64_t root_sectors = ((uint64_t)root * 32 + bytes - 1) / bytes;
    uint64_t system       = reserved + (uint64_t)fats * fat + root_sectors;

    if(system >= total) return false;

    uint64_t clusters = (total - system) / per_cluster;
    bool     fat32    = !fat_small && !root;
    uint32_t extended = fat32 ? 64 : 36;

    layout->filesystem      = fat32 ? MIRROR_FAT32 : clusters < 4085 ? MIRROR_FAT12 : MIRROR_FAT16;
    layout->sector_size     = bytes;
    layout->sectors         = total;
    layout->system_sectors  = system;
    layout->cluster_sectors = per_cluster;

    // The extended boot record's serial number and label, when it has one.
    if(boot[extended + 2] == 0x29)
    {
        layout->serial = get32(boot + extended + 3);
        base_memcpy(layout->label, boot + extended + 7, 11);

        for(int i = 10; i >= 0 && (layout->label[i] == ' ' || !layout->label[i]); i--) layout->label[i] = '\0';
    }

    return true;
}

uint64_t mirror_head_sectors(const mirror_layout *layout, uint32_t clusters)
{
    uint64_t end = layout->system_sectors + (uint64_t)clusters * layout->cluster_sectors;

    return end < layout->sectors ? end : layout->sectors;
}

uint32_t mirror_runs_outside(const mirror_range *runs, size_t count, const mirror_range *avoid, uint32_t avoid_count,
                             mirror_range *out, uint64_t *file_at, uint32_t max, uint64_t *total)
{
    uint64_t file_sector = 0;
    uint32_t found       = 0;

    *total = 0;

    for(size_t i = 0; i < count; file_sector += runs[i].count, i++)
    {
        uint64_t at = runs[i].sector, end = runs[i].sector + runs[i].count;

        while(at < end)
        {
            uint64_t stop   = end;
            bool     inside = false;

            // Within an avoided range: on past it. Otherwise up to the next one that starts before the run's end.
            for(uint32_t a = 0; a < avoid_count; a++)
            {
                uint64_t lo = avoid[a].sector, hi = avoid[a].sector + avoid[a].count;

                if(lo <= at && at < hi)
                {
                    at     = hi < end ? hi : end;
                    inside = true;
                    break;
                }

                if(lo > at && lo < stop) stop = lo;
            }

            if(inside) continue;

            if(found < max)
            {
                out[found]       = (mirror_range){at, stop - at};
                file_at[found++] = file_sector + (at - runs[i].sector);
                *total += stop - at;
            }

            at = stop;
        }
    }

    return found;
}

static const char partn_magic[] = "PARTNSAV";

void mirror_partn_write(uint8_t out[MIRROR_PARTN_RECORD], const mirror_partn *record)
{
    base_memset(out, 0, MIRROR_PARTN_RECORD);
    base_memcpy(out, partn_magic, 8);
    out[8] = record->disk;
    put32(out + 12, record->sector_size);
    put64(out + 16, record->sectors);
    put32(out + 24, record->range_count);

    for(uint32_t i = 0; i < record->range_count && i < 2; i++)
    {
        put64(out + 28 + i * 16, record->ranges[i].sector);
        put64(out + 36 + i * 16, record->ranges[i].count);
    }

    put32(out + 56, record->data_crc);
    put32(out + 60, base_crc32(0, out, 60));
}

bool mirror_partn_read(const uint8_t in[MIRROR_PARTN_RECORD], mirror_partn *record)
{
    if(base_memcmp(in, partn_magic, 8) || get32(in + 60) != base_crc32(0, in, 60)) return false;

    base_memset(record, 0, sizeof(*record));
    record->disk        = in[8];
    record->sector_size = get32(in + 12);
    record->sectors     = get64(in + 16);
    record->range_count = get32(in + 24);

    if(record->range_count > 2) return false;

    for(uint32_t i = 0; i < record->range_count; i++)
        record->ranges[i] = (mirror_range){get64(in + 28 + i * 16), get64(in + 36 + i * 16)};

    record->data_crc = get32(in + 56);
    return true;
}

void mirror_partn_ranges(const uint8_t *sector1, uint32_t sector_size, uint64_t sectors, mirror_partn *record)
{
    record->sector_size = sector_size;
    record->sectors     = sectors;

    // GPT: the protective MBR, the header and 16 KiB of entries, and their backup at the disk's end.
    if(!base_memcmp(sector1, "EFI PART", 8))
    {
        uint64_t gpt = 1 + 1 + (16384 + sector_size - 1) / sector_size;

        record->range_count = 2;
        record->ranges[0]   = (mirror_range){0, gpt};
        record->ranges[1]   = (mirror_range){sectors - (gpt - 1), gpt - 1};
        return;
    }

    record->range_count = 1;
    record->ranges[0]   = (mirror_range){0, 1};
}