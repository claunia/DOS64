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
 * @file layout.c
 * @brief SETUP's partitions: reading a disk's table, its free space, and planning and writing DOS64's partitions.
 */

#include <string.h>

#include "layout.h"

/// MBR partition types SETUP gives: FAT16 and FAT32 with LBA, exFAT, the EFI System partition.
#define TYPE_FAT16 0x0E
#define TYPE_FAT32 0x0C
#define TYPE_EXFAT 0x07
#define TYPE_ESP   0xEF

static uint64_t align_up(uint64_t value, uint64_t unit) { return (value + unit - 1) / unit * unit; }

static uint64_t align_down(uint64_t value, uint64_t unit) { return value / unit * unit; }

/** Sectors in a MiB, on @p disk. */
static uint64_t unit_of(const layout_disk *disk) { return LAYOUT_ALIGN / disk->sector_size; }

static bool is_extended(uint8_t type)
{ return type == PART_TYPE_EXTENDED_CHS || type == PART_TYPE_EXTENDED_LBA || type == PART_TYPE_EXTENDED_LNX; }

bool layout_is_esp(const part_entry *entry)
{ return entry->type == PART_TYPE_GPT ? !memcmp(entry->type_guid, part_guid_efi_system, 16) : entry->type == TYPE_ESP; }

layout_status layout_read(part_read read, void *context, uint32_t sector_size, uint64_t sectors, layout_disk *disk)
{
    part_table table;

    memset(disk, 0, sizeof(*disk));
    disk->sector_size = sector_size;
    disk->sectors     = sectors;

    part_status status = part_scan(read, context, sector_size, sectors, &table, disk->entries, LAYOUT_MAX_PARTITIONS);

    if(status == PART_IO_ERROR || status == PART_BAD_SECTOR_SIZE) return LAYOUT_IO_ERROR;

    if(status == PART_CORRUPT)
    {
        disk->corrupt = true;
        disk->count   = 0;
        return LAYOUT_OK;
    }

    disk->scheme = table.scheme;
    disk->count  = table.count;
    memcpy(disk->disk_guid, table.disk_guid, 16);

    if(disk->scheme == PART_SCHEME_MBR)
    {
        part_scheme scheme;

        if(part_mbr_read(read, context, sector_size, sectors, &disk->mbr, &scheme) != PART_OK) return LAYOUT_IO_ERROR;
    }

    return LAYOUT_OK;
}

/** The sectors partitions may use: after the table, and on MBR disks below 2^32. */
static void usable(const layout_disk *disk, uint64_t *first, uint64_t *end)
{
    if(disk->scheme == PART_SCHEME_GPT)
    {
        uint64_t last;

        part_gpt_usable(disk->sector_size, disk->sectors, first, &last);
        *end = last + 1;
    }
    else
    {
        *first = 1;
        *end   = disk->sectors < 0xFFFFFFFFull ? disk->sectors : 0xFFFFFFFFull;
    }

    *first = align_up(*first, unit_of(disk));
    *end   = align_down(*end, unit_of(disk));
}

/** The used ranges of @p disk, sorted: GPT entries, or MBR primaries with the extended partition whole. */
static uint32_t used_ranges(const layout_disk *disk, layout_region *used, uint32_t max)
{
    uint32_t count = 0;

    if(disk->scheme == PART_SCHEME_GPT)
    {
        for(uint32_t i = 0; i < disk->count && count < max; i++)
            used[count++] = (layout_region){disk->entries[i].first, disk->entries[i].sectors};
    }
    else
        for(int i = 0; i < 4 && count < max; i++)
            if(disk->mbr.primary[i].sectors)
                used[count++] = (layout_region){disk->mbr.primary[i].first, disk->mbr.primary[i].sectors};

    // Insertion sort: there are few.
    for(uint32_t i = 1; i < count; i++)
        for(uint32_t j = i; j > 0 && used[j].first < used[j - 1].first; j--)
        {
            layout_region swap = used[j];

            used[j]     = used[j - 1];
            used[j - 1] = swap;
        }

    return count;
}

