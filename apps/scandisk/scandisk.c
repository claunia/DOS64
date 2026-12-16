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
 * @brief SCANDISK: checks FAT and exFAT volumes as thoroughly as fsck does, and scans their surface.
 *
 * SCANDISK goes through the areas MS-DOS's did, in its order: the media descriptor (the boot sector), the file
 * allocation tables, the directory structure, the file system, the free space and the surface scan, with lib/fs's
 * fs_check and fs_surface_open. On the console it shows MS-DOS ScanDisk's screens, in screen.c; with its output
 * redirected it writes a report instead. Repairs and their undo file are the next task of the roadmap.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include "scandisk.h"

const char *const area_names[FS_AREA_COUNT] = {"Media descriptor", "File allocation tables", "Directory structure",
                                               "File system", "Free space"};

static bool read_sectors(void *context, uint64_t sector, uint32_t count, void *buffer)
{
    const scan_job      *job     = context;
    dos64_sector_request request = {.sector = sector, .count = count, .buffer = buffer};

    return dos64_ioctl(job->drive, DOS64_IOCTL_READ_SECTORS, (uint64_t)&request) >= 0;
}

bool job_open(scan_job *job, int drive, const char **why)
{
    memset(job, 0, sizeof(*job));
    job->drive  = drive;
    job->letter = (char)('A' + drive - 1);

    if(dos64_ioctl(drive, DOS64_IOCTL_DISK_INFO, (uint64_t)&job->info) < 0)
    {
        *why = "Invalid drive specification";
        return false;
    }

    if(job->info.kind == DOS64_DRIVE_CDROM)
    {
        *why = "ScanDisk cannot check a CD-ROM drive";
        return false;
    }

    job->device = (fs_device){.sector_size = job->info.sector_size,
                              .sectors     = job->info.sectors,
                              .read_only   = true,
                              .read        = read_sectors,
                              .context     = job,
                              .allocate    = malloc,
                              .free        = free};
    return true;
}

void job_close(scan_job *job)
{
    for(int area = 0; area < FS_AREA_COUNT; area++)
        for(unsigned i = 0; i < job->listed[area]; i++) free(job->lines[area][i]);
}

void job_problem(void *context, fs_check_area area, const char *path, const char *text)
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

const char *grouped(unsigned long long value, char *text, size_t size)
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

uint32_t surface_read(scan_job *job, surface_state *state, uint32_t first, uint32_t count)
{
    static uint8_t    buffer[256 * 4096];
    const fs_surface *s       = &state->surface;
    uint32_t          sectors = s->cluster_sectors, bad = 0;
    uint32_t          per = (uint32_t)(sizeof(buffer) / job->info.sector_size / sectors);

    if(!per) per = 1;

    for(uint32_t at = 0; at < count; at += per)
    {
        uint32_t n      = count - at < per ? count - at : per;
        uint64_t sector = s->data_start + (uint64_t)(first + at - 2) * sectors;

        if(n * sectors * job->info.sector_size <= sizeof(buffer) && read_sectors(job, sector, n * sectors, buffer))
        {
            state->examined += n;
            continue;
        }

        // One cluster at a time, to find the ones that cannot be read.
        for(uint32_t i = 0; i < n; i++)
        {
            uint64_t start = s->data_start + (uint64_t)(first + at + i - 2) * sectors;

            if(sectors * job->info.sector_size > sizeof(buffer) || !read_sectors(job, start, sectors, buffer)) bad++;

            state->examined++;
        }
    }

    state->bad_found += bad;
    return bad;
}

// ----- The log

