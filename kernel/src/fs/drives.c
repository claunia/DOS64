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
 * @file drives.c
 * @brief Drive letters.
 */

#include <base/string.h>
#include <part/part.h>
#include <part/security.h>

#include "core/kernel.h"
#include "core/log.h"
#include "fs/drives.h"
#include "fs/security.h"
#include "fs/vfs.h"
#include "mm/kheap.h"

static drive         drives[DRIVE_COUNT];
static bool          ready;  ///< drives_init() has run: devices that come later get their letters as they come.
static int           boot_drive = -1;
static block_device *boot_volume;    ///< Where the loader found DOS64.SYS.
static block_device *loader_volume;  ///< Where the loader itself, and LOADER.INI, are (D262).

/** Letters whose disk went away while DOS64 ran, until a drive takes them again (D249). */
static bool lost[DRIVE_COUNT];

bool drives_lost(int index) { return index >= 0 && index < DRIVE_COUNT && lost[index] && !drives_get(index); }

bool drives_forget(int index)
{
    if(!drives_lost(index)) return false;

    lost[index] = false;
    klog("drives", "%c: is given up", 'A' + index);
    return true;
}

const drive *drives_get(int index)
{ return index >= 0 && index < DRIVE_COUNT && drives[index].kind != DRIVE_NONE ? &drives[index] : NULL; }

int drives_boot(void) { return boot_drive; }

block_device *drives_loader_volume(void) { return loader_volume; }

static bool is_efi_system(const block_device *p)
{
    return p->partition_type == PART_TYPE_GPT ? !base_memcmp(p->partition_guid, part_guid_efi_system, 16)
                                              : p->partition_type == 0xEF;
}

/**
 * True when a GPT basic data or MBR type 0x07 partition holds a filesystem DOS64 cannot read, such as Windows' NTFS:
 * those types are shared with FAT and exFAT. Each partition is read once, and logged.
 */
static bool foreign(block_device *p)
{
    if(p->foreign) return p->foreign == 2;

    uint32_t size  = p->sector_size > PART_PROBE_SIZE ? p->sector_size : PART_PROBE_SIZE;
    uint8_t *start = kmalloc(size);

    p->foreign = 1;

    if(start && p->sector_size && block_read(p, 0, size / p->sector_size, start) == BLOCK_OK)
    {
        const char *name = part_foreign_filesystem(start, size);

        if(name)
        {
            klog("drives", "%s: %s, no drive letter", p->name, name);
            p->foreign = 2;
        }
    }

    kfree(start);
    return p->foreign == 2;
}

/**
 * True when the partition gets a letter: FAT and exFAT types, or GPT basic data, unless it holds a filesystem DOS64
 * cannot read. An EFI System partition never gets one: it holds the loader, and is the firmware's (D039).
 */
static bool usable(block_device *p)
{
    if(is_efi_system(p)) return false;

    // DR-DOS's secured partitions are FAT ones, closed until their key is given; DOS64 secures GPT ones (D242).
    if(p->partition_type == PART_TYPE_GPT)
        return (!base_memcmp(p->partition_guid, part_guid_basic_data, 16) ||
                !base_memcmp(p->partition_guid, part_guid_secured_data, 16)) &&
               !foreign(p);

    uint8_t type = part_type_unsecured(p->partition_type);

    return part_type_is_dos(type) && (type != 0x07 || !foreign(p));
}

/** The GPT type GUID of Linux's file system data partitions, 0FC63DAF-8483-4772-8E79-3D69D8477DE4, as stored. */
static const uint8_t guid_linux_data[16] = {0xAF, 0x3D, 0xC6, 0x0F, 0x83, 0x84, 0x72, 0x47,
                                            0x8E, 0x79, 0x3D, 0x69, 0xD8, 0x47, 0x7D, 0xE4};

/**
 * True for a partition of another system: Linux's (MBR type 0x83, GPT Linux file system data), and the types shared
 * with FAT and exFAT that hold a file system DOS64 has not built in, such as NTFS or ext4. Such a partition gets a
 * letter only when an installable file system takes its volume (D392).
 */
static bool other_system(block_device *p)
{
    if(!p->parent || is_efi_system(p)) return false;

    if(p->partition_type == PART_TYPE_GPT)
        return !base_memcmp(p->partition_guid, guid_linux_data, 16) ||
               (!base_memcmp(p->partition_guid, part_guid_basic_data, 16) && foreign(p));

    uint8_t type = part_type_unsecured(p->partition_type);

    return type == 0x83 || (type == 0x07 && foreign(p));
}

static bool assigned(const block_device *device)
{
    for(int i = 0; i < DRIVE_COUNT; i++)
        if(drives[i].kind != DRIVE_SUBST && drives[i].device == device) return true;

    return false;
}