uint32_t layout_free(const layout_disk *disk, layout_region *regions, uint32_t max)
{
    if(disk->scheme == PART_SCHEME_NONE || disk->corrupt) return 0;

    layout_region used[LAYOUT_MAX_PARTITIONS];
    uint32_t      count = used_ranges(disk, used, LAYOUT_MAX_PARTITIONS), found = 0;
    uint64_t      first, end, unit = unit_of(disk);

    usable(disk, &first, &end);

    uint64_t at = first;

    for(uint32_t i = 0; i <= count && found < max; i++)
    {
        uint64_t gap_end = i < count ? used[i].first : end;
        uint64_t a = align_up(at, unit), b = align_down(gap_end < end ? gap_end : end, unit);

        if(b > a && b - a >= unit) regions[found++] = (layout_region){a, b - a};

        if(i < count && used[i].first + used[i].sectors > at) at = used[i].first + used[i].sectors;
    }

    return found;
}

void layout_fs_limits(layout_fs fs, uint32_t sector_size, uint64_t *min, uint64_t *max)
{
    uint64_t mib = LAYOUT_ALIGN / sector_size;

    switch(fs)
    {
        case LAYOUT_FAT16:
            // 4085 clusters at least, of a sector each; at most 2 GiB, which MS-DOS's 32 KiB clusters reach.
            *min = align_up(4200ull + 64, mib);
            *max = (2048ull - 1) * mib;
            break;
        case LAYOUT_FAT32:
            // 65525 clusters at least, of a sector each, with their two FATs; at most 2 TiB of sectors.
            *min = align_up(65525ull + 64 + 2 * align_up(65527ull * 4, sector_size) / sector_size, mib);
            *max = 0xFFFFFFFFull;
            break;
        default:
            *min = mib;
            *max = UINT64_MAX;
            break;
    }

    if(*min < 8 * mib) *min = 8 * mib;
}

/** The MBR type of a volume of @p fs. */
static uint8_t mbr_type(layout_fs fs)
{ return fs == LAYOUT_FAT16 ? TYPE_FAT16 : fs == LAYOUT_FAT32 ? TYPE_FAT32 : TYPE_EXFAT; }

/** True when the MBR type @p type stands for @p fs already, as FAT16's without LBA does. */
static bool type_fits(uint8_t type, layout_fs fs)
{
    switch(fs)
    {
        case LAYOUT_FAT16:
            return type == 0x04 || type == 0x06 || type == TYPE_FAT16;
        case LAYOUT_FAT32:
            return type == 0x0B || type == TYPE_FAT32;
        default:
            return type == TYPE_EXFAT;
    }
}

/** Sizes the system partition from @p room sectors and the size asked. */
static layout_status system_size(const layout_disk *disk, const layout_choice *choice, uint64_t room, uint64_t *sectors)
{
    uint64_t min, max, unit = unit_of(disk);

    layout_fs_limits(choice->fs, disk->sector_size, &min, &max);

    if(choice->sectors)
    {
        uint64_t wanted = align_up(choice->sectors, unit);

        if(wanted > room) return LAYOUT_NO_SPACE;

        if(wanted < min) return LAYOUT_TOO_SMALL;

        if(wanted > max) return LAYOUT_TOO_BIG;

        *sectors = wanted;
        return LAYOUT_OK;
    }

    if(room < min) return room ? LAYOUT_TOO_SMALL : LAYOUT_NO_SPACE;

    *sectors = align_down(room < max ? room : max, unit);
    return LAYOUT_OK;
}

static void utf16_name(uint16_t *name, const char *text)
{
    for(int i = 0; text[i] && i < 35; i++) name[i] = (uint16_t)text[i];
}

/** A new GUID, version 4. */
static void new_guid(layout_random random, void *context, uint8_t guid[16])
{
    random(context, guid, 16);
    guid[7] = (uint8_t)((guid[7] & 0x0F) | 0x40);
    guid[8] = (uint8_t)((guid[8] & 0x3F) | 0x80);
}

