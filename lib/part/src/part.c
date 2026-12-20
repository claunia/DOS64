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
 * @file part.c
 * @brief Reading MBR and GPT partition tables.
 */

#include <base/crc32.h>
#include <base/string.h>

#include <part/part.h>
#include <part/security.h>

#define MAX_SECTOR_SIZE 4096
#define MAX_LOGICAL     128  ///< Guards against loops in the extended partition chain.

// GUIDs are stored with their first three fields little endian.
const uint8_t part_guid_efi_system[16] = {0x28, 0x73, 0x2A, 0xC1, 0x1F, 0xF8, 0xD2, 0x11,
                                          0xBA, 0x4B, 0x00, 0xA0, 0xC9, 0x3E, 0xC9, 0x3B};
const uint8_t part_guid_basic_data[16] = {0xA2, 0xA0, 0xD0, 0xEB, 0xE5, 0xB9, 0x33, 0x44,
                                          0x87, 0xC0, 0x68, 0xB6, 0xB7, 0x26, 0x99, 0xC7};

static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static uint64_t get64(const uint8_t *p) { return (uint64_t)get32(p) | (uint64_t)get32(p + 4) << 32; }

bool part_type_is_dos(uint8_t type)
{
    switch(type)
    {
        case 0x01:  // FAT12
        case 0x04:  // FAT16, under 32 MiB
        case 0x06:  // FAT16
        case 0x07:  // exFAT or NTFS
        case 0x0B:  // FAT32
        case 0x0C:  // FAT32, LBA
        case 0x0E:  // FAT16, LBA
        case 0xEF:  // EFI System partition (FAT)
            return true;
        default:
            return false;
    }
}

const char *part_foreign_filesystem(const uint8_t *start, uint32_t size)
{
    // The OEM name of the boot sector, at offset 3.
    static const struct
    {
        const char *oem;
        const char *name;
    } boot_names[] = {
        {"NTFS    ",      "NTFS"},
        {"-FVE-FS-", "BitLocker"}
    };

    if(size >= 11)
        for(uint32_t i = 0; i < sizeof(boot_names) / sizeof(boot_names[0]); i++)
            if(!base_memcmp(start + 3, boot_names[i].oem, 8)) return boot_names[i].name;

    // ReFS: zeros, then "ReFS" at offset 3.
    if(size >= 7 && !base_memcmp(start + 3, "ReFS", 4)) return "ReFS";

    // ext2, ext3 and ext4: the superblock at 1024, its magic EF53h at offset 56.
    if(size >= 1024 + 58 && start[1024 + 56] == 0x53 && start[1024 + 57] == 0xEF) return "ext2/3/4";

    return NULL;
}

/** An extended partition, secured by DR-DOS's system security or not (D241). */
static bool is_extended(uint8_t type)
{
    type = part_type_unsecured(type);

    return type == PART_TYPE_EXTENDED_CHS || type == PART_TYPE_EXTENDED_LBA || type == PART_TYPE_EXTENDED_LNX;
}

typedef struct
{
    part_read   read;
    void       *context;
    uint32_t    sector_size;
    uint64_t    disk_sectors;
    part_table *table;
    part_entry *entries;
    uint32_t    max;
    bool        truncated;
} scan;

static bool fits(const scan *s, uint64_t first, uint64_t sectors)
{ return sectors && first < s->disk_sectors && sectors <= s->disk_sectors - first; }

static void add(scan *s, const part_entry *e)
{
    if(s->table->count == s->max)
    {
        s->truncated = true;
        return;
    }

    s->entries[s->table->count++] = *e;
}

/**
 * True when sector 0 holds a real partition table rather than, say, the boot sector of a disk formatted without one.
 * Boot flags must be 0 or 0x80 and every used entry must fit in the disk.
 */
static bool looks_like_mbr(const scan *s, const uint8_t *sector)
{
    bool any = false;

    for(int i = 0; i < 4; i++)
    {
        const uint8_t *e = sector + 446 + i * 16;

        if(e[0] != 0x00 && e[0] != 0x80) return false;

        if(!e[4]) continue;

        uint64_t first = get32(e + 8), sectors = get32(e + 12);

        if(e[4] != PART_TYPE_GPT && (!first || !fits(s, first, sectors))) return false;

        any = true;
    }

    return any;
}

