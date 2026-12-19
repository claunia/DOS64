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
 * @file esp.c
 * @brief The loader on the EFI System partition, which SYS and PKG write: finding the partition through the disk's
 * table, reading and writing \EFI\BOOT\BOOTX64.EFI on it with lib/fs through the drive IOCTLs, and putting the loader
 * where the firmware starts it, with its boot entry.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <efiboot/efiboot.h>
#include <fs/format.h>
#include <fs/fs.h>
#include <part/part.h>

#define MAX_PARTITIONS 256
#define LOADER_PATH    "\\EFI\\BOOT\\BOOTX64.EFI"

typedef struct
{
    uint8_t  disk;   ///< DOS64_DISK_FIRST and up.
    uint64_t first;  ///< Where the partition starts, for the fs_device over it.
    uint64_t sectors;
} disk_area;

static bool read_disk(void *context, uint64_t sector, uint32_t count, void *buffer)
{
    const disk_area     *a       = context;
    dos64_sector_request request = {.sector = a->first + sector, .count = count, .buffer = buffer};

    return dos64_ioctl(a->disk, DOS64_IOCTL_READ_SECTORS, (uint64_t)&request) >= 0;
}

static bool write_disk(void *context, uint64_t sector, uint32_t count, const void *buffer)
{
    const disk_area     *a       = context;
    dos64_sector_request request = {.sector = a->first + sector, .count = count, .buffer = (void *)buffer};

    return dos64_ioctl(a->disk, DOS64_IOCTL_WRITE_SECTORS, (uint64_t)&request) >= 0;
}

static void now(fs_time *time)
{
    dos64_time t;

    memset(time, 0, sizeof(*time));

    if(dos64_get_time(&t) >= 0) *time = (fs_time){t.year, t.month, t.day, t.hour, t.minute, t.second, t.hundredths};
}

bool efiboot_find_partition(uint8_t disk, uint64_t first, efiboot_partition *where, uint32_t *sector_size)
{
    dos64_disk_info info;
    part_table      table;
    disk_area       whole   = {disk, 0, 0};
    part_entry     *entries = malloc(MAX_PARTITIONS * sizeof(part_entry));
    bool            found   = false;

    if(!entries) return false;

    if(dos64_ioctl(disk, DOS64_IOCTL_DISK_INFO, (uint64_t)&info) < 0 ||
       (part_scan(read_disk, &whole, info.sector_size, info.sectors, &table, entries, MAX_PARTITIONS) != PART_OK &&
        table.scheme == PART_SCHEME_NONE))
    {
        free(entries);
        return false;
    }

    *sector_size = info.sector_size;

    for(uint32_t i = 0; i < table.count && !found; i++)
    {
        const part_entry *e = &entries[i];
        bool esp = e->type == PART_TYPE_GPT ? !memcmp(e->type_guid, part_guid_efi_system, 16) : e->type == 0xEF;

        if(first ? e->first != first : !esp) continue;

        memset(where, 0, sizeof(*where));
        where->number  = e->number;
        where->first   = e->first;
        where->sectors = e->sectors;
        where->gpt     = table.scheme == PART_SCHEME_GPT;

        if(where->gpt)
            memcpy(where->signature, e->unique_guid, 16);
        else
            memcpy(where->signature, &table.mbr_signature, 4);

        found = true;
    }

    free(entries);
    return found;
}

/** Mounts the FAT volume of an EFI System partition, formatting it first with @p format when it has none. */
static fs_volume *mount_esp(disk_area *area, uint32_t sector_size, bool format)
{
    // Its names are ASCII: the code page does not matter.
    fs_device  device = {.sector_size = sector_size,
                         .sectors     = area->sectors,
                         .read        = read_disk,
                         .write       = write_disk,
                         .context     = area,
                         .allocate    = malloc,
                         .free        = free,
                         .now         = now};
    fs_volume *volume;
    fs_status  status = fs_mount(&device, (const fs_driver *const[]){&fs_fat_driver, NULL}, &volume);

    if(status == FS_NOT_FS && format)
    {
        fs_fat_format_options options = {.label = "EFI", .hidden = area->first, .media = 0xF8, .drive = 0x80};

        if(fs_fat_format(&device, &options) != FS_OK) return NULL;

        status = fs_mount(&device, (const fs_driver *const[]){&fs_fat_driver, NULL}, &volume);
    }

    return status == FS_OK ? volume : NULL;
}

/** Finds or makes @p name in @p directory. */
static fs_status directory_in(fs_volume *volume, fs_entry *directory, const char *name)
{
    fs_entry found;

    if(fs_lookup(volume, directory, name, &found) == FS_OK)
    {
        *directory = found;
        return FS_OK;
    }

    fs_status status = volume->driver->create(volume, directory, name, FS_ATTR_DIRECTORY, &found);

    if(status == FS_OK) *directory = found;

    return status;
}