/** Adds a partition to the plan's table; its place in @p out. */
static layout_status add_partition(layout_plan *plan, uint64_t first, uint64_t sectors, bool esp, layout_fs fs,
                                   bool active, layout_random random, void *context, layout_partition *out)
{
    layout_disk *t = &plan->table;

    memset(out, 0, sizeof(*out));
    out->first   = first;
    out->sectors = sectors;
    out->gpt     = t->scheme == PART_SCHEME_GPT;

    if(out->gpt)
    {
        // The first free entry.
        uint32_t number = 1;

        for(bool taken = true; taken && number <= PART_GPT_ENTRIES;)
        {
            taken = false;

            for(uint32_t i = 0; i < t->count; i++) taken = taken || t->entries[i].number == number;

            if(taken) number++;
        }

        if(number > PART_GPT_ENTRIES || t->count >= LAYOUT_MAX_PARTITIONS) return LAYOUT_NO_SLOT;

        part_entry *e = &t->entries[t->count++];

        memset(e, 0, sizeof(*e));
        e->number  = number;
        e->first   = first;
        e->sectors = sectors;
        e->type    = PART_TYPE_GPT;
        memcpy(e->type_guid, esp ? part_guid_efi_system : part_guid_basic_data, 16);
        new_guid(random, context, e->unique_guid);
        utf16_name(e->name, esp ? "EFI system partition" : "DOS64");

        out->number = number;
        memcpy(out->signature, e->unique_guid, 16);
        return LAYOUT_OK;
    }

    int slot = 0;

    while(slot < 4 && t->mbr.primary[slot].sectors) slot++;

    if(slot == 4) return LAYOUT_NO_SLOT;

    t->mbr.primary[slot] = (part_mbr_slot){first, sectors, esp ? TYPE_ESP : mbr_type(fs), active, 0};
    out->number          = (uint32_t)slot + 1;
    memcpy(out->signature, &t->mbr.signature, 4);
    return LAYOUT_OK;
}

/** Puts the system partition, and an EFI System partition when @p esp, in the region. */
static layout_status place(const layout_disk *disk, const layout_choice *choice, layout_region region, bool esp,
                           bool active, layout_random random, void *context, layout_plan *plan)
{
    uint64_t esp_sectors = esp ? LAYOUT_ESP_SIZE / disk->sector_size : 0, sectors;

    if(region.sectors <= esp_sectors) return LAYOUT_NO_SPACE;

    layout_status status = system_size(disk, choice, region.sectors - esp_sectors, &sectors);

    if(status != LAYOUT_OK) return status;

    // exFAT after the EFI System partition, FAT before it, as DOS64's images are (D039).
    bool     esp_first = choice->fs == LAYOUT_EXFAT;
    uint64_t system_at = esp_first ? region.first + esp_sectors : region.first;
    uint64_t esp_at    = esp_first ? region.first : region.first + sectors;

    plan->write_table = true;

    if(esp)
    {
        plan->has_esp = plan->new_esp = true;

        if(esp_first)
            status = add_partition(plan, esp_at, esp_sectors, true, choice->fs, false, random, context, &plan->esp);
    }

    if(status == LAYOUT_OK)
        status = add_partition(plan, system_at, sectors, false, choice->fs, active, random, context, &plan->system);

    if(status == LAYOUT_OK && esp && !esp_first)
        status = add_partition(plan, esp_at, esp_sectors, true, choice->fs, false, random, context, &plan->esp);

    return status;
}

/** The plan's EFI System partition is the disk's first, when it has one. */
static bool existing_esp(layout_plan *plan)
{
    const layout_disk *disk = &plan->table;

    for(uint32_t i = 0; i < disk->count; i++)
    {
        const part_entry *e = &disk->entries[i];

        if(!layout_is_esp(e)) continue;

        plan->has_esp     = true;
        plan->esp.first   = e->first;
        plan->esp.sectors = e->sectors;
        plan->esp.number  = e->number;
        plan->esp.gpt     = disk->scheme == PART_SCHEME_GPT;

        if(plan->esp.gpt)
            memcpy(plan->esp.signature, e->unique_guid, 16);
        else
            memcpy(plan->esp.signature, &disk->mbr.signature, 4);

        return true;
    }

    return false;
}