static part_status scan_extended(scan *s, uint64_t extended_first, uint64_t extended_sectors, uint8_t *sector)
{
    uint64_t ebr    = extended_first;
    uint32_t number = 5;

    for(int guard = 0; guard < MAX_LOGICAL; guard++)
    {
        if(!s->read(s->context, ebr, 1, sector)) return PART_IO_ERROR;

        if(sector[510] != 0x55 || sector[511] != 0xAA) return PART_OK;

        const uint8_t *logical = sector + 446;
        const uint8_t *next    = sector + 462;
        uint64_t       first   = ebr + get32(logical + 8);
        uint64_t       count   = get32(logical + 12);

        // A logical partition must lie inside the extended partition.
        if(logical[4] && first >= extended_first && fits(s, first, count) &&
           first + count <= extended_first + extended_sectors)
        {
            part_entry e = {.first   = first,
                            .sectors = count,
                            .number  = number++,
                            .type    = logical[4],
                            .active  = logical[0] == 0x80,
                            .logical = true};

            add(s, &e);
        }

        if(!is_extended(next[4]) || !get32(next + 8)) return PART_OK;

        uint64_t following = extended_first + get32(next + 8);

        // The chain must move forward inside the extended partition, which also stops loops.
        if(following <= ebr || following >= extended_first + extended_sectors) return PART_OK;

        ebr = following;
    }

    return PART_OK;
}

static part_status scan_mbr(scan *s, uint8_t *sector)
{
    s->table->scheme        = PART_SCHEME_MBR;
    s->table->mbr_signature = get32(sector + 440);

    // Copy the four entries: reading the extended chain reuses the buffer.
    uint8_t entries[64];

    base_memcpy(entries, sector + 446, sizeof(entries));

    for(int i = 0; i < 4; i++)
    {
        const uint8_t *e       = entries + i * 16;
        uint64_t       first   = get32(e + 8);
        uint64_t       sectors = get32(e + 12);

        if(!e[4] || !fits(s, first, sectors)) continue;

        if(is_extended(e[4]))
        {
            part_status status = scan_extended(s, first, sectors, sector);

            if(status != PART_OK) return status;

            continue;
        }

        part_entry p = {
            .first = first, .sectors = sectors, .number = (uint32_t)i + 1, .type = e[4], .active = e[0] == 0x80};

        add(s, &p);
    }

    return PART_OK;
}

static part_status scan_gpt(scan *s, uint8_t *sector);

part_status part_scan(part_read read, void *context, uint32_t sector_size, uint64_t disk_sectors, part_table *table,
                      part_entry *entries, uint32_t max)
{
    uint8_t sector[MAX_SECTOR_SIZE];
    scan    s = {read, context, sector_size, disk_sectors, table, entries, max, false};

    base_memset(table, 0, sizeof(*table));

    if(sector_size < 512 || sector_size > MAX_SECTOR_SIZE || (sector_size & (sector_size - 1)))
        return PART_BAD_SECTOR_SIZE;

    if(disk_sectors < 2) return PART_OK;

    if(!read(context, 0, 1, sector)) return PART_IO_ERROR;

    if(sector[510] != 0x55 || sector[511] != 0xAA || !looks_like_mbr(&s, sector)) return PART_OK;

    for(int i = 0; i < 4; i++)
        if(sector[446 + i * 16 + 4] == PART_TYPE_GPT)
        {
            part_status status = scan_gpt(&s, sector);

            return status == PART_OK && s.truncated ? PART_TOO_MANY : status;
        }

    part_status status = scan_mbr(&s, sector);

    return status == PART_OK && s.truncated ? PART_TOO_MANY : status;
}

/** The fields of a GPT header DOS64 uses. */
typedef struct
{
    uint64_t alternate;
    uint64_t first_usable;
    uint64_t last_usable;
    uint8_t  disk_guid[16];
    uint64_t entries_lba;
    uint32_t entry_count;
    uint32_t entry_size;
    uint32_t entries_crc;
} gpt_header;

#define GPT_MAX_ENTRIES 1024

