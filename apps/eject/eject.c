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
 * @file eject.c
 * @brief EJECT: removes a disk safely, such as a USB flash drive before it is unplugged.
 *
 * The kernel does the work (DOS64_IOCTL_REMOVE_DISK, D095): it writes out and dismounts every volume on the disk,
 * tells the disk to stop and eject its media, and takes all its drive letters away until it is plugged in again.
 * Without a drive, EJECT lists the disks it can remove.
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <ioctl.h>

static void usage(void)
{
    printf("Removes a disk safely, so that it can be unplugged.\n\n"
           "EJECT [drive:]\n\n"
           "  drive:  A drive on the disk to remove. Every drive on the same disk goes\n"
           "          with it: its files are written out and its letters are freed\n"
           "          until the disk is plugged in again.\n\n"
           "Type EJECT without a drive to list the disks that can be removed.\n\n"
           "A disk unplugged without EJECT keeps its letters, which answer \"Not ready\"\n"
           "until it is plugged in again; EJECT with one of them frees them.\n");
}

/** The disk drive @p drive (1 for A:) is on, or -1 when it is not on one. */
static int disk_of(int drive, dos64_disk_info *info)
{
    memset(info, 0, sizeof(*info));

    return dos64_ioctl(drive, DOS64_IOCTL_DISK_INFO, (uint64_t)(uintptr_t)info) >= 0 ? info->disk : -1;
}

/** Writes the letters of the drives on disk @p disk into @p letters, as "D: E:". Returns how many there are. */
static int letters_on(int disk, char *letters, size_t size)
{
    dos64_disk_info info;
    int             count = 0;

    letters[0] = '\0';

    for(int drive = 1; drive <= 26; drive++)
        if(disk_of(drive, &info) == disk)
        {
            size_t used = strlen(letters);

            snprintf(letters + used, size - used, "%s%c:", count ? " " : "", 'A' + drive - 1);
            count++;
        }

    return count;
}

/** The disk the system started from, where the shell is, or -1. The kernel refuses to remove it in any case. */
static int boot_disk(void)
{
    dos64_disk_info info;
    const char     *comspec = getenv("COMSPEC");

    if(!comspec || !isalpha((unsigned char)comspec[0]) || comspec[1] != ':') return -1;

    return disk_of(toupper((unsigned char)comspec[0]) - 'A' + 1, &info);
}

/** Lists the disks with drive letters, other than the one the system started from. */
static int list(void)
{
    bool seen[256] = {false};
    int  boot = boot_disk(), shown = 0;

    for(int drive = 1; drive <= 26; drive++)
    {
        dos64_disk_info info;
        int             disk = disk_of(drive, &info);
        char            letters[80];

        if(disk < 0 || seen[disk] || disk == boot) continue;

        seen[disk] = true;
        letters_on(disk, letters, sizeof(letters));

        dos64_disk_info whole;

        memset(&whole, 0, sizeof(whole));
        dos64_ioctl(disk, DOS64_IOCTL_DISK_INFO, (uint64_t)(uintptr_t)&whole);

        uint64_t mib = whole.sector_size ? whole.sectors * whole.sector_size / (1024 * 1024) : 0;

        printf("%-8s %-24s %8llu MiB%s\n", whole.name, letters, (unsigned long long)mib,
               whole.removable ? "  removable" : "");
        shown++;
    }

    if(!shown) printf("There is no disk to remove.\n");

    return 0;
}

static int eject(int drive)
{
    dos64_disk_info info;
    int             disk = disk_of(drive, &info);
    char            letters[80];

    if(disk < 0)
    {
        // A disk that was unplugged without EJECT left its letter waiting for it: the kernel gives it up.
        if(dos64_ioctl(drive, DOS64_IOCTL_REMOVE_DISK, 0) >= 0)
        {
            printf("Drive %c: was on a disk that is already unplugged: its letter is freed.\n", 'A' + drive - 1);
            return 0;
        }

        printf("Drive %c: is not on a disk that can be removed.\n", 'A' + drive - 1);
        return 1;
    }

    if(disk == boot_disk())
    {
        printf("Drive %c: is on the disk DOS64 started from, which cannot be removed.\n", 'A' + drive - 1);
        return 1;
    }

    letters_on(disk, letters, sizeof(letters));

    int64_t result = dos64_ioctl(drive, DOS64_IOCTL_REMOVE_DISK, 0);

    if(result == -DOS64_E_ACCESS_DENIED)
    {
        printf("%s cannot be removed: files are open on it, or a program is using it.\n", letters);
        return 1;
    }

    if(result < 0)
    {
        printf("%s could not be removed (error %lld).\n", letters, (long long)-result);
        return 1;
    }

    printf("%s %s been removed: the disk can now be unplugged.\n", letters, strchr(letters, ' ') ? "have" : "has");
    return 0;
}

int main(int argc, char **argv)
{
    int drive = 0;

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(!strcmp(a, "/?"))
        {
            usage();
            return 0;
        }

        if(isalpha((unsigned char)a[0]) && (a[1] == '\0' || (a[1] == ':' && a[2] == '\0')) && !drive)
        {
            drive = toupper((unsigned char)a[0]) - 'A' + 1;
            continue;
        }

        printf("Invalid parameter - %s\n", a);
        return 1;
    }

    return drive ? eject(drive) : list();
}