int drives_add(drive_kind kind, block_device *device, int limit)
{
    // A floppy-like drive takes A: or B: when one is free, as floppy drives do (D069).
    for(int i = 0; kind == DRIVE_FLOPPY && i < 2 && i < limit; i++)
        if(drives[i].kind == DRIVE_NONE)
        {
            drives[i] = (drive){.kind = kind, .device = device};
            lost[i]   = false;
            return i;
        }

    for(int i = 2; i < DRIVE_COUNT && i < limit; i++)
        if(drives[i].kind == DRIVE_NONE)
        {
            drives[i] = (drive){.kind = kind, .device = device};
            lost[i]   = false;
            return i;
        }

    return -1;
}

int drives_add_like(int index)
{
    const drive *d = drives_get(index);

    if(!d || !d->device || d->kind == DRIVE_SUBST || d->kind == DRIVE_NETWORK) return -1;

    for(int i = 2; i < DRIVE_COUNT; i++)
        if(drives[i].kind == DRIVE_NONE)
        {
            drives[i] = (drive){.kind = d->kind, .device = d->device};
            lost[i]   = false;
            return i;
        }

    return -1;
}

int drives_add_network(int index, const char *unc)
{
    if(index < 0)
        for(index = DRIVE_COUNT - 1; index >= 2 && drives[index].kind != DRIVE_NONE; index--) {}

    if(index < 2 || index >= DRIVE_COUNT || drives[index].kind != DRIVE_NONE ||
       base_strlen(unc) >= sizeof(drives[index].path))
        return -1;

    drives[index] = (drive){.kind = DRIVE_NETWORK};
    lost[index]   = false;
    base_strlcpy(drives[index].path, unc, sizeof(drives[index].path));
    klog("drives", "%c: is %s", 'A' + index, unc);
    return index;
}

bool drives_remove_network(int index)
{
    if(index < 0 || index >= DRIVE_COUNT || drives[index].kind != DRIVE_NETWORK) return false;

    klog("drives", "%c: is %s no more", 'A' + index, drives[index].path);
    base_memset(&drives[index], 0, sizeof(drives[index]));
    return true;
}

bool drives_subst(int index, int host, const char *path)
{
    const drive *h = drives_get(host);

    if(index < 0 || index >= DRIVE_COUNT || drives[index].kind != DRIVE_NONE || !h || h->kind == DRIVE_SUBST ||
       path[0] != '\\' || base_strlen(path) >= sizeof(drives[index].path))
        return false;

    drives[index] = (drive){.kind = DRIVE_SUBST, .device = h->device, .host = host};
    lost[index]   = false;
    base_strlcpy(drives[index].path, path, sizeof(drives[index].path));
    klog("drives", "%c: is %c:%s", 'A' + index, 'A' + host, path);
    return true;
}

bool drives_subst_move(int index, const char *path)
{
    if(index < 0 || index >= DRIVE_COUNT || drives[index].kind != DRIVE_SUBST || path[0] != '\\' ||
       base_strlen(path) >= sizeof(drives[index].path))
        return false;

    base_strlcpy(drives[index].path, path, sizeof(drives[index].path));
    return true;
}

bool drives_unsubst(int index)
{
    if(index < 0 || index >= DRIVE_COUNT || drives[index].kind != DRIVE_SUBST) return false;

    base_memset(&drives[index], 0, sizeof(drives[index]));
    return true;
}

/** Usable partitions of @p disk, in table order, of the kind asked for. */
static block_device *next_partition(block_device *disk, bool logical, block_device *after)
{
    block_device *best = NULL;

    for(uint32_t i = 0; i < block_count(); i++)
    {
        block_device *p = block_get(i);

        if(p->parent != disk || p->partition_logical != logical || !usable(p) || assigned(p)) continue;

        if(after && p->partition_number <= after->partition_number) continue;

        if(!best || p->partition_number < best->partition_number) best = p;
    }

    return best;
}

/** The partition DOS would call C: on this disk: the active usable primary partition, or else the first. */
static block_device *first_primary(block_device *disk)
{
    if(disk->whole_volume) return assigned(disk) ? NULL : disk;

    for(uint32_t i = 0; i < block_count(); i++)
    {
        block_device *p = block_get(i);

        if(p->parent == disk && !p->partition_logical && p->partition_active && usable(p) && !assigned(p)) return p;
    }

    return next_partition(disk, false, NULL);
}

static uint64_t get64(const uint8_t *p)
{
    uint64_t v;

    base_memcpy(&v, p, 8);

    return v;
}