/** Gives the MBR a signature when it has none, which boot entries find the disk by. */
static void mbr_signature(layout_plan *plan, layout_random random, void *context)
{
    while(!plan->table.mbr.signature)
    {
        random(context, (uint8_t *)&plan->table.mbr.signature, 4);
        plan->write_table = true;
    }
}

static layout_status make_erase(const layout_disk *disk, const layout_choice *choice, layout_random random,
                                void *context, layout_plan *plan)
{
    layout_disk *t = &plan->table;

    memset(t, 0, sizeof(*t));
    t->sector_size = disk->sector_size;
    t->sectors     = disk->sectors;
    t->scheme      = choice->scheme == PART_SCHEME_MBR ? PART_SCHEME_MBR : PART_SCHEME_GPT;
    plan->erase    = true;

    if(t->scheme == PART_SCHEME_GPT)
        new_guid(random, context, t->disk_guid);
    else
        mbr_signature(plan, random, context);

    uint64_t first, end;

    usable(t, &first, &end);

    if(end <= first) return LAYOUT_NO_SPACE;

    return place(t, choice, (layout_region){first, end - first}, true, true, random, context, plan);
}

static layout_status make_free(const layout_disk *disk, const layout_choice *choice, layout_random random,
                               void *context, layout_plan *plan)
{
    layout_region regions[LAYOUT_MAX_REGIONS];
    uint32_t      count = layout_free(disk, regions, LAYOUT_MAX_REGIONS);

    if(choice->region >= count) return LAYOUT_NOT_FOUND;

    if(disk->scheme == PART_SCHEME_MBR) mbr_signature(plan, random, context);

    bool esp = !existing_esp(plan);

    return place(disk, choice, regions[choice->region], esp, false, random, context, plan);
}

/** Adds a new EFI System partition of @p sectors at @p first; LAYOUT_NO_ESP when the table has no room for it. */
static layout_status add_esp(layout_plan *plan, uint64_t first, uint64_t sectors, layout_random random, void *context)
{
    plan->has_esp = plan->new_esp = true;

    return add_partition(plan, first, sectors, true, LAYOUT_FAT32, false, random, context, &plan->esp) == LAYOUT_OK
               ? LAYOUT_OK
               : LAYOUT_NO_ESP;
}

