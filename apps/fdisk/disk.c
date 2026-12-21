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
 * @file disk.c
 * @brief FDISK's disks: partition tables read and written through the drive IOCTLs, and the operations on them.
 *
 * New partitions start on 1 MiB boundaries, logical drives one MiB after their extended boot record. Every change is
 * written to the disk at once, as MS-DOS's FDISK did; it takes effect when DOS64 restarts (D037).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <part/security.h>

#include "fdisk.h"

#define MAX_REGIONS (PART_GPT_ENTRIES + PART_MAX_LOGICAL + 8)

bool fdisk_no_lba;

const char *fdisk_message(fdisk_status status)
{
    switch(status)
    {
        case FDISK_OK:
            return "Done";
        case FDISK_IO_ERROR:
            return "Error reading or writing fixed disk";
        case FDISK_NO_SPACE:
            return "No space to create a partition of that size, or none left";
        case FDISK_NO_SLOT:
            return "All available space in the partition table is in use";
        case FDISK_EXISTS:
            return "Extended DOS Partition already exists";
        case FDISK_NO_EXTENDED:
            return "Cannot create Logical DOS Drive without an Extended DOS Partition on the current drive";
        case FDISK_NOT_FOUND:
            return "No such partition";
        case FDISK_NOT_EMPTY:
            return "Cannot delete Extended DOS Partition while logical drives exist";
        case FDISK_WRONG_KIND:
            return "That partition cannot be changed this way";
        case FDISK_GPT_ONLY:
            return "Only possible on a GPT disk";
        case FDISK_MBR_ONLY:
            return "GPT disks have no extended partitions, logical drives or active partitions";
    }

    return "Error";
}

// ----- Sectors, through the drive IOCTLs

static bool read_sectors(void *context, uint64_t sector, uint32_t count, void *buffer)
{
    const fdisk_disk    *d       = context;
    dos64_sector_request request = {.sector = sector, .count = count, .buffer = buffer};

    return dos64_ioctl(d->number, DOS64_IOCTL_READ_SECTORS, (uint64_t)&request) >= 0;
}

static bool write_sectors(void *context, uint64_t sector, uint32_t count, const void *buffer)
{
    const fdisk_disk    *d       = context;
    dos64_sector_request request = {.sector = sector, .count = count, .buffer = (void *)buffer};

    return dos64_ioctl(d->number, DOS64_IOCTL_WRITE_SECTORS, (uint64_t)&request) >= 0;
}

int disks_find(fdisk_disk *disks, int max)
{
    int count = 0;

    for(int n = 0; n < 64 && count < max; n++)
    {
        dos64_disk_info info;

        if(dos64_ioctl(DOS64_DISK_FIRST + n, DOS64_IOCTL_DISK_INFO, (uint64_t)&info) < 0) break;

        // Fixed disks, and removable ones such as USB drives; not CDs or RAM disks.
        if(info.kind == DOS64_DRIVE_CDROM || info.kind == DOS64_DRIVE_RAM || !info.media_present) continue;

        memset(&disks[count], 0, sizeof(disks[count]));
        disks[count].number = (uint8_t)(DOS64_DISK_FIRST + n);

        if(dos64_get_disk_model(disks[count].number, disks[count].model, sizeof(disks[count].model)) < 0)
            disks[count].model[0] = '\0';

        if(disk_load(&disks[count]) == FDISK_OK) count++;
    }

    return count;
}

fdisk_status disk_load(fdisk_disk *d)
{
    if(dos64_ioctl(d->number, DOS64_IOCTL_DISK_INFO, (uint64_t)&d->info) < 0) return FDISK_IO_ERROR;

    if(part_mbr_read(read_sectors, d, d->info.sector_size, d->info.sectors, &d->mbr, &d->scheme) != PART_OK)
        return FDISK_IO_ERROR;

    d->gpt_count = 0;

    if(d->scheme == PART_SCHEME_GPT)
    {
        part_table table;

        if(part_scan(read_sectors, d, d->info.sector_size, d->info.sectors, &table, d->gpt, PART_GPT_ENTRIES) !=
           PART_OK)
            return FDISK_IO_ERROR;

        d->gpt_count = table.count;
        memcpy(d->disk_guid, table.disk_guid, 16);
    }

    return FDISK_OK;
}

