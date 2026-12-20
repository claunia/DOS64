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
 * @file write.c
 * @brief Writing MBR and GPT partition tables.
 */

#include <base/crc32.h>
#include <base/string.h>

#include <part/part.h>
#include <part/security.h>

#define MAX_SECTOR_SIZE 4096

static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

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

static bool is_extended(uint8_t type)
{ return type == PART_TYPE_EXTENDED_CHS || type == PART_TYPE_EXTENDED_LBA || type == PART_TYPE_EXTENDED_LNX; }

static bool fits(uint64_t disk_sectors, uint64_t first, uint64_t sectors)
{ return sectors && first < disk_sectors && sectors <= disk_sectors - first; }

// ----- MBR

part_status part_mbr_read(part_read read, void *context, uint32_t sector_size, uint64_t disk_sectors, part_mbr *mbr,
                          part_scheme *scheme)
{
    uint8_t sector[MAX_SECTOR_SIZE];

    base_memset(mbr, 0, sizeof(*mbr));
    *scheme = PART_SCHEME_NONE;

    if(sector_size < 512 || sector_size > MAX_SECTOR_SIZE || (sector_size & (sector_size - 1)))
        return PART_BAD_SECTOR_SIZE;

    if(!read(context, 0, 1, sector)) return PART_IO_ERROR;

    if(sector[510] != 0x55 || sector[511] != 0xAA) return PART_OK;

    // The same test part_scan() makes: boot flags, and entries inside the disk.
    for(int i = 0; i < 4; i++)
    {
        const uint8_t *e = sector + 446 + i * 16;

        if(e[0] != 0x00 && e[0] != 0x80) return PART_OK;
        if(e[4] == PART_TYPE_GPT)
        {
            *scheme = PART_SCHEME_GPT;
            return PART_OK;
        }
        if(e[4] && (!get32(e + 8) || !fits(disk_sectors, get32(e + 8), get32(e + 12)))) return PART_OK;
    }

    *scheme        = PART_SCHEME_MBR;
    mbr->signature = get32(sector + 440);

    uint64_t extended_first = 0, extended_sectors = 0;

    for(int i = 0; i < 4; i++)
    {
        const uint8_t *e = sector + 446 + i * 16;

        if(!e[4]) continue;

        mbr->primary[i] = (part_mbr_slot){get32(e + 8), get32(e + 12), e[4], e[0] == 0x80, 0};

        if(is_extended(e[4]) && !extended_sectors)
        {
            extended_first   = get32(e + 8);
            extended_sectors = get32(e + 12);
        }
    }

    // The chain of extended boot records, each moving forward inside the extended partition.
    for(uint64_t ebr = extended_first; extended_sectors && mbr->logical_count < PART_MAX_LOGICAL;)
    {
        if(!read(context, ebr, 1, sector)) return PART_IO_ERROR;

        if(sector[510] != 0x55 || sector[511] != 0xAA) break;

        const uint8_t *logical = sector + 446, *next = sector + 462;
        uint64_t       first = ebr + get32(logical + 8), count = get32(logical + 12);

        if(logical[4] && first > ebr && first + count <= extended_first + extended_sectors)
            mbr->logical[mbr->logical_count++] = (part_mbr_slot){first, count, logical[4], logical[0] == 0x80, ebr};

        uint64_t following = extended_first + get32(next + 8);

        if(!is_extended(next[4]) || !get32(next + 8) || following <= ebr ||
           following >= extended_first + extended_sectors)
            break;

        ebr = following;
    }

    return PART_OK;
}

/** Writes CHS values for @p lba, as 255 heads and 63 sectors give them, or the largest when past them. */
static void put_chs(uint8_t *p, uint64_t lba)
{
    uint64_t cylinder = lba / (255 * 63), head = lba / 63 % 255, sector = lba % 63 + 1;

    if(cylinder > 1023)
    {
        cylinder = 1023;
        head     = 254;
        sector   = 63;
    }

    p[0] = (uint8_t)head;
    p[1] = (uint8_t)(sector | (cylinder >> 8) << 6);
    p[2] = (uint8_t)cylinder;
}

