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
 * @file sys.c
 * @brief SYS: copies the DOS64 system files to a volume so that it starts DOS64, and manages its UEFI boot entry.
 *
 * The system is the kernel, \DOS64.SYS, and the shell, \COMMAND.COM, which go on the volume, and the loader,
 * \EFI\BOOT\BOOTX64.EFI, which goes on the EFI System partition of the volume's disk. EFI System partitions have no
 * drive letter (D039), so SYS reaches them through the drive IOCTLs of their disk and lib/fs, and formats an empty one
 * first. A FAT volume on a disk without one gets the loader itself; an exFAT volume, which the firmware cannot read,
 * needs one. SYS then creates or updates the volume's Boot#### entry, which /DEFAULT puts first.
 */

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <efiboot/efiboot.h>
#include <fs/format.h>
#include <fs/fs.h>
#include <nls/dbcsfile.h>
#include <part/part.h>

#define MAX_PARTITIONS 256

static const char *const system_files[] = {"DOS64.SYS", "COMMAND.COM"};

static void out(const char *format, ...) __attribute__((format(printf, 1, 2)));

static void out(const char *format, ...)
{
    va_list arguments;

    va_start(arguments, format);
    vprintf(format, arguments);
    va_end(arguments);
    fflush(stdout);
}

// ----- Files through DOS64

/** The drive DOS64's system comes from: COMSPEC's, else the first holding \DOS64.SYS. */
static char source_drive(void)
{
    const char *comspec = getenv("COMSPEC");
    char        path[16];

    if(comspec && isalpha((unsigned char)comspec[0]) && comspec[1] == ':')
    {
        snprintf(path, sizeof(path), "%c:\\DOS64.SYS", toupper((unsigned char)comspec[0]));

        if(dos64_get_attributes(path) >= 0) return path[0];
    }

    for(char d = 'C'; d <= 'Z'; d++)
    {
        snprintf(path, sizeof(path), "%c:\\DOS64.SYS", d);

        if(dos64_get_attributes(path) >= 0) return d;
    }

    return 0;
}

/** A whole file, from malloc; NULL when it cannot be read. */
static uint8_t *read_file(const char *path, size_t *size)
{
    FILE *in = fopen(path, "rb");

    if(!in) return NULL;

    size_t   capacity = 256 * 1024, used = 0, got;
    uint8_t *data = malloc(capacity);

    while(data && (got = fread(data + used, 1, capacity - used, in)) > 0)
    {
        used += got;

        if(used == capacity)
        {
            uint8_t *bigger = realloc(data, capacity *= 2);

            if(!bigger)
            {
                free(data);
                data = NULL;
            }
            else
                data = bigger;
        }
    }

    fclose(in);
    *size = used;
    return data;
}

static bool write_file(const char *path, const uint8_t *data, size_t size)
{
    // The target may be read-only, as other systems leave their files.
    dos64_set_attributes(path, 0);

    FILE *output = fopen(path, "wb");
    bool  ok     = output && fwrite(data, 1, size, output) == size;

    if(output && fclose(output) != 0) ok = false;

    if(!ok) out("Unable to write %s: is the disk full?\n", path);

    return ok;
}

static bool copy_file(const char *from, const char *to)
{
    size_t   size;
    uint8_t *data = read_file(from, &size);

    if(!data)
    {
        out("Unable to read %s\n", from);
        return false;
    }

    bool ok = write_file(to, data, size);

    free(data);
    return ok;
}

// ----- Partitions and the EFI System partition, through the drive IOCTLs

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

static part_entry entries[MAX_PARTITIONS];

/**
 * Finds the partition of @p disk starting at @p first, or with @p first 0 its EFI System partition. Fills @p where for
 * its boot entry. False when there is none.
 */
static bool find_partition(uint8_t disk, uint64_t first, efiboot_partition *where, uint32_t *sector_size)
{
    dos64_disk_info info;
    part_table      table;
    disk_area       whole = {disk, 0, 0};

    if(dos64_ioctl(disk, DOS64_IOCTL_DISK_INFO, (uint64_t)&info) < 0) return false;

    *sector_size = info.sector_size;

    if(part_scan(read_disk, &whole, info.sector_size, info.sectors, &table, entries, MAX_PARTITIONS) != PART_OK &&
       table.scheme == PART_SCHEME_NONE)
        return false;

    for(uint32_t i = 0; i < table.count; i++)
    {
        const part_entry *e = &entries[i];
        bool efi = e->type == PART_TYPE_GPT ? !memcmp(e->type_guid, part_guid_efi_system, 16) : e->type == 0xEF;

        if(first ? e->first != first : !efi) continue;

        memset(where, 0, sizeof(*where));
        where->number  = e->number;
        where->first   = e->first;
        where->sectors = e->sectors;
        where->gpt     = table.scheme == PART_SCHEME_GPT;

        if(where->gpt)
            memcpy(where->signature, e->unique_guid, 16);
        else
            memcpy(where->signature, &table.mbr_signature, 4);

        return true;
    }

    return false;
}