static fdisk_status save(fdisk_disk *d)
{
    part_status status;

    if(d->scheme == PART_SCHEME_GPT)
    {
        // A disk DR-DOS's system security secured keeps its Master Key (D241).
        uint8_t  first[4096];
        uint32_t master = 0;

        if(d->info.sector_size > sizeof(first) || !read_sectors(d, 0, 1, first) ||
           !part_security_master(first, &master))
            master = 0;

        status = part_gpt_write(write_sectors, d, d->info.sector_size, d->info.sectors, d->disk_guid, d->gpt,
                                d->gpt_count, master);
    }
    else
        status = part_mbr_write(read_sectors, write_sectors, d, d->info.sector_size, d->info.sectors, &d->mbr);

    d->changed = true;

    if(status != PART_OK) return FDISK_IO_ERROR;

    // What is on the disk now, read the way DOS64 will read it.
    return disk_load(d);
}

// ----- Sizes and free space

uint64_t disk_mib(const fdisk_disk *d, uint64_t sectors) { return sectors * d->info.sector_size / (1024 * 1024); }

uint64_t disk_sectors_of(const fdisk_disk *d, uint64_t mib) { return mib * 1024 * 1024 / d->info.sector_size; }

/** Sectors in 1 MiB, where partitions start. */
static uint64_t alignment(const fdisk_disk *d) { return disk_sectors_of(d, 1); }

typedef struct
{
    uint64_t first, end;
} region;

static int compare_regions(const void *a, const void *b)
{
    const region *x = a, *y = b;

    return x->first < y->first ? -1 : x->first > y->first;
}

/** The largest free stretch of [@p low, @p high) between the used regions, starting on a 1 MiB boundary. */
static uint64_t largest_gap(const fdisk_disk *d, region *used, int count, uint64_t low, uint64_t high, uint64_t *start)
{
    uint64_t best = 0, align = alignment(d), at = low;

    qsort(used, (size_t)count, sizeof(region), compare_regions);
    *start = 0;

    for(int i = 0; i <= count; i++)
    {
        uint64_t end = i < count ? used[i].first : high;

        if(end > high) end = high;

        uint64_t aligned = (at + align - 1) / align * align;

        if(end > aligned && end - aligned > best)
        {
            best   = end - aligned;
            *start = aligned;
        }

        if(i < count && used[i].end > at) at = used[i].end;
    }

    return best;
}

static const part_mbr_slot *extended_of(const fdisk_disk *d)
{
    for(int i = 0; i < 4; i++)
        if(d->mbr.primary[i].sectors &&
           (d->mbr.primary[i].type == PART_TYPE_EXTENDED_LBA || d->mbr.primary[i].type == PART_TYPE_EXTENDED_CHS ||
            d->mbr.primary[i].type == PART_TYPE_EXTENDED_LNX))
            return &d->mbr.primary[i];

    return NULL;
}

/** The largest free area and where it starts; for logical drives, the space for one, EBR included. */
static uint64_t free_area(const fdisk_disk *d, bool logical, uint64_t *start)
{
    region used[MAX_REGIONS];
    int    count = 0;

    if(d->scheme == PART_SCHEME_GPT)
    {
        uint64_t first, last;

        part_gpt_usable(d->info.sector_size, d->info.sectors, &first, &last);

        for(uint32_t i = 0; i < d->gpt_count; i++)
            used[count++] = (region){d->gpt[i].first, d->gpt[i].first + d->gpt[i].sectors};

        return largest_gap(d, used, count, first, last + 1, start);
    }

    if(logical)
    {
        const part_mbr_slot *extended = extended_of(d);

        if(!extended) return 0;

        for(uint32_t i = 0; i < d->mbr.logical_count; i++)
            used[count++] = (region){d->mbr.logical[i].ebr, d->mbr.logical[i].first + d->mbr.logical[i].sectors};

        return largest_gap(d, used, count, extended->first, extended->first + extended->sectors, start);
    }

    for(int i = 0; i < 4; i++)
        if(d->mbr.primary[i].sectors)
            used[count++] = (region){d->mbr.primary[i].first, d->mbr.primary[i].first + d->mbr.primary[i].sectors};

    // MBR partitions end where 32 bits of sectors do.
    uint64_t high = d->info.sectors < 0xFFFFFFFFull ? d->info.sectors : 0xFFFFFFFFull;

    return largest_gap(d, used, count, 1, high, start);
}

uint64_t disk_free(const fdisk_disk *d, bool logical)
{
    uint64_t start, size = free_area(d, logical, &start);

    // A logical drive gives 1 MiB to its extended boot record.
    if(logical) size = size > alignment(d) ? size - alignment(d) : 0;

    return size;
}

// ----- Partition types

