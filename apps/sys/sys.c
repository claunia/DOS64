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
 * @brief SYS: copies the DOS64 system files to a volume, so that it starts DOS64.
 *
 * The system is the loader, \EFI\BOOT\BOOTX64.EFI, the kernel, \DOS64.SYS, and the shell, \COMMAND.COM. On a FAT
 * volume all three go on it, where the firmware finds the loader. The firmware cannot read exFAT, so for an exFAT
 * volume the loader goes on the EFI System partition of the same disk, which SYS formats first when it is empty; the
 * loader then finds the exFAT volume holding \DOS64.SYS.
 */

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <dos64/dos64.h>
#include <part/part.h>

static const char *const system_files[] = {"DOS64.SYS", "COMMAND.COM"};

static const char loader[] = "EFI\\BOOT\\BOOTX64.EFI";

static void out(const char *format, ...) __attribute__((format(printf, 1, 2)));

static void out(const char *format, ...)
{
    va_list arguments;

    va_start(arguments, format);
    vprintf(format, arguments);
    va_end(arguments);
    fflush(stdout);
}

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

/** Copies @p from to @p to, replacing it, without its read-only, hidden or system attributes. */
static bool copy_file(const char *from, const char *to)
{
    FILE *in = fopen(from, "rb");

    if(!in)
    {
        out("Unable to read %s\n", from);
        return false;
    }

    // The target may be read-only, as other systems leave their files.
    dos64_set_attributes(to, 0);

    FILE *output = fopen(to, "wb");

    if(!output)
    {
        fclose(in);
        out("Unable to write %s\n", to);
        return false;
    }

    static char buffer[64 * 1024];
    size_t      got;
    bool        ok = true;

    while(ok && (got = fread(buffer, 1, sizeof(buffer), in)) > 0) ok = fwrite(buffer, 1, got, output) == got;

    fclose(in);

    if(fclose(output) != 0) ok = false;

    if(!ok) out("Unable to write %s: is the disk full?\n", to);

    return ok;
}

/** Copies the loader to the root of @p drive, making \EFI\BOOT when it is not there. */
static bool copy_loader(char source, char drive)
{
    char from[64], to[64], directory[16];

    snprintf(directory, sizeof(directory), "%c:\\EFI", drive);
    dos64_mkdir(directory);
    snprintf(directory, sizeof(directory), "%c:\\EFI\\BOOT", drive);
    dos64_mkdir(directory);
    snprintf(from, sizeof(from), "%c:\\%s", source, loader);
    snprintf(to, sizeof(to), "%c:\\%s", drive, loader);

    return copy_file(from, to);
}

// ----- The EFI System partition of a disk

static bool read_disk(void *context, uint64_t sector, uint32_t count, void *buffer)
{
    dos64_sector_request request = {.sector = sector, .count = count, .buffer = buffer};

    return dos64_ioctl(*(uint8_t *)context, DOS64_IOCTL_READ_SECTORS, (uint64_t)&request) >= 0;
}

/** The drive letter of the EFI System partition on the disk of @p volume, or 0 when it has none. */
static char efi_partition(const dos64_disk_info *volume)
{
    dos64_disk_info   disk;
    part_table        table;
    static part_entry entries[256];
    uint8_t           number = volume->disk;

    if(dos64_ioctl(number, DOS64_IOCTL_DISK_INFO, (uint64_t)&disk) < 0) return 0;

    if(part_scan(read_disk, &number, disk.sector_size, disk.sectors, &table, entries, 256) != PART_OK &&
       table.scheme == PART_SCHEME_NONE)
        return 0;

    for(uint32_t i = 0; i < table.count; i++)
    {
        const part_entry *e = &entries[i];
        bool efi = e->type == PART_TYPE_GPT ? !memcmp(e->type_guid, part_guid_efi_system, 16) : e->type == 0xEF;

        if(!efi) continue;

        // Its letter: the volume on the same disk that starts there.
        for(int drive = 1; drive <= 26; drive++)
        {
            dos64_disk_info info;

            if(dos64_ioctl(drive, DOS64_IOCTL_DISK_INFO, (uint64_t)&info) >= 0 && info.disk == number &&
               info.first_sector == e->first)
                return (char)('A' + drive - 1);
        }
    }

    return 0;
}