static bool write_on(fs_volume *volume, const uint8_t *data, size_t size)
{
    const fs_driver *d = volume->driver;
    fs_entry         directory, file;
    fs_file         *handle;
    size_t           done;

    if(d->root(volume, &directory) != FS_OK || directory_in(volume, &directory, "EFI") != FS_OK ||
       directory_in(volume, &directory, "BOOT") != FS_OK)
        return false;

    if(fs_lookup(volume, &directory, "BOOTX64.EFI", &file) != FS_OK &&
       d->create(volume, &directory, "BOOTX64.EFI", FS_ATTR_ARCHIVE, &file) != FS_OK)
        return false;

    if(d->file_open(volume, &file, &handle) != FS_OK) return false;

    bool ok =
        d->file_truncate(handle, 0) == FS_OK && d->file_write(handle, 0, data, size, &done) == FS_OK && done == size;

    d->file_close(handle);

    if(d->flush) d->flush(volume);

    return ok;
}

static uint8_t *read_on(fs_volume *volume, size_t *size)
{
    const fs_driver *d = volume->driver;
    fs_entry         entry;
    fs_file         *handle;
    size_t           done;

    if(fs_walk(volume, LOADER_PATH, &entry) != FS_OK || d->file_open(volume, &entry, &handle) != FS_OK) return NULL;

    uint8_t *data = malloc(entry.size ? entry.size : 1);

    if(data && (d->file_read(handle, 0, data, entry.size, &done) != FS_OK || done != entry.size))
    {
        free(data);
        data = NULL;
    }

    d->file_close(handle);
    *size = entry.size;
    return data;
}

uint8_t *efiboot_read_loader(uint8_t disk, const efiboot_partition *esp, uint32_t sector_size, size_t *size)
{
    disk_area  area   = {disk, esp->first, esp->sectors};
    fs_volume *volume = mount_esp(&area, sector_size, false);

    if(!volume) return NULL;

    uint8_t *data = read_on(volume, size);

    fs_unmount(volume);
    return data;
}

bool efiboot_write_loader(uint8_t disk, const efiboot_partition *esp, uint32_t sector_size, const uint8_t *loader,
                          size_t size)
{
    disk_area  area   = {disk, esp->first, esp->sectors};
    fs_volume *volume = mount_esp(&area, sector_size, true);
    bool       ok     = volume && write_on(volume, loader, size);

    if(volume) fs_unmount(volume);

    return ok;
}

/** Writes the loader in the drive's own \EFI\BOOT, through the file system. */
static bool write_on_drive(char drive, const uint8_t *loader, size_t size)
{
    char path[32];

    snprintf(path, sizeof(path), "%c:\\EFI", drive);
    dos64_mkdir(path);
    snprintf(path, sizeof(path), "%c:\\EFI\\BOOT", drive);
    dos64_mkdir(path);
    snprintf(path, sizeof(path), "%c:%s", drive, LOADER_PATH);
    dos64_set_attributes(path, 0);

    FILE *out = fopen(path, "wb");
    bool  ok  = out && fwrite(loader, 1, size, out) == size;

    if(out && fclose(out) != 0) ok = false;

    return ok;
}

efiboot_status efiboot_place(char drive, const uint8_t *loader, size_t size, bool boot_entry, bool make_default,
                             efiboot_placed *placed)
{
    dos64_disk_info   volume;
    dos64_drive_info  info;
    efiboot_partition place;
    uint32_t          sector_size;

    memset(placed, 0, sizeof(*placed));

    if(dos64_ioctl(drive - 'A' + 1, DOS64_IOCTL_DISK_INFO, (uint64_t)&volume) < 0 ||
       dos64_get_drive_info(drive - 'A' + 1, &info) < 0)
        return EFIBOOT_NOT_A_DRIVE;

    // The loader goes on the disk's EFI System partition, or on the drive itself when it is FAT and there is none.
    placed->esp = efiboot_find_partition(volume.disk, 0, &place, &sector_size);

    if(placed->esp)
    {
        size_t   old_size;
        uint8_t *old = efiboot_read_loader(volume.disk, &place, sector_size, &old_size);

        placed->unchanged = old && old_size == size && !memcmp(old, loader, size);
        free(old);

        if(!placed->unchanged && !efiboot_write_loader(volume.disk, &place, sector_size, loader, size))
            return EFIBOOT_LOADER;
    }
    else
    {
        if(!dos64_stricmp(info.filesystem, "exFAT")) return EFIBOOT_NEEDS_ESP;

        if(!write_on_drive(drive, loader, size)) return EFIBOOT_LOADER;

        // A disk without a partition table has no partition for a boot entry to name.
        if(!volume.first_sector || !efiboot_find_partition(volume.disk, volume.first_sector, &place, &sector_size))
            boot_entry = false;
    }

    if(!boot_entry) return EFIBOOT_OK;

    // The entry the firmware starts it from, named after the volume.
    snprintf(placed->description, sizeof(placed->description), info.label[0] ? "DOS64 (%s)" : "DOS64", info.label);

    if(!efiboot_install(&place, placed->description, make_default, &placed->number)) return EFIBOOT_ENTRY;

    placed->entry = true;
    return EFIBOOT_OK;
}