char **log_lines(const scan_job *job, unsigned *count)
{
    const fs_check_report *r        = &job->report;
    unsigned               capacity = 24 + FS_AREA_COUNT * (MAX_LISTED + 2), n = 0;
    char                 **lines = calloc(capacity, sizeof(char *));
    char                   text[200], a[32], b[32];
    dos64_time             now = {0};

    *count = 0;

    if(!lines) return NULL;

#define ADD(...)                                                   \
    do                                                             \
    {                                                              \
        snprintf(text, sizeof(text), __VA_ARGS__);                 \
        if(n < capacity && (lines[n] = strdup(text)) != NULL) n++; \
    } while(0)

    dos64_get_time(&now);
    ADD("DOS64 ScanDisk log, %02u-%02u-%04u %02u:%02u", now.month, now.day, now.year, now.hour, now.minute);
    ADD("Drive %c:, %s volume%s%s, serial number %04X-%04X", job->letter, r->type, r->label[0] ? " " : "", r->label,
        (unsigned)(r->serial >> 16), (unsigned)(r->serial & 0xFFFF));
    ADD("%s", "");

    for(int area = 0; area < FS_AREA_COUNT; area++)
    {
        ADD("%s: %s", area_names[area], r->area_errors[area] ? "problems found" : "no problems found");

        for(unsigned i = 0; i < job->listed[area]; i++) ADD("   %s", job->lines[area][i]);
    }

    if(job->surface_scanned)
        ADD("Surface scan: %s of %s clusters could not be read", grouped(job->surface_bad, a, sizeof(a)),
            grouped(job->surface_clusters, b, sizeof(b)));
    else
        ADD("Surface scan: not done");

    if(r->lost_clusters)
        ADD("%llu lost allocation units in %llu chains", (unsigned long long)r->lost_clusters,
            (unsigned long long)r->lost_chains);

    ADD("%s", "");
    ADD("%s bytes total disk space", grouped(r->clusters * r->cluster_size, a, sizeof(a)));

    if(r->bad_clusters) ADD("%s bytes in bad sectors", grouped(r->bad_clusters * r->cluster_size, a, sizeof(a)));

    ADD("%s bytes in %s hidden files", grouped(r->hidden_clusters * r->cluster_size, a, sizeof(a)),
        grouped(r->hidden_files, b, sizeof(b)));
    ADD("%s bytes in %s directories", grouped(r->directory_clusters * r->cluster_size, a, sizeof(a)),
        grouped(r->directories, b, sizeof(b)));
    ADD("%s bytes in %s user files", grouped(r->file_clusters * r->cluster_size, a, sizeof(a)),
        grouped(r->files, b, sizeof(b)));
    ADD("%s bytes available on disk", grouped(r->free_clusters * r->cluster_size, a, sizeof(a)));
    ADD("%s bytes in each allocation unit", grouped(r->cluster_size, a, sizeof(a)));
    ADD("%s total allocation units on disk", grouped(r->clusters, a, sizeof(a)));
    ADD("%s available allocation units on disk", grouped(r->free_clusters, a, sizeof(a)));
#undef ADD

    *count = n;
    return lines;
}

void log_free(char **lines, unsigned count)
{
    for(unsigned i = 0; lines && i < count; i++) free(lines[i]);

    free(lines);
}

bool log_save(const scan_job *job, char *path, size_t size)
{
    // The root of the drive DOS64 started from, as MS-DOS ScanDisk saved its log on C:.
    const char *comspec = getenv("COMSPEC");
    char        drive   = comspec && isalpha((unsigned char)comspec[0]) && comspec[1] == ':'
                              ? (char)toupper((unsigned char)comspec[0])
                              : 'C';

    snprintf(path, size, "%c:\\SCANDISK.LOG", drive);

    unsigned count;
    char   **lines = log_lines(job, &count);
    FILE    *file  = lines ? fopen(path, "w") : NULL;
    bool     ok    = file != NULL;

    for(unsigned i = 0; ok && i < count; i++) ok = fprintf(file, "%s\n", lines[i]) >= 0;

    if(file && fclose(file) != 0) ok = false;

    log_free(lines, count);
    return ok;
}

// ----- The report, when the output is not the console

static void summary(const fs_check_report *r)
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
}

