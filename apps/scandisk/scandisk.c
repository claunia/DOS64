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
 * @file scandisk.c
 * @brief SCANDISK: checks FAT and exFAT volumes as thoroughly as fsck does, area by area.
 *
 * SCANDISK goes through the areas MS-DOS's did, in its order: the boot sector, the file allocation tables, the
 * directory structure, the file system and the free space, and lists the problems of each, from lib/fs's fs_check.
 * Repairs, their undo file, the surface scan and the full-screen interface are the next task of the roadmap; until
 * then SCANDISK checks only, as with /CHECKONLY.
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <dos64/dos64.h>
#include <fs/check.h>

#define MAX_LISTED 64

static const char *const area_names[FS_AREA_COUNT] = {"Boot sector", "File allocation tables", "Directory structure",
                                                      "File system", "Free space"};

typedef struct
{
    int      drive;  ///< 1 for A:.
    char     letter;
    char    *lines[FS_AREA_COUNT][MAX_LISTED];
    unsigned listed[FS_AREA_COUNT];
} scan_job;

static bool read_sectors(void *context, uint64_t sector, uint32_t count, void *buffer)
{
    const scan_job      *job     = context;
    dos64_sector_request request = {.sector = sector, .count = count, .buffer = buffer};

    return dos64_ioctl(job->drive, DOS64_IOCTL_READ_SECTORS, (uint64_t)&request) >= 0;
}

/** Keeps a problem to list under its area. */
static void problem(void *context, fs_check_area area, const char *path, const char *text)
{
    scan_job *job = context;

    if(job->listed[area] >= MAX_LISTED) return;

    size_t size = strlen(path) + strlen(text) + 16;
    char  *line = malloc(size);

    if(!line) return;

    if(*path)
        snprintf(line, size, "%c:%s %s", job->letter, path, text);
    else
        snprintf(line, size, "The volume %s", text);

    job->lines[area][job->listed[area]++] = line;
}

static const char *grouped(unsigned long long value, char *text, size_t size)
{
    char   digits[32];
    size_t length = (size_t)snprintf(digits, sizeof(digits), "%llu", value), n = 0;

    for(size_t i = 0; i < length && n + 2 < size; i++)
    {
        if(i && (length - i) % 3 == 0) text[n++] = ',';

        text[n++] = digits[i];
    }

    text[n] = '\0';
    return text;
}

static void summary(const scan_job *job, const fs_check_report *r)
{
    char               a[32], b[32];
    unsigned long long unit = r->cluster_size;

    printf("\n%15s bytes total disk space\n", grouped(r->clusters * unit, a, sizeof(a)));

    if(r->bad_clusters) printf("%15s bytes in bad sectors\n", grouped(r->bad_clusters * unit, a, sizeof(a)));

    printf("%15s bytes in %s hidden files\n", grouped(r->hidden_clusters * unit, a, sizeof(a)),
           grouped(r->hidden_files, b, sizeof(b)));
    printf("%15s bytes in %s directories\n", grouped(r->directory_clusters * unit, a, sizeof(a)),
           grouped(r->directories, b, sizeof(b)));
    printf("%15s bytes in %s user files\n", grouped(r->file_clusters * unit, a, sizeof(a)),
           grouped(r->files, b, sizeof(b)));
    printf("%15s bytes available on disk\n\n", grouped(r->free_clusters * unit, a, sizeof(a)));
    printf("%15s bytes in each allocation unit\n", grouped(unit, a, sizeof(a)));
    printf("%15s total allocation units on disk\n", grouped(r->clusters, a, sizeof(a)));
    printf("%15s available allocation units on disk\n", grouped(r->free_clusters, a, sizeof(a)));
    (void)job;
}