static layout_status make_partition(const layout_disk *disk, const layout_choice *choice, layout_random random,
                                    void *context, layout_plan *plan)
{
    const part_entry *found = NULL;

    for(uint32_t i = 0; i < disk->count && !found; i++)
        if(disk->entries[i].number == choice->partition) found = &disk->entries[i];

    if(!found) return LAYOUT_NOT_FOUND;

    if(layout_is_esp(found) || (found->type != PART_TYPE_GPT && is_extended(found->type))) return LAYOUT_WRONG_KIND;

    uint64_t min, max;

    layout_fs_limits(choice->fs, disk->sector_size, &min, &max);

    if(found->sectors < min) return LAYOUT_TOO_SMALL;

    if(found->sectors > max) return LAYOUT_TOO_BIG;

    layout_disk *t = &plan->table;

    if(t->scheme == PART_SCHEME_MBR) mbr_signature(plan, random, context);

    // exFAT on a disk without an EFI System partition: the partition's first 8 MiB become one, as the firmware reads
    // only FAT, unless its files stay where they are.
    bool     shrink = choice->fs == LAYOUT_EXFAT && !existing_esp(plan);
    uint64_t esp    = shrink ? LAYOUT_ESP_SIZE / disk->sector_size : 0;

    if(shrink && choice->keep) return LAYOUT_NO_ESP;

    if(found->sectors < min + esp) return LAYOUT_TOO_SMALL;

    plan->system.first   = found->first + esp;
    plan->system.sectors = found->sectors - esp;
    plan->system.number  = found->number;
    plan->system.gpt     = disk->scheme == PART_SCHEME_GPT;

    if(plan->system.gpt)
    {
        // A basic data partition, whatever it was.
        part_entry *e = &t->entries[found - disk->entries];

        if(memcmp(e->type_guid, part_guid_basic_data, 16) || shrink)
        {
            memcpy(e->type_guid, part_guid_basic_data, 16);
            e->first          = plan->system.first;
            e->sectors        = plan->system.sectors;
            plan->write_table = true;
        }

        memcpy(plan->system.signature, e->unique_guid, 16);

        return shrink ? add_esp(plan, found->first, esp, random, context) : LAYOUT_OK;
    }

    // The MBR type of the file system, in its primary slot or its logical partition's record.
    part_mbr_slot *slot    = NULL;
    bool           logical = false;

    for(int i = 0; i < 4 && !slot; i++)
        if(t->mbr.primary[i].sectors && t->mbr.primary[i].first == found->first) slot = &t->mbr.primary[i];

    for(uint32_t i = 0; i < t->mbr.logical_count && !slot; i++)
        if(t->mbr.logical[i].first == found->first) slot = &t->mbr.logical[i], logical = true;

    if(!slot) return LAYOUT_NOT_FOUND;

    // The new EFI System partition is a primary one, beside the partition, which must be primary too.
    if(shrink && logical) return LAYOUT_NO_ESP;

    if(!type_fits(slot->type, choice->fs) || shrink)
    {
        slot->type        = mbr_type(choice->fs);
        slot->first       = plan->system.first;
        slot->sectors     = plan->system.sectors;
        plan->write_table = true;
    }

    memcpy(plan->system.signature, &t->mbr.signature, 4);

    return shrink ? add_esp(plan, found->first, esp, random, context) : LAYOUT_OK;
}

layout_status layout_make(const layout_disk *disk, const layout_choice *choice, layout_random random, void *context,
                          layout_plan *plan)
{
    memset(plan, 0, sizeof(*plan));
    plan->table = *disk;

    if(choice->where == LAYOUT_ERASE) return make_erase(disk, choice, random, context, plan);

    if(disk->corrupt) return LAYOUT_CORRUPT;

    // A disk without a table has neither free space nor partitions.
    if(disk->scheme == PART_SCHEME_NONE) return LAYOUT_NOT_FOUND;

    return choice->where == LAYOUT_FREE ? make_free(disk, choice, random, context, plan)
                                        : make_partition(disk, choice, random, context, plan);
}

/** Writes zeros over @p count sectors from @p first. */
static bool zero(part_write write, void *context, uint32_t sector_size, uint64_t first, uint32_t count)
{
    static const uint8_t zeros[4096];

    if(sector_size > sizeof(zeros)) return false;

    for(uint32_t i = 0; i < count; i++)
        if(!write(context, first + i, 1, zeros)) return false;

    return true;
}

layout_status layout_write(part_read read, part_write write, void *context, const layout_plan *plan)
{
    const layout_disk *t = &plan->table;

    if(!plan->write_table) return LAYOUT_OK;

    if(t->scheme == PART_SCHEME_GPT)
        return part_gpt_write(write, context, t->sector_size, t->sectors, t->disk_guid, t->entries, t->count, 0) ==
                       PART_OK
                   ? LAYOUT_OK
                   : LAYOUT_IO_ERROR;

    // A GPT that an MBR replaces goes: its headers and entries, at both ends, would still be found.
    if(plan->erase)
    {
        uint32_t tables = 1 + PART_GPT_ENTRIES * 128 / t->sector_size;

        if(!zero(write, context, t->sector_size, 1, tables) ||
           !zero(write, context, t->sector_size, t->sectors - tables, tables))
            return LAYOUT_IO_ERROR;
    }

    return part_mbr_write(read, write, context, t->sector_size, t->sectors, &t->mbr) == PART_OK ? LAYOUT_OK
                                                                                                : LAYOUT_IO_ERROR;
}