/** Finds the volume a UEFI device path the loader passed points to. */
static block_device *find_volume(const uint8_t *path, uint32_t size)
{
    for(uint32_t at = 0; at + 4 <= size;)
    {
        uint8_t  type    = path[at];
        uint8_t  subtype = path[at + 1];
        uint16_t length  = (uint16_t)(path[at + 2] | path[at + 3] << 8);

        if(length < 4 || at + length > size || type == 0x7F) break;

        // Media device path, hard drive: partition number, start, size, signature, MBR type, signature type.
        if(type == 4 && subtype == 1 && length >= 42)
        {
            uint64_t       start     = get64(path + at + 8);
            uint64_t       sectors   = get64(path + at + 16);
            const uint8_t *signature = path + at + 24;
            uint8_t        kind      = path[at + 41];
            uint32_t       mbr;

            base_memcpy(&mbr, signature, 4);

            for(uint32_t i = 0; i < block_count(); i++)
            {
                block_device *d = block_get(i);

                if(!d->parent || d->first_sector != start || d->sectors != sectors) continue;

                if((kind == 1 && d->parent->mbr_signature == mbr) ||
                   (kind == 2 && !base_memcmp(d->partition_unique, signature, 16)))
                    return d;
            }
        }

        // Media device path, CD-ROM: the El Torito boot image of a disc.
        if(type == 4 && subtype == 2)
            for(uint32_t i = 0; i < block_count(); i++)
                if(block_get(i)->kind == BLOCK_CDROM) return block_get(i);

        at += length;
    }

    return NULL;
}

static const char *kind_name(drive_kind kind)
{
    switch(kind)
    {
        case DRIVE_FLOPPY:
            return "floppy";
        case DRIVE_FIXED:
            return "fixed";
        case DRIVE_CDROM:
            return "CD-ROM";
        case DRIVE_RAM:
            return "RAM disk";
        case DRIVE_NETWORK:
            return "network";
        case DRIVE_SUBST:
            return "SUBST";
        default:
            return "none";
    }
}

void drives_init(void)
{
    int next = 0;

    base_memset(drives, 0, sizeof(drives));
    boot_volume   = find_volume(boot_info->boot_device_path, boot_info->boot_device_path_size);
    loader_volume = find_volume(boot_info->loader_device_path, boot_info->loader_device_path_size);
    security_init(boot_volume);

    for(uint32_t i = 0; i < block_count() && next < 2; i++)
        if(block_get(i)->kind == BLOCK_FLOPPY) drives[next++] = (drive){DRIVE_FLOPPY, block_get(i)};

    // A single floppy drive is both A: and B:, as in DOS; the VFS asks for each letter's diskette in turn.
    if(next == 1) drives[1] = (drive){.kind = DRIVE_FLOPPY, .device = drives[0].device, .host = 0};

    next = 2;

    // C: is the drive DOS64 started from, unless that is a floppy, which keeps its A: or B: (D039).
    if(boot_volume && !assigned(boot_volume) && (!boot_volume->parent || usable(boot_volume)))
        drives[next++] = (drive){boot_volume->kind == BLOCK_CDROM ? DRIVE_CDROM
                                 : boot_volume->kind == BLOCK_RAM ? DRIVE_RAM
                                                                  : DRIVE_FIXED,
                                 boot_volume};

    for(uint32_t i = 0; i < block_count() && next < DRIVE_COUNT; i++)
    {
        block_device *disk = block_get(i);
        block_device *p    = disk->kind == BLOCK_DISK ? first_primary(disk) : NULL;

        if(p) drives[next++] = (drive){DRIVE_FIXED, p};
    }

    for(uint32_t i = 0; i < block_count() && next < DRIVE_COUNT; i++)
    {
        block_device *disk = block_get(i);

        if(disk->kind != BLOCK_DISK) continue;

        for(block_device *p = next_partition(disk, true, NULL); p && next < DRIVE_COUNT;
            p               = next_partition(disk, true, p))
            drives[next++] = (drive){DRIVE_FIXED, p};
    }

    for(uint32_t i = 0; i < block_count() && next < DRIVE_COUNT; i++)
    {
        block_device *disk = block_get(i);

        if(disk->kind != BLOCK_DISK) continue;

        for(block_device *p = next_partition(disk, false, NULL); p && next < DRIVE_COUNT;
            p               = next_partition(disk, false, p))
            drives[next++] = (drive){DRIVE_FIXED, p};
    }

    for(uint32_t i = 0; i < block_count() && next < DRIVE_COUNT; i++)
        if(block_get(i)->kind == BLOCK_CDROM && !assigned(block_get(i)))
            drives[next++] = (drive){DRIVE_CDROM, block_get(i)};

    for(uint32_t i = 0; i < block_count() && next < DRIVE_COUNT; i++)
        if(block_get(i)->kind == BLOCK_RAM && !assigned(block_get(i)))
            drives[next++] = (drive){DRIVE_RAM, block_get(i)};

    for(int i = 0; i < DRIVE_COUNT; i++)
        if(boot_volume && drives[i].device == boot_volume) boot_drive = i;

    for(int i = 0; i < DRIVE_COUNT; i++)
    {
        const drive *d = drives_get(i);

        if(!d || !d->device) continue;

        klog("drives", "%c: %s, %s, %llu MiB%s", 'A' + i, d->device->name, kind_name(d->kind),
             (unsigned long long)(d->device->sectors * d->device->sector_size >> 20),
             i == boot_drive ? ", boot drive" : "");
    }

    if(boot_drive < 0) klog("drives", "the boot drive was not found");

    ready = true;
}