/** Checks one drive: 0 when it has no problems, 1 when it has, 2 when it cannot be checked. */
static int scan(int drive, bool show_summary)
{
    scan_job        job = {.drive = drive, .letter = (char)('A' + drive - 1)};
    dos64_disk_info info;

    if(dos64_ioctl(drive, DOS64_IOCTL_DISK_INFO, (uint64_t)&info) < 0)
    {
        printf("Invalid drive specification - %c:\n", job.letter);
        return 2;
    }

    if(info.kind == DOS64_DRIVE_CDROM)
    {
        printf("ScanDisk cannot check drive %c:, a CD-ROM drive.\n", job.letter);
        return 2;
    }

    fs_device          device    = {.sector_size = info.sector_size,
                                    .sectors     = info.sectors,
                                    .read_only   = true,
                                    .read        = read_sectors,
                                    .context     = &job,
                                    .allocate    = malloc,
                                    .free        = free};
    fs_check_callbacks callbacks = {.problem = problem, .context = &job};
    fs_check_report    r;

    printf("\nScanDisk is checking drive %c:\n\n", job.letter);

    fs_status status = fs_check(&device, &r, &callbacks);

    if(status == FS_NOT_FS)
    {
        printf("Drive %c: has no FAT or exFAT file system.\n", job.letter);
        return 2;
    }

    if(status != FS_OK)
    {
        printf("Drive %c: cannot be checked: %s.\n", job.letter,
               status == FS_NO_MEMORY ? "there is not enough memory for its FAT" : "it cannot be read");
        return 2;
    }

    printf("  %s volume%s%s, serial number %04X-%04X\n\n", r.type, r.label[0] ? " " : "", r.label,
           (unsigned)(r.serial >> 16), (unsigned)(r.serial & 0xFFFF));

    for(int area = 0; area < FS_AREA_COUNT; area++)
    {
        char dots[40];
        int  n = (int)(28 - strlen(area_names[area]));

        memset(dots, '.', sizeof(dots));
        dots[n > 0 ? n : 1] = '\0';

        if(!r.area_errors[area])
            printf("  %s %s OK\n", area_names[area], dots);
        else
            printf("  %s %s %llu problem%s\n", area_names[area], dots, (unsigned long long)r.area_errors[area],
                   r.area_errors[area] == 1 ? "" : "s");

        for(unsigned i = 0; i < job.listed[area]; i++)
        {
            printf("      %s\n", job.lines[area][i]);
            free(job.lines[area][i]);
        }

        if(r.area_errors[area] > job.listed[area])
            printf("      and %llu more\n", (unsigned long long)(r.area_errors[area] - job.listed[area]));
    }

    if(r.lost_clusters)
        printf("\n  %llu lost allocation units in %llu chains.\n", (unsigned long long)r.lost_clusters,
               (unsigned long long)r.lost_chains);

    if(show_summary) summary(&job, &r);

    if(!r.errors)
    {
        printf("\nScanDisk found no problems on drive %c:.\n", job.letter);
        return 0;
    }

    printf("\nScanDisk found %llu problem%s on drive %c:. This version of ScanDisk checks only: it cannot repair them "
           "yet.\n",
           (unsigned long long)r.errors, r.errors == 1 ? "" : "s", job.letter);
    return 1;
}

static void usage(void)
{
    printf("Checks disks for errors.\n\n"
           "SCANDISK [drive: [drive: ...] | /ALL] [/CHECKONLY | /AUTOFIX [/NOSAVE] | /CUSTOM] [/SURFACE] [/MONO]\n"
           "         [/NOSUMMARY]\n\n"
           "  drive:      The drives to check; the current one when none is given.\n"
           "  /ALL        Checks every local drive.\n"
           "  /CHECKONLY  Checks, and repairs nothing.\n"
           "  /NOSUMMARY  Leaves out the summary of each drive.\n\n"
           "ScanDisk checks the boot sector, the file allocation tables, the directory structure, the file system\n"
           "and the free space of FAT and exFAT drives. Repairs (/AUTOFIX, /CUSTOM), the undo file and the surface\n"
           "scan (/SURFACE) are not available yet: they are accepted, and ScanDisk checks only.\n");
}

int main(int argc, char **argv)
{
    int  drives[26], count = 0;
    bool all = false, show_summary = true;

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(!strcmp(a, "/?"))
        {
            usage();
            return 0;
        }

        if(isalpha((unsigned char)a[0]) && a[1] == ':' && !a[2])
        {
            if(count < 26) drives[count++] = toupper((unsigned char)a[0]) - 'A' + 1;
        }
        else if(!strcasecmp(a, "/ALL"))
            all = true;
        else if(!strcasecmp(a, "/NOSUMMARY"))
            show_summary = false;
        else if(!strcasecmp(a, "/CHECKONLY") || !strcasecmp(a, "/AUTOFIX") || !strcasecmp(a, "/NOSAVE") ||
                !strcasecmp(a, "/CUSTOM") || !strcasecmp(a, "/SURFACE") || !strcasecmp(a, "/MONO"))
            continue;
        else
        {
            printf("Invalid parameter - %s\n", a);
            return 2;
        }
    }

    // /ALL: the hard disks' and RAM drives' volumes, not floppies or CDs.
    if(all)
        for(int d = 3; d <= 26; d++)
        {
            dos64_disk_info info;

            if(dos64_ioctl(d, DOS64_IOCTL_DISK_INFO, (uint64_t)&info) >= 0 && info.kind != DOS64_DRIVE_CDROM &&
               info.kind != DOS64_DRIVE_FLOPPY && count < 26)
                drives[count++] = d;
        }

    if(!count) drives[count++] = (int)dos64_get_drive() + 1;

    int worst = 0;

    for(int i = 0; i < count; i++)
    {
        int result = scan(drives[i], show_summary);

        if(result > worst) worst = result;
    }

    return worst;
}