/** The MBR type of a FAT partition of @p sectors starting at @p first. */
static uint8_t fat_type(const fdisk_disk *d, uint64_t first, uint64_t sectors, bool fat32)
{
    uint64_t mib     = disk_mib(d, sectors);
    bool     chs     = first + sectors <= 1024ull * 255 * 63;  // Inside what CHS addresses reach.
    bool     too_big = mib > 2047;

    // /X: the types of MS-DOS before LBA, for programs that know only those.
    if(fdisk_no_lba) chs = true;

    if(too_big || (fat32 && mib >= 512)) return chs ? 0x0B : 0x0C;
    if(!chs) return 0x0E;
    if(mib < 16) return 0x01;
    if(mib < 32) return 0x04;

    return 0x06;
}

// ----- The partitions, as FDISK shows them

static partition_kind mbr_kind(uint8_t type)
{
    if(type == 0xEF) return KIND_EFI;

    return part_type_is_dos(type) ? KIND_PRIMARY : KIND_NON_DOS;
}

/** The volume label and filesystem of the partition starting at @p first, from its boot sector. */
static void volume_of(const fdisk_disk *d, uint64_t first, partition_view *v)
{
    uint8_t sector[4096];

    strcpy(v->system, "UNKNOWN");

    if(d->info.sector_size > sizeof(sector) || !read_sectors((void *)d, first, 1, sector)) return;

    const uint8_t *label = NULL;

    if(!memcmp(sector + 3, "EXFAT   ", 8))
        strcpy(v->system, "EXFAT");
    else if(!memcmp(sector + 82, "FAT32", 5))
    {
        strcpy(v->system, "FAT32");
        label = sector + 71;
    }
    else if(!memcmp(sector + 54, "FAT1", 4))
    {
        memcpy(v->system, sector + 54, 5);
        v->system[5] = '\0';
        label        = sector + 43;
    }

    if(label && memcmp(label, "NO NAME    ", 11))
    {
        memcpy(v->label, label, 11);
        v->label[11] = '\0';

        for(int i = 10; i >= 0 && v->label[i] == ' '; i--) v->label[i] = '\0';
    }
}

/** The drive letter of the volume starting at @p first on @p d, or 0. */
static char letter_of(const fdisk_disk *d, uint64_t first)
{
    for(int drive = 1; drive <= 26; drive++)
    {
        dos64_disk_info info;

        if(dos64_ioctl(drive, DOS64_IOCTL_DISK_INFO, (uint64_t)&info) >= 0 && info.disk == d->number &&
           info.first_sector == first)
            return (char)('A' + drive - 1);
    }

    return 0;
}

static int compare_views(const void *a, const void *b)
{
    const partition_view *x = a, *y = b;

    if((x->kind == KIND_LOGICAL) != (y->kind == KIND_LOGICAL)) return x->kind == KIND_LOGICAL ? 1 : -1;

    return x->first < y->first ? -1 : x->first > y->first;
}

int disk_partitions(const fdisk_disk *d, partition_view *views, int max)
{
    int count = 0;

    if(d->scheme == PART_SCHEME_GPT)
    {
        for(uint32_t i = 0; i < d->gpt_count && count < max; i++)
        {
            const part_entry *e = &d->gpt[i];
            partition_view   *v = &views[count++];

            memset(v, 0, sizeof(*v));
            v->number  = e->number;
            v->first   = e->first;
            v->sectors = e->sectors;
            v->kind    = !memcmp(e->type_guid, part_guid_efi_system, 16)   ? KIND_EFI
                         : !memcmp(e->type_guid, part_guid_basic_data, 16) ? KIND_GPT_DATA
                                                                           : KIND_GPT_OTHER;
            v->letter  = letter_of(d, e->first);
            volume_of(d, e->first, v);
        }
    }
    else
    {
        for(int i = 0; i < 4 && count < max; i++)
        {
            const part_mbr_slot *s = &d->mbr.primary[i];

            if(!s->sectors) continue;

            partition_view *v = &views[count++];

            memset(v, 0, sizeof(*v));
            v->number  = (uint32_t)i + 1;
            v->first   = s->first;
            v->sectors = s->sectors;
            v->type    = s->type;
            v->active  = s->active;

            if(s == extended_of(d))
            {
                v->kind = KIND_EXTENDED;
                continue;
            }

            v->kind   = mbr_kind(s->type);
            v->letter = letter_of(d, s->first);
            volume_of(d, s->first, v);
        }

        for(uint32_t i = 0; i < d->mbr.logical_count && count < max; i++)
        {
            const part_mbr_slot *s = &d->mbr.logical[i];
            partition_view      *v = &views[count++];

            memset(v, 0, sizeof(*v));
            v->number  = 5 + i;
            v->kind    = KIND_LOGICAL;
            v->first   = s->first;
            v->sectors = s->sectors;
            v->type    = s->type;
            v->letter  = letter_of(d, s->first);
            volume_of(d, s->first, v);
        }
    }

    qsort(views, (size_t)count, sizeof(partition_view), compare_views);
    return count;
}

