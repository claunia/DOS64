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
 * The system is the kernel, \DOS64.SYS, read-only, hidden and system as DOS's IO.SYS was, and the shell, \COMMAND.COM,
 * which go on the volume, with the start-up logo, \LOGO.SYS, when the source has one (D271), the volume's file system
 * driver, its mini driver beside DOS64.SYS and its full driver in \DOS64 (D392), and the loader,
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

#define SYSTEM_ATTRIBUTES (DOS64_ATTR_READ_ONLY | DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM)

/** The files of the system, in the root of the volume. */
static const struct
{
    const char *name;
    uint8_t     attributes;
    bool        optional;  ///< Copied when the source has it.
} system_files[] = {
    {  "DOS64.SYS", SYSTEM_ATTRIBUTES, false},
    {"COMMAND.COM",                 0, false},
    {   "LOGO.SYS", SYSTEM_ATTRIBUTES,  true},
};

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
       !efiboot_find_partition(info.disk, 0, &efi, &sector_size))
        return NULL;

    return efiboot_read_loader(info.disk, &efi, sector_size, size);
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

/**
 * Copies the drive's file system driver, which DOS64.SYS needs to read the drive it starts from (D392): its mini
 * driver, read by the loader beside DOS64.SYS, and the full driver, \DOS64\FAT.IFS or \DOS64\EXFAT.IFS, which the mini
 * driver reads when CONFIG.SYS names no other.
 */
static bool copy_file_system(const char *prefix, char target, const dos64_drive_info *drive)
{
    const char *name = !dos64_stricmp(drive->filesystem, "exFAT") ? "EXFAT" : "FAT";
    char        from[300], to[40];

    snprintf(from, sizeof(from), "%s%s.MFS", prefix, name);
    snprintf(to, sizeof(to), "%c:\\%s.MFS", target, name);

    if(!copy_file(from, to)) return false;

    dos64_set_attributes(to, SYSTEM_ATTRIBUTES);

    // The full driver from the source's \DOS64, or from beside its system files.
    snprintf(from, sizeof(from), "%sDOS64\\%s.IFS", prefix, name);

    if(dos64_get_attributes(from) < 0) snprintf(from, sizeof(from), "%s%s.IFS", prefix, name);

    snprintf(to, sizeof(to), "%c:\\DOS64", target);

    if(dos64_get_attributes(to) < 0) dos64_mkdir(to);

    snprintf(to, sizeof(to), "%c:\\DOS64\\%s.IFS", target, name);
    return copy_file(from, to);
}

int main(int argc, char **argv)
{
    char source_path[256] = "", target = 0;
    bool make_default = false, no_boot = false;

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

    // An exFAT drive needs the disk's EFI System partition for its loader, which the firmware cannot read from it.
    efiboot_partition esp;
    uint32_t          sector_size;

    if(!dos64_stricmp(drive.filesystem, "exFAT") && !efiboot_find_partition(volume.disk, 0, &esp, &sector_size))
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

        snprintf(from, sizeof(from), "%s%s", prefix, system_files[i].name);
        snprintf(to, sizeof(to), "%c:\\%s", target, system_files[i].name);

        if(system_files[i].optional && dos64_get_attributes(from) < 0) continue;

        if(!copy_file(from, to)) return 1;

        if(system_files[i].attributes) dos64_set_attributes(to, system_files[i].attributes);
    }

    if(!copy_file_system(prefix, target, &drive)) return 1;

    // The loader where the firmware starts it, and the entry the firmware starts it from, named after the volume.
    efiboot_placed placed;
    efiboot_status status = efiboot_place(target, loader, loader_size, !no_boot, make_default, &placed);

    free(loader);

    if(status == EFIBOOT_LOADER)
    {
        out(placed.esp ? "Unable to write the loader on the EFI System partition\n" : "Unable to write the loader\n");
        return 1;
    }

    out("System transferred\n");

    if(status == EFIBOOT_ENTRY)
    {
        out("Unable to write the UEFI boot entry\n");
        return 1;
    }

    if(!placed.entry) return 0;

    uint16_t    number      = placed.number;
    const char *description = placed.description;

    out("UEFI boot entry Boot%04X, \"%s\"%s\n", number, description, make_default ? ", is now the default" : "");
    return 0;
}