/** Gives @p device the next free letter from C:, and logs it. */
static void give(drive_kind kind, block_device *device)
{
    int index = drives_add(kind, device, DRIVE_COUNT);

    if(index < 0)
        klog("drives", "%s: no drive letter is free", device->name);
    else
        klog("drives", "%c: %s, %s, %llu MiB", 'A' + index, device->name, kind_name(kind),
             (unsigned long long)(device->sectors * device->sector_size >> 20));
}

void drives_attach(block_device *disk)
{
    // A disk removed safely waits to be unplugged; plugged in again, it is a new device.
    if(!ready || disk->ejected) return;

    if(disk->kind == BLOCK_CDROM)
    {
        if(!assigned(disk)) give(DRIVE_CDROM, disk);

        return;
    }

    // Floppy drives take A: or B: when one is free, as a USB floppy drive plugged in later does.
    if(disk->kind == BLOCK_FLOPPY)
    {
        if(assigned(disk)) return;

        for(int i = 0; i < 2; i++)
            if(drives[i].kind == DRIVE_NONE)
            {
                drives[i] = (drive){.kind = DRIVE_FLOPPY, .device = disk};
                klog("drives", "%c: %s, floppy", 'A' + i, disk->name);
                return;
            }

        give(DRIVE_FLOPPY, disk);
        return;
    }

    // In DOS's order: the first primary partition, then the logical drives, then the other primaries.
    block_device *p = first_primary(disk);

    if(p) give(DRIVE_FIXED, p);

    for(p = next_partition(disk, true, NULL); p; p = next_partition(disk, true, p)) give(DRIVE_FIXED, p);

    for(p = next_partition(disk, false, NULL); p; p = next_partition(disk, false, p)) give(DRIVE_FIXED, p);

    // Then its partitions of other systems, which an installable file system loaded may read (D392).
    vfs_mount_other_systems(disk);
}

void drives_offer_other_systems(block_device *disk, bool (*takes)(int index))
{
    if(!ready) return;

    for(uint32_t i = 0; i < block_count(); i++)
    {
        block_device *p = block_get(i);

        if((disk && p->parent != disk) || p->ejected || (p->parent && p->parent->ejected) || assigned(p) ||
           !other_system(p))
            continue;

        int index = drives_add(DRIVE_FIXED, p, DRIVE_COUNT);

        if(index < 0)
        {
            klog("drives", "%s: no drive letter is free", p->name);
            return;
        }

        if(takes(index))
        {
            klog("drives", "%c: %s, %s, %llu MiB, another system's partition", 'A' + index, p->name,
                 kind_name(DRIVE_FIXED), (unsigned long long)(p->sectors * p->sector_size >> 20));
            continue;
        }

        drives[index] = (drive){0};
    }
}

void drives_detach(block_device *disk)
{
    for(int i = 0; i < DRIVE_COUNT; i++)
    {
        if(drives[i].kind == DRIVE_NONE || drives[i].kind == DRIVE_SUBST ||
           (drives[i].device != disk && drives[i].device->parent != disk))
            continue;

        // SUBST drives on it go with it.
        for(int j = 0; j < DRIVE_COUNT; j++)
            if(drives[j].kind == DRIVE_SUBST && drives[j].host == i)
            {
                vfs_drive_gone(j);
                base_memset(&drives[j], 0, sizeof(drives[j]));
            }

        klog("drives", "%c: %s is gone", 'A' + i, drives[i].device->name);
        vfs_drive_gone(i);
        base_memset(&drives[i], 0, sizeof(drives[i]));

        // Pulled out, not removed safely: the letter answers "Not ready" until the disk, or another, takes it.
        lost[i] = !disk->ejected;
    }
}

block_device *drives_parse(const char *text)
{
    char letter = (char)base_toupper((unsigned char)text[0]);

    if(letter >= 'A' && letter <= 'Z' && (text[1] == '\0' || (text[1] == ':' && text[2] == '\0')))
    {
        const drive *d = drives_get(letter - 'A');

        // A SUBST drive is a directory, not a volume of its own.
        return d && d->kind != DRIVE_SUBST && d->kind != DRIVE_NETWORK ? d->device : NULL;
    }

    return block_find(text);
}