// ----- Changes

/** Chooses the size of a new partition: all of @p room for 0, or @p wanted when it fits. */
static fdisk_status size_in(uint64_t room, uint64_t wanted, uint64_t *size)
{
    if(!room || wanted > room) return FDISK_NO_SPACE;

    *size = wanted ? wanted : room;
    return FDISK_OK;
}

/** A GUID made of the time and a mixed counter, with the bits of a version 4 GUID. */
static void new_guid(uint8_t guid[16])
{
    static uint64_t state;
    dos64_time      now;

    dos64_get_time(&now);
    state ^=
        (uint64_t)dos64_ticks() * 0x9E3779B97F4A7C15ull ^ ((uint64_t)now.second << 40 | now.minute << 20 | now.hour);

    for(int i = 0; i < 16; i++)
    {
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        guid[i] = (uint8_t)(state >> 24);
    }

    guid[7] = (uint8_t)((guid[7] & 0x0F) | 0x40);
    guid[8] = (uint8_t)((guid[8] & 0x3F) | 0x80);
}

static fdisk_status create_gpt(fdisk_disk *d, uint64_t sectors, const uint8_t type[16], const char *name,
                               uint32_t *number)
{
    uint64_t start, size, room = free_area(d, false, &start);

    if(d->gpt_count >= PART_GPT_ENTRIES) return FDISK_NO_SLOT;

    fdisk_status status = size_in(room, sectors, &size);

    if(status != FDISK_OK) return status;

    // The first free entry.
    uint32_t entry = 1;

    for(bool taken = true; taken && entry <= PART_GPT_ENTRIES;)
    {
        taken = false;

        for(uint32_t i = 0; i < d->gpt_count; i++)
            if(d->gpt[i].number == entry) taken = true;

        if(taken) entry++;
    }

    part_entry *e = &d->gpt[d->gpt_count++];

    memset(e, 0, sizeof(*e));
    e->number  = entry;
    e->first   = start;
    e->sectors = size;
    e->type    = PART_TYPE_GPT;
    memcpy(e->type_guid, type, 16);
    new_guid(e->unique_guid);

    for(int i = 0; name[i] && i < 35; i++) e->name[i] = (uint16_t)name[i];

    *number = entry;
    return save(d);
}

fdisk_status disk_create_primary(fdisk_disk *d, uint64_t sectors, int type, bool fat32, uint32_t *number)
{
    if(d->scheme == PART_SCHEME_GPT)
        return create_gpt(d, sectors, part_guid_basic_data, "Basic data partition", number);

    int slot = 0;

    while(slot < 4 && d->mbr.primary[slot].sectors) slot++;

    if(slot == 4) return FDISK_NO_SLOT;

    uint64_t     start, size, room = free_area(d, false, &start);
    fdisk_status status = size_in(room, sectors, &size);

    if(status != FDISK_OK) return status;

    // A new table gets a signature of its own.
    if(d->scheme != PART_SCHEME_MBR && !d->mbr.signature)
    {
        uint8_t guid[16];

        new_guid(guid);
        memcpy(&d->mbr.signature, guid, 4);
    }

    d->mbr.primary[slot] =
        (part_mbr_slot){start, size, type >= 0 ? (uint8_t)type : fat_type(d, start, size, fat32), false, 0};
    d->scheme = PART_SCHEME_MBR;
    *number   = (uint32_t)slot + 1;
    return save(d);
}

fdisk_status disk_create_extended(fdisk_disk *d, uint64_t sectors, uint32_t *number)
{
    if(d->scheme == PART_SCHEME_GPT) return FDISK_MBR_ONLY;
    if(extended_of(d)) return FDISK_EXISTS;

    return disk_create_primary(d, sectors, fdisk_no_lba ? PART_TYPE_EXTENDED_CHS : PART_TYPE_EXTENDED_LBA, false,
                               number);
}