/** Writes one 16-byte entry of @p sectors sectors starting @p offset sectors after @p base. */
static void put_entry(uint8_t *e, const part_mbr_slot *slot, uint64_t base, uint64_t first, uint64_t sectors)
{
    base_memset(e, 0, 16);

    if(!sectors) return;

    e[0] = slot->active ? 0x80 : 0x00;
    put_chs(e + 1, first);
    e[4] = slot->type;
    put_chs(e + 5, first + sectors - 1);
    put32(e + 8, (uint32_t)(first - base));
    put32(e + 12, (uint32_t)sectors);
}

part_status part_mbr_write(part_read read, part_write write, void *context, uint32_t sector_size, uint64_t disk_sectors,
                           const part_mbr *mbr)
{
    uint8_t     sector[MAX_SECTOR_SIZE];
    part_mbr    old;
    part_scheme scheme;

    if(sector_size < 512 || sector_size > MAX_SECTOR_SIZE || (sector_size & (sector_size - 1)))
        return PART_BAD_SECTOR_SIZE;

    part_status status = part_mbr_read(read, context, sector_size, disk_sectors, &old, &scheme);

    if(status != PART_OK) return status;

    // Sector 0 keeps its boot code when it held a table; else INT 18h, "boot from the next device".
    if(scheme == PART_SCHEME_MBR)
    {
        if(!read(context, 0, 1, sector)) return PART_IO_ERROR;
    }
    else
    {
        base_memset(sector, 0, sector_size);
        sector[0] = 0xCD;
        sector[1] = 0x18;
    }

    // DR-DOS's system security keeps the Master Key's hash where the signature would be: a secured disk keeps it
    // (D241).
    uint8_t  keys[8];
    uint32_t master;
    bool     secured = scheme == PART_SCHEME_MBR && part_security_master(sector, &master);

    if(secured) base_memcpy(keys, sector + PART_SECURITY_MBR, sizeof(keys));

    base_memset(sector + 440, 0, 512 - 440);
    put32(sector + 440, mbr->signature);

    if(secured) base_memcpy(sector + PART_SECURITY_MBR, keys, sizeof(keys));

    const part_mbr_slot *extended = NULL;

    for(int i = 0; i < 4; i++)
    {
        const part_mbr_slot *slot = &mbr->primary[i];

        put_entry(sector + 446 + i * 16, slot, 0, slot->first, slot->sectors);

        if(slot->sectors && is_extended(slot->type) && !extended) extended = slot;
    }

    sector[510] = 0x55;
    sector[511] = 0xAA;

    if(!write(context, 0, 1, sector)) return PART_IO_ERROR;

    if(!extended) return PART_OK;

    // One extended boot record before each logical partition, each pointing to the next; or one that is empty.
    uint32_t count = mbr->logical_count < PART_MAX_LOGICAL ? mbr->logical_count : PART_MAX_LOGICAL;

    for(uint32_t i = 0; i < count || (!count && !i); i++)
    {
        uint64_t ebr = count ? mbr->logical[i].ebr : extended->first;

        base_memset(sector, 0, sector_size);

        if(count)
        {
            const part_mbr_slot *logical = &mbr->logical[i];

            put_entry(sector + 446, logical, ebr, logical->first, logical->sectors);

            if(i + 1 < count)
            {
                // The next record, as a container from its record to the end of its partition.
                const part_mbr_slot *next      = &mbr->logical[i + 1];
                part_mbr_slot        container = {.type = PART_TYPE_EXTENDED_CHS};

                put_entry(sector + 462, &container, extended->first, next->ebr,
                          next->first + next->sectors - next->ebr);
            }
        }

        sector[510] = 0x55;
        sector[511] = 0xAA;

        if(!write(context, ebr, 1, sector)) return PART_IO_ERROR;
    }

    return PART_OK;
}

// ----- GPT

static uint64_t entry_sectors(uint32_t sector_size) { return (PART_GPT_ENTRIES * 128 + sector_size - 1) / sector_size; }

void part_gpt_usable(uint32_t sector_size, uint64_t disk_sectors, uint64_t *first, uint64_t *last)
{
    *first = 2 + entry_sectors(sector_size);
    *last  = disk_sectors > *first + entry_sectors(sector_size) + 1 ? disk_sectors - 2 - entry_sectors(sector_size) : 0;
}