/** Reads and checks the GPT header at @p lba. */
static part_status read_header(scan *s, uint64_t lba, uint8_t *sector, gpt_header *h, bool *valid)
{
    *valid = false;

    if(lba >= s->disk_sectors) return PART_OK;

    if(!s->read(s->context, lba, 1, sector)) return PART_IO_ERROR;

    if(base_memcmp(sector, "EFI PART", 8)) return PART_OK;

    uint32_t size = get32(sector + 12);
    uint32_t crc  = get32(sector + 16);

    if(size < 92 || size > s->sector_size) return PART_OK;

    // The header CRC covers the header with its own CRC field zeroed.
    uint8_t copy[MAX_SECTOR_SIZE];

    base_memcpy(copy, sector, size);
    base_memset(copy + 16, 0, 4);

    if(base_crc32(0, copy, size) != crc || get64(sector + 24) != lba) return PART_OK;

    h->alternate    = get64(sector + 32);
    h->first_usable = get64(sector + 40);
    h->last_usable  = get64(sector + 48);
    base_memcpy(h->disk_guid, sector + 56, 16);
    h->entries_lba = get64(sector + 72);
    h->entry_count = get32(sector + 80);
    h->entry_size  = get32(sector + 84);
    h->entries_crc = get32(sector + 88);

    uint64_t entry_sectors = ((uint64_t)h->entry_count * h->entry_size + s->sector_size - 1) / s->sector_size;

    *valid = h->first_usable <= h->last_usable && h->last_usable < s->disk_sectors && h->entry_size >= 128 &&
             h->entry_size <= s->sector_size && s->sector_size % h->entry_size == 0 &&
             h->entry_count <= GPT_MAX_ENTRIES && fits(s, h->entries_lba, entry_sectors ? entry_sectors : 1);

    return PART_OK;
}

/**
 * Walks the entry array. With @p collect false, only checks its CRC; with it true, adds the partitions.
 */
static part_status walk_entries(scan *s, const gpt_header *h, uint8_t *sector, bool collect, bool *crc_ok)
{
    uint32_t per_sector = s->sector_size / h->entry_size;
    uint32_t crc        = 0;
    uint32_t index      = 0;

    for(uint64_t lba = h->entries_lba; index < h->entry_count; lba++)
    {
        if(!s->read(s->context, lba, 1, sector)) return PART_IO_ERROR;

        for(uint32_t i = 0; i < per_sector && index < h->entry_count; i++, index++)
        {
            const uint8_t *e = sector + i * h->entry_size;

            crc = base_crc32(crc, e, h->entry_size);

            if(!collect) continue;

            static const uint8_t unused[16] = {0};

            if(!base_memcmp(e, unused, 16)) continue;

            uint64_t first = get64(e + 32), last = get64(e + 40);

            if(first < h->first_usable || last > h->last_usable || first > last) continue;

            part_entry p = {.first      = first,
                            .sectors    = last - first + 1,
                            .number     = index + 1,
                            .type       = PART_TYPE_GPT,
                            .attributes = get64(e + 48)};

            base_memcpy(p.type_guid, e, 16);
            base_memcpy(p.unique_guid, e + 16, 16);

            for(int c = 0; c < 36; c++) p.name[c] = (uint16_t)(e[56 + c * 2] | e[57 + c * 2] << 8);

            add(s, &p);
        }
    }

    *crc_ok = crc == h->entries_crc;

    return PART_OK;
}

/** Tries the header at @p lba: valid header and entries with the right CRC. */
static part_status try_table(scan *s, uint64_t lba, uint8_t *sector, gpt_header *h, bool *usable)
{
    bool        valid  = false;
    bool        crc_ok = false;
    part_status status = read_header(s, lba, sector, h, &valid);

    *usable = false;

    if(status != PART_OK || !valid) return status;

    status = walk_entries(s, h, sector, false, &crc_ok);

    *usable = status == PART_OK && crc_ok;

    return status;
}

static part_status scan_gpt(scan *s, uint8_t *sector)
{
    gpt_header  h;
    bool        usable;
    part_status status = try_table(s, 1, sector, &h, &usable);

    if(status != PART_OK) return status;

    if(!usable)
    {
        // The backup is where the primary header says, or in the last sector when the primary is unreadable.
        status = try_table(s, s->disk_sectors - 1, sector, &h, &usable);

        if(status != PART_OK) return status;

        if(!usable)
        {
            s->table->scheme = PART_SCHEME_GPT;
            return PART_CORRUPT;
        }

        s->table->gpt_from_backup = true;
    }

    s->table->scheme = PART_SCHEME_GPT;
    base_memcpy(s->table->disk_guid, h.disk_guid, 16);

    bool crc_ok;

    return walk_entries(s, &h, sector, true, &crc_ok);
}