static int report_scan(scan_job *job, const scan_options *options)
{
    fs_check_callbacks callbacks = {.problem = job_problem, .context = job};
    fs_check_report   *r         = &job->report;

    printf("\nScanDisk is checking drive %c:\n\n", job->letter);

    fs_status status = fs_check(&job->device, r, &callbacks);

    if(status == FS_NOT_FS)
    {
        printf("Drive %c: has no FAT or exFAT file system.\n", job->letter);
        return 2;
    }

    if(status != FS_OK)
    {
        printf("Drive %c: cannot be checked: %s.\n", job->letter,
               status == FS_NO_MEMORY ? "there is not enough memory for its FAT" : "it cannot be read");
        return 2;
    }

    printf("  %s volume%s%s, serial number %04X-%04X\n\n", r->type, r->label[0] ? " " : "", r->label,
           (unsigned)(r->serial >> 16), (unsigned)(r->serial & 0xFFFF));

    for(int area = 0; area < FS_AREA_COUNT; area++)
    {
        char dots[40];
        int  n = (int)(28 - strlen(area_names[area]));

        memset(dots, '.', sizeof(dots));
        dots[n > 0 ? n : 1] = '\0';

        if(!r->area_errors[area])
            printf("  %s %s OK\n", area_names[area], dots);
        else
            printf("  %s %s %llu problem%s\n", area_names[area], dots, (unsigned long long)r->area_errors[area],
                   r->area_errors[area] == 1 ? "" : "s");

        for(unsigned i = 0; i < job->listed[area]; i++) printf("      %s\n", job->lines[area][i]);

        if(r->area_errors[area] > job->listed[area])
            printf("      and %llu more\n", (unsigned long long)(r->area_errors[area] - job->listed[area]));
    }

    if(options->surface)
    {
        surface_state state = {0};

        if(fs_surface_open(&job->device, &state.surface) == FS_OK)
        {
            surface_read(job, &state, 2, state.surface.clusters);
            job->surface_scanned  = true;
            job->surface_clusters = state.surface.clusters;
            job->surface_bad      = state.bad_found;
            printf("  Surface scan ................ %s\n", state.bad_found ? "bad clusters found" : "OK");

            if(state.bad_found) printf("      %u clusters cannot be read\n", state.bad_found);

            fs_surface_close(&job->device, &state.surface);
        }
    }

    if(r->lost_clusters)
        printf("\n  %llu lost allocation units in %llu chains.\n", (unsigned long long)r->lost_clusters,
               (unsigned long long)r->lost_chains);

    if(options->summary) summary(r);

    if(!r->errors)
    {
        printf("\nScanDisk found no problems on drive %c:.\n", job->letter);
        return 0;
    }

    printf("\nScanDisk found %llu problem%s on drive %c:. This version of ScanDisk checks only: it cannot repair "
           "them yet.\n",
           (unsigned long long)r->errors, r->errors == 1 ? "" : "s", job->letter);
    return 1;
}

static void usage(void)
{
    printf("Checks disks for errors.\n\n"
           "SCANDISK [drive: [drive: ...] | /ALL] [/CHECKONLY | /AUTOFIX [/NOSAVE] | /CUSTOM] [/SURFACE] [/MONO]\n"
           "         [/NOSUMMARY]\n\n"
           "  drive:      The drives to check; the current one when none is given.\n"
           "  /ALL        Checks every local drive.\n"
           "  /CHECKONLY  Checks, and asks nothing; no surface scan unless /SURFACE.\n"
           "  /SURFACE    Scans the surface of each drive without asking.\n"
           "  /MONO       Shows ScanDisk's screens for a monochrome display.\n"
           "  /NOSUMMARY  Leaves out the summary of each drive.\n\n"
           "ScanDisk checks the media descriptor, the file allocation tables, the directory structure, the file\n"
           "system and the free space of FAT and exFAT drives, and their surface. Repairs (/AUTOFIX, /CUSTOM) and\n"
           "the undo file are not available yet: ScanDisk checks only.\n");
}

int main(int argc, char **argv)
{
    int          drives[26], count = 0;
    bool         all     = false;
    scan_options options = {.summary = true};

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
            options.summary = false;
        else if(!strcasecmp(a, "/SURFACE"))
            options.surface = true;
        else if(!strcasecmp(a, "/CHECKONLY"))
            options.check_only = true;
        else if(!strcasecmp(a, "/MONO"))
            options.mono = true;
        else if(!strcasecmp(a, "/AUTOFIX") || !strcasecmp(a, "/NOSAVE") || !strcasecmp(a, "/CUSTOM"))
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

    // ScanDisk's screens on the console; a report where the output goes elsewhere.
    bool screen = isatty(1);
    int  worst  = 0;

    for(int i = 0; i < count; i++)
    {
        scan_job    job;
        const char *why;
        int         result;

        if(!job_open(&job, drives[i], &why))
        {
            printf("%s - %c:\n", why, 'A' + drives[i] - 1);
            result = 2;
        }
        else
            result = screen ? screen_scan(&job, &options) : report_scan(&job, &options);

        job_close(&job);

        if(result > worst) worst = result;

        // Exit in the screens ends ScanDisk.
        if(result == 3) break;
    }

    return worst > 2 ? 2 : worst;
}