/** Writes one header: at @p lba, with its entries at @p entries_lba and the other header at @p alternate. */
static bool write_header(part_write write, void *context, uint32_t sector_size, uint64_t disk_sectors, uint64_t lba,
                         uint64_t alternate, uint64_t entries_lba, const uint8_t guid[16], uint32_t entries_crc,
                         uint8_t *sector)
{
    uint64_t first, last;

    part_gpt_usable(sector_size, disk_sectors, &first, &last);
    base_memset(sector, 0, sector_size);
    base_memcpy(sector, "EFI PART", 8);
    put32(sector + 8, 0x00010000);  // Revision 1.0
    put32(sector + 12, 92);
    put64(sector + 24, lba);
    put64(sector + 32, alternate);
    put64(sector + 40, first);
    put64(sector + 48, last);
    base_memcpy(sector + 56, guid, 16);
    put64(sector + 72, entries_lba);
    put32(sector + 80, PART_GPT_ENTRIES);
    put32(sector + 84, 128);
    put32(sector + 88, entries_crc);
    put32(sector + 16, base_crc32(0, sector, 92));

    return write(context, lba, 1, sector);
}

part_status part_gpt_write(part_write write, void *context, uint32_t sector_size, uint64_t disk_sectors,
                           const uint8_t disk_guid[16], const part_entry *entries, uint32_t count,
                           uint32_t security_master)
{
    static uint8_t array[PART_GPT_ENTRIES * 128];
    uint8_t        sector[MAX_SECTOR_SIZE];

    if(sector_size < 512 || sector_size > MAX_SECTOR_SIZE || (sector_size & (sector_size - 1)))
        return PART_BAD_SECTOR_SIZE;

    uint64_t array_sectors = entry_sectors(sector_size);

    if(disk_sectors < 3 + 2 * array_sectors + 1) return PART_IO_ERROR;

    base_memset(array, 0, sizeof(array));

    for(uint32_t i = 0; i < count; i++)
    {
        const part_entry *p = &entries[i];

        if(!p->number || p->number > PART_GPT_ENTRIES || !p->sectors) continue;

        uint8_t *e = array + (p->number - 1) * 128;

        base_memcpy(e, p->type_guid, 16);
        base_memcpy(e + 16, p->unique_guid, 16);
        put64(e + 32, p->first);
        put64(e + 40, p->first + p->sectors - 1);
        put64(e + 48, p->attributes);

        for(int c = 0; c < 36; c++) put16(e + 56 + c * 2, p->name[c]);
    }

    uint32_t crc = base_crc32(0, array, sizeof(array));

    // The protective MBR: one partition of type 0xEE over the whole disk, as far as 32 bits reach.
    base_memset(sector, 0, sector_size);

    uint64_t covered = disk_sectors - 1 > 0xFFFFFFFF ? 0xFFFFFFFF : disk_sectors - 1;

    sector[446 + 2] = 0x02;  // CHS of sector 1
    sector[446 + 4] = PART_TYPE_GPT;
    put_chs(sector + 446 + 5, covered);
    put32(sector + 446 + 8, 1);
    put32(sector + 446 + 12, (uint32_t)covered);
    sector[510] = 0x55;
    sector[511] = 0xAA;

    // A secured disk keeps its Master Key where an MBR disk keeps it (D241).
    if(security_master) part_security_set_master(sector, security_master);

    if(!write(context, 0, 1, sector)) return PART_IO_ERROR;

    // The entries, then the headers: the primary after sector 0, the backup in the last sector.
    uint64_t last = disk_sectors - 1, backup_entries = last - array_sectors;

    for(uint64_t i = 0; i < array_sectors; i++)
    {
        const uint8_t *from = array + i * sector_size;

        if(!write(context, 2 + i, 1, from) || !write(context, backup_entries + i, 1, from)) return PART_IO_ERROR;
    }

    if(!write_header(write, context, sector_size, disk_sectors, 1, last, 2, disk_guid, crc, sector) ||
       !write_header(write, context, sector_size, disk_sectors, last, 1, backup_entries, disk_guid, crc, sector))
        return PART_IO_ERROR;

    return PART_OK;
}