/** Formats an empty EFI System partition as FAT, with FORMAT. */
static bool format_efi(char source, char drive)
{
    char path[64], line[48];

    snprintf(path, sizeof(path), "%c:\\DOS64\\FORMAT.EXE", source);
    snprintf(line, sizeof(line), "%c: /Q /V:EFI /AUTOTEST", drive);
    out("Formatting the EFI System partition, %c:\n", drive);

    int64_t code = dos64_exec(path, line, NULL, 0);

    return code >= 0 && !(code & 0xFF);
}

// ----- SYS

static void usage(void)
{
    out("Copies the DOS64 system files to a disk, so that it starts DOS64.\n\n"
        "SYS [drive1:][path] drive2:\n\n"
        "  [drive1:][path]  Where the system files are: the drive DOS64 started from when not given.\n"
        "  drive2:          The drive to copy them to.\n\n"
        "On an exFAT drive, the loader goes on the disk's EFI System partition, which FDISK /ESP creates.\n");
}

int main(int argc, char **argv)
{
    char source_path[256] = "", target = 0;

    for(int i = 1; i < argc; i++)
    {
        if(!strcmp(argv[i], "/?"))
        {
            usage();
            return 0;
        }

        if(argv[i][0] == '/')
        {
            out("Invalid switch - %s\n", argv[i]);
            return 1;
        }

        // The last argument is the target; one before it is where the files come from.
        if(i == argc - 1 && isalpha((unsigned char)argv[i][0]) && argv[i][1] == ':' && !argv[i][2])
            target = (char)toupper((unsigned char)argv[i][0]);
        else
            snprintf(source_path, sizeof(source_path), "%s", argv[i]);
    }

    if(!target)
    {
        out("Required parameter missing\n");
        return 1;
    }

    // Where the files come from: a drive, or a drive and a directory.
    char source = source_path[0] ? (char)toupper((unsigned char)source_path[0]) : source_drive();
    char from_prefix[260];

    if(!source)
    {
        out("No system on default drive\n");
        return 1;
    }

    if(source_path[0] && source_path[1] == ':' && source_path[2])
        snprintf(from_prefix, sizeof(from_prefix), "%s%s", source_path,
                 source_path[strlen(source_path) - 1] == '\\' ? "" : "\\");
    else
        snprintf(from_prefix, sizeof(from_prefix), "%c:\\", source);

    dos64_disk_info  volume;
    dos64_drive_info drive;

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

    bool exfat = !strcasecmp(drive.filesystem, "exFAT");
    char efi   = exfat ? efi_partition(&volume) : 0;

    if(exfat && !efi)
    {
        out("An exFAT drive needs an EFI System partition on the same disk for the loader:\n"
            "create one with FDISK /ESP.\n");
        return 1;
    }

    for(size_t i = 0; i < sizeof(system_files) / sizeof(system_files[0]); i++)
    {
        char from[300], to[32];

        snprintf(from, sizeof(from), "%s%s", from_prefix, system_files[i]);
        snprintf(to, sizeof(to), "%c:\\%s", target, system_files[i]);

        if(!copy_file(from, to)) return 1;
    }

    // The loader, where the firmware will find it.
    char loader_drive = exfat ? efi : target;

    if(exfat)
    {
        dos64_drive_info efi_info;

        if(dos64_get_drive_info(efi - 'A' + 1, &efi_info) < 0 && !format_efi(source, efi))
        {
            out("Unable to format the EFI System partition\n");
            return 1;
        }
    }

    if(!copy_loader(source, loader_drive)) return 1;

    out("System transferred\n");
    return 0;
}