static const char *program_path = "";  ///< argv[0], beside which DBCS.SYS is.

/** The active code page, which short names are read and written in (D052); NULL leaves them in 437. */
static const nls_codepage *active_codepage(void)
{
    int64_t codepage = dos64_syscall(DOS64_SYS_NLS_GET_CODEPAGE, 0, 0, 0, 0, 0, 0);

    if(codepage <= 0) return NULL;

    // A double-byte code page's pairs, from the DBCS.SYS beside the program, as the kernel has them (D056).
    nls_dbcs_load_beside(program_path, (uint16_t)codepage);

    return nls_codepage_find((uint16_t)codepage);
}

/** Mounts the FAT volume of an EFI System partition, formatting it first with @p format when it has none. */
static fs_volume *mount_efi(disk_area *area, uint32_t sector_size, bool format)
{
    fs_device  device = {.sector_size = sector_size,
                         .sectors     = area->sectors,
                         .read        = read_disk,
                         .write       = write_disk,
                         .context     = area,
                         .allocate    = malloc,
                         .free        = free,
                         .now         = now,
                         .codepage    = active_codepage()};
    fs_volume *volume;
    fs_status  status = fs_mount(&device, (const fs_driver *const[]){&fs_fat_driver, NULL}, &volume);

    if(status == FS_NOT_FS && format)
    {
        fs_fat_format_options options = {.label = "EFI", .hidden = area->first, .media = 0xF8, .drive = 0x80};

        out("Formatting the EFI System partition\n");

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

/** Writes the loader to \EFI\BOOT\BOOTX64.EFI on @p volume, replacing it. */
static bool write_loader(fs_volume *volume, const uint8_t *data, size_t size)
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

/** Reads \EFI\BOOT\BOOTX64.EFI from @p volume. */
static uint8_t *read_loader(fs_volume *volume, size_t *size)
{
    const fs_driver *d = volume->driver;
    fs_entry         entry;
    fs_file         *handle;
    size_t           done;

    if(fs_walk(volume, "\\EFI\\BOOT\\BOOTX64.EFI", &entry) != FS_OK || d->file_open(volume, &entry, &handle) != FS_OK)
        return NULL;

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

/** The loader: on the source drive, or else on the EFI System partition of its disk. */
static uint8_t *find_loader(char source, const char *prefix, size_t *size)
{
    char path[300];

    snprintf(path, sizeof(path), "%sEFI\\BOOT\\BOOTX64.EFI", prefix);

    uint8_t *data = read_file(path, size);

    if(data) return data;

    dos64_disk_info   info;
    efiboot_partition efi;
    uint32_t          sector_size;

    if(dos64_ioctl(source - 'A' + 1, DOS64_IOCTL_DISK_INFO, (uint64_t)&info) < 0 ||
       !find_partition(info.disk, 0, &efi, &sector_size))
        return NULL;

    disk_area  area   = {info.disk, efi.first, efi.sectors};
    fs_volume *volume = mount_efi(&area, sector_size, false);

    if(!volume) return NULL;

    data = read_loader(volume, size);
    fs_unmount(volume);
    return data;
}

// ----- SYS

static void usage(void)
{
    out("Copies the DOS64 system files to a disk, so that it starts DOS64, and manages\n"
        "UEFI boot entries.\n\n"
        "SYS [drive1:][path] drive2: [/DEFAULT] [/NOBOOT]\n"
        "SYS /LIST\n"
        "SYS /DEFAULT:nnnn\n\n"
        "  [drive1:][path]  Where the system files are: the drive DOS64 started from\n"
        "                   when not given.\n"
        "  drive2:          The drive to copy them to.\n"
        "  /DEFAULT         Makes the drive's boot entry the one the firmware starts\n"
        "                   first.\n"
        "  /NOBOOT          Leaves the UEFI boot entries alone.\n"
        "  /LIST            Lists the UEFI boot entries.\n"
        "  /DEFAULT:nnnn    Makes boot entry Boot nnnn the one the firmware starts\n"
        "                   first.\n\n"
        "The loader goes on the EFI System partition of the drive's disk, which SYS\n"
        "formats when it is empty. An exFAT drive needs one; FDISK /ESP creates it.\n");
}

int main(int argc, char **argv)
{
    char source_path[256] = "", target = 0;
    bool make_default = false, no_boot = false;

    if(argc) program_path = argv[0];

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(!strcmp(a, "/?"))
        {
            usage();
            return 0;
        }

        if(!dos64_stricmp(a, "/LIST"))
        {
            efiboot_list();
            return 0;
        }

        if(!dos64_strnicmp(a, "/DEFAULT:", 9))
        {
            uint16_t number = (uint16_t)strtoul(a + 9, NULL, 16);

            if(!efiboot_set_default(number))
            {
                out("There is no boot entry Boot%04X\n", number);
                return 1;
            }

            out("Boot%04X is now the default boot entry\n", number);
            return 0;
        }

        if(!dos64_stricmp(a, "/DEFAULT"))
            make_default = true;
        else if(!dos64_stricmp(a, "/NOBOOT"))
            no_boot = true;
        else if(a[0] == '/')
        {
            out("Invalid switch - %s\n", a);
            return 1;
        }
        else if(isalpha((unsigned char)a[0]) && a[1] == ':' && !a[2] &&
                (target || i == argc - 1 || argv[i + 1][0] == '/'))
            target = (char)toupper((unsigned char)a[0]);
        else
            snprintf(source_path, sizeof(source_path), "%s", a);
    }

    if(!target)
    {
        out("Required parameter missing\n");
        return 1;
    }

    // Where the files come from: a drive, or a drive and a directory.
    char source = source_path[0] ? (char)toupper((unsigned char)source_path[0]) : source_drive();
    char prefix[260];

    if(!source)
    {
        out("No system on default drive\n");
        return 1;
    }

    if(source_path[0] && source_path[1] == ':' && source_path[2])
        snprintf(prefix, sizeof(prefix), "%s%s", source_path, source_path[strlen(source_path) - 1] == '\\' ? "" : "\\");
    else
        snprintf(prefix, sizeof(prefix), "%c:\\", source);

    dos64_disk_info  volume;
    dos64_drive_info drive;

    if(dos64_get_drive_info(target - 'A' + 1, &drive) >= 0 &&
       (drive.flags & (DOS64_DRIVE_FLAG_SUBST | DOS64_DRIVE_FLAG_ASSIGNED)))
    {
        out("Cannot SYS to a SUBSTed or ASSIGNed drive\n");
        return 1;
    }

    if(dos64_ioctl(target - 'A' + 1, DOS64_IOCTL_DISK_INFO, (uint64_t)&volume) < 0 ||
       dos64_get_drive_info(target - 'A' + 1, &drive) < 0)
    {
        out("Invalid drive specification, or the drive is not formatted\n");
        return 1;
    }

    if(volume.read_only || volume.kind == DOS64_DRIVE_CDROM)
    {
        out("Cannot transfer the system to a read-only drive\n");
        return 1;
    }

    if(target == source && !source_path[0])
    {
        out("Cannot transfer the system to the drive it comes from\n");
        return 1;
    }

    // Where the loader goes: the disk's EFI System partition, or the volume itself when it is FAT and there is none.
    efiboot_partition loader_place;
    uint32_t          sector_size;
    bool              exfat = !dos64_stricmp(drive.filesystem, "exFAT");
    bool              esp   = find_partition(volume.disk, 0, &loader_place, &sector_size);

    if(!esp && exfat)
    {
        out("An exFAT drive needs an EFI System partition on the same disk for the loader:\n"
            "create one with FDISK /ESP.\n");
        return 1;
    }

    size_t   loader_size;
    uint8_t *loader = find_loader(source, prefix, &loader_size);

    if(!loader)
    {
        out("Unable to find the loader, \\EFI\\BOOT\\BOOTX64.EFI\n");
        return 1;
    }

    for(size_t i = 0; i < sizeof(system_files) / sizeof(system_files[0]); i++)
    {
        char from[300], to[32];

        snprintf(from, sizeof(from), "%s%s", prefix, system_files[i]);
        snprintf(to, sizeof(to), "%c:\\%s", target, system_files[i]);

        if(!copy_file(from, to)) return 1;
    }

    if(esp)
    {
        disk_area  area = {volume.disk, loader_place.first, loader_place.sectors};
        fs_volume *efi  = mount_efi(&area, sector_size, true);
        bool       ok   = efi && write_loader(efi, loader, loader_size);

        if(efi) fs_unmount(efi);

        if(!ok)
        {
            out("Unable to write the loader on the EFI System partition\n");
            return 1;
        }
    }
    else
    {
        char directory[16], path[32];

        snprintf(directory, sizeof(directory), "%c:\\EFI", target);
        dos64_mkdir(directory);
        snprintf(directory, sizeof(directory), "%c:\\EFI\\BOOT", target);
        dos64_mkdir(directory);
        snprintf(path, sizeof(path), "%c:\\EFI\\BOOT\\BOOTX64.EFI", target);

        if(!write_file(path, loader, loader_size)) return 1;

        // A disk without a partition table has no partition for a boot entry to name.
        if(!volume.first_sector || !find_partition(volume.disk, volume.first_sector, &loader_place, &sector_size))
            no_boot = true;
    }

    free(loader);
    out("System transferred\n");

    if(no_boot) return 0;

    // The entry the firmware starts it from, named after the volume.
    char     description[80];
    uint16_t number;

    snprintf(description, sizeof(description), drive.label[0] ? "DOS64 (%s)" : "DOS64", drive.label);

    if(!efiboot_install(&loader_place, description, make_default, &number))
    {
        out("Unable to write the UEFI boot entry\n");
        return 1;
    }

    out("UEFI boot entry Boot%04X, \"%s\"%s\n", number, description, make_default ? ", is now the default" : "");
    return 0;
}