fdisk_status disk_create_logical(fdisk_disk *d, uint64_t sectors, int type, bool fat32, uint32_t *number)
{
    if(d->scheme == PART_SCHEME_GPT) return FDISK_MBR_ONLY;
    if(!extended_of(d)) return FDISK_NO_EXTENDED;
    if(d->mbr.logical_count >= PART_MAX_LOGICAL) return FDISK_NO_SLOT;

    uint64_t start, size, room = free_area(d, true, &start), align = alignment(d);

    room = room > align ? room - align : 0;

    fdisk_status status = size_in(room, sectors, &size);

    if(status != FDISK_OK) return status;

    // Its extended boot record, then 1 MiB on, its data; the drives stay in disk order.
    part_mbr_slot slot = {start + align, size, 0, false, start};
    uint32_t      at   = 0;

    slot.type = type >= 0 ? (uint8_t)type : fat_type(d, slot.first, size, fat32);

    while(at < d->mbr.logical_count && d->mbr.logical[at].first < slot.first) at++;

    memmove(&d->mbr.logical[at + 1], &d->mbr.logical[at], (d->mbr.logical_count - at) * sizeof(part_mbr_slot));
    d->mbr.logical[at] = slot;
    d->mbr.logical_count++;
    *number = 5 + at;
    return save(d);
}

fdisk_status disk_create_efi(fdisk_disk *d, uint64_t sectors, uint32_t *number)
{
    if(d->scheme == PART_SCHEME_GPT)
        return create_gpt(d, sectors, part_guid_efi_system, "EFI System partition", number);

    return disk_create_primary(d, sectors, 0xEF, false, number);
}

fdisk_status disk_delete(fdisk_disk *d, uint32_t number)
{
    if(d->scheme == PART_SCHEME_GPT)
    {
        for(uint32_t i = 0; i < d->gpt_count; i++)
            if(d->gpt[i].number == number)
            {
                memmove(&d->gpt[i], &d->gpt[i + 1], (d->gpt_count - i - 1) * sizeof(part_entry));
                d->gpt_count--;
                return save(d);
            }

        return FDISK_NOT_FOUND;
    }

    if(number >= 5)
    {
        uint32_t at = number - 5;

        if(at >= d->mbr.logical_count) return FDISK_NOT_FOUND;

        memmove(&d->mbr.logical[at], &d->mbr.logical[at + 1], (d->mbr.logical_count - at - 1) * sizeof(part_mbr_slot));
        d->mbr.logical_count--;
        return save(d);
    }

    if(!number || !d->mbr.primary[number - 1].sectors) return FDISK_NOT_FOUND;

    if(&d->mbr.primary[number - 1] == extended_of(d) && d->mbr.logical_count) return FDISK_NOT_EMPTY;

    memset(&d->mbr.primary[number - 1], 0, sizeof(part_mbr_slot));
    return save(d);
}

fdisk_status disk_activate(fdisk_disk *d, uint32_t number)
{
    if(d->scheme == PART_SCHEME_GPT) return FDISK_MBR_ONLY;
    if(!number || number > 4 || !d->mbr.primary[number - 1].sectors) return FDISK_NOT_FOUND;
    if(&d->mbr.primary[number - 1] == extended_of(d)) return FDISK_WRONG_KIND;

    for(int i = 0; i < 4; i++) d->mbr.primary[i].active = (uint32_t)i + 1 == number;

    return save(d);
}

fdisk_status disk_clear(fdisk_disk *d, bool gpt)
{
    memset(&d->mbr, 0, sizeof(d->mbr));
    d->gpt_count = 0;

    if(gpt)
    {
        d->scheme = PART_SCHEME_GPT;
        new_guid(d->disk_guid);
    }
    else
    {
        uint8_t guid[16];

        new_guid(guid);
        memcpy(&d->mbr.signature, guid, 4);

        // Without a GPT left behind: its backup header would bring it back.
        if(d->scheme == PART_SCHEME_GPT)
        {
            uint8_t zero[4096] = {0};

            if(!write_sectors(d, 1, 1, zero) || !write_sectors(d, d->info.sectors - 1, 1, zero)) return FDISK_IO_ERROR;
        }

        d->scheme = PART_SCHEME_MBR;
    }

    return save(d);
}

fdisk_status disk_write_boot_code(fdisk_disk *d)
{
    uint8_t sector[4096];

    if(d->scheme == PART_SCHEME_GPT) return FDISK_MBR_ONLY;
    if(d->info.sector_size > sizeof(sector) || !read_sectors(d, 0, 1, sector)) return FDISK_IO_ERROR;

    // INT 18h: UEFI starts DOS64, and a BIOS goes on to its next boot device.
    memset(sector, 0, 440);
    sector[0]   = 0xCD;
    sector[1]   = 0x18;
    sector[510] = 0x55;
    sector[511] = 0xAA;

    if(!write_sectors(d, 0, 1, sector)) return FDISK_IO_ERROR;

    d->changed = true;
    return FDISK_OK;
}