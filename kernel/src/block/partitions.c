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
 * @file partitions.c
 * @brief Finding the partitions of each disk.
 */

#include <base/string.h>
#include <part/part.h>
#include <part/security.h>

#include "block/bcache.h"
#include "block/block.h"
#include "core/log.h"
#include "mm/kheap.h"

#define MAX_PARTITIONS 64

static bool read_sectors(void *context, uint64_t sector, uint32_t count, void *buffer)
{ return bcache_read(context, sector, count, buffer) == BLOCK_OK; }

/** True when sector 0 starts like a FAT or exFAT boot sector: a jump instruction and the boot signature. */
static bool boot_sector_at_start(block_device *disk)
{
    uint8_t *sector = kmalloc(disk->sector_size);
    bool     found  = false;

    if(sector && bcache_read(disk, 0, 1, sector) == BLOCK_OK)
        found = (sector[0] == 0xEB || sector[0] == 0xE9) && sector[510] == 0x55 && sector[511] == 0xAA;

    kfree(sector);

    return found;
}

/**
 * True when a UDF volume covers the disk, as macOS and mkudffs format a whole one: a Volume Recognition Sequence from
 * byte 32768 with an NSR descriptor after a BEA01 one, every 2048 bytes or every sector where sectors are larger. Its
 * sector 0 is empty, or holds mkudffs's MBR of one partition from sector 0, which is no partition table.
 */
static bool udf_at_start(block_device *disk)
{
    uint32_t step  = disk->sector_size > 2048 ? disk->sector_size : 2048;
    uint32_t count = 16 * step / disk->sector_size;
    uint8_t *vrs   = disk->sector_size && disk->sector_size <= 4096 ? kmalloc(16 * step) : NULL;
    bool     found = false, extended = false;

    if(vrs && 32768 / disk->sector_size + count <= disk->sectors &&
       bcache_read(disk, 32768 / disk->sector_size, count, vrs) == BLOCK_OK)
        for(uint32_t i = 0; i < 16 && !found; i++)
        {
            const uint8_t *d = vrs + i * step;

            if(!base_memcmp(d + 1, "BEA01", 5))
                extended = true;
            else if(extended && (!base_memcmp(d + 1, "NSR02", 5) || !base_memcmp(d + 1, "NSR03", 5)))
                found = true;
            else if(!base_memcmp(d + 1, "TEA01", 5))
                extended = false;
        }

    kfree(vrs);

    return found;
}

/** True when a btrfs volume covers the disk, as `mkfs.btrfs /dev/sdb` makes one: its superblock at byte 65536. */
static bool btrfs_at_start(block_device *disk)
{
    uint32_t size  = disk->sector_size > 4096 ? disk->sector_size : 4096;
    uint8_t *super = disk->sector_size && disk->sector_size <= 4096 ? kmalloc(size) : NULL;
    bool     found = false;

    if(super && (65536 + size) / disk->sector_size <= disk->sectors &&
       bcache_read(disk, 65536 / disk->sector_size, size / disk->sector_size, super) == BLOCK_OK)
        found = !base_memcmp(super + 0x40, "_BHRfS_M", 8);

    kfree(super);

    return found;
}

void block_scan_partitions(block_device *disk)
{
    part_table  table;
    part_entry *entries = kmalloc(sizeof(part_entry) * MAX_PARTITIONS);

    if(!entries) return;

    part_status status =
        part_scan(read_sectors, disk, disk->sector_size, disk->sectors, &table, entries, MAX_PARTITIONS);

    disk->scheme          = (uint8_t)table.scheme;
    disk->mbr_signature   = table.mbr_signature;
    disk->security_master = 0;

    // DR-DOS's system security keeps the Master Key's hash in the MBR, or the GPT's protective MBR (D241).
    uint8_t *mbr = table.scheme != PART_SCHEME_NONE ? kmalloc(disk->sector_size) : NULL;

    if(mbr && bcache_read(disk, 0, 1, mbr) == BLOCK_OK && !part_security_master(mbr, &disk->security_master))
        disk->security_master = 0;

    kfree(mbr);
    base_memcpy(disk->disk_guid, table.disk_guid, 16);

    if(status != PART_OK && status != PART_TOO_MANY)
        klog("block", "%s: partition table unreadable (%u)", disk->name, status);

    if(table.scheme == PART_SCHEME_NONE)
    {
        disk->whole_volume = boot_sector_at_start(disk) || udf_at_start(disk) || btrfs_at_start(disk);
        klog("block", "%s: no partition table%s", disk->name, disk->whole_volume ? ", one volume" : "");
    }
    else
        klog("block", "%s: %s, %u partitions%s", disk->name, table.scheme == PART_SCHEME_GPT ? "GPT" : "MBR",
             table.count, table.gpt_from_backup ? ", from the backup table" : "");

    for(uint32_t i = 0; i < table.count; i++)
    {
        const part_entry *e = &entries[i];
        block_device     *p = block_add_partition(disk, e->number, e->first, e->sectors);

        if(!p) continue;

        p->partition_type    = e->type;
        p->partition_logical = e->logical;
        p->partition_active  = e->active;
        base_memcpy(p->partition_guid, e->type_guid, 16);
        base_memcpy(p->partition_unique, e->unique_guid, 16);

        klog("block", "%s: type %02x%s, sectors %llu to %llu (%llu MiB)", p->name, e->type,
             e->logical ? ", logical" : "", (unsigned long long)e->first,
             (unsigned long long)(e->first + e->sectors - 1),
             (unsigned long long)(e->sectors * disk->sector_size >> 20));
    }

    kfree(entries);
}