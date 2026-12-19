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
 * redirected it writes a report instead.
 *
 * Repairs are made on the locked volume, each one asked for on the screen unless /AUTOFIX, and the sectors they change
 * are first kept in an undo file on another drive, which /UNDO writes back. The clusters the surface scan cannot read
 * are marked bad, after moving what files had in them.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <nls/dbcsfile.h>

#include "scandisk.h"

const char *const area_names[FS_AREA_COUNT] = {"Media descriptor", "File allocation tables", "Directory structure",
                                               "File system", "Free space"};

static const char *program_path = "";  ///< argv[0], beside which DBCS.SYS is.

/** The active code page, which short names and labels are read and written in (D052); NULL leaves them in 437. */
static const nls_codepage *active_codepage(void)
{
    int64_t codepage = dos64_syscall(DOS64_SYS_NLS_GET_CODEPAGE, 0, 0, 0, 0, 0, 0);

    if(codepage <= 0) return NULL;

    // A double-byte code page's pairs, from the DBCS.SYS beside the program, as the kernel has them (D056).
    nls_dbcs_load_beside(program_path, (uint16_t)codepage);

    return nls_codepage_find((uint16_t)codepage);
}

/** Reads sectors in parts of at most 1 MiB, as the IOCTL takes them: a large FAT32 volume's FAT is larger. */
static bool read_sectors(void *context, uint64_t sector, uint32_t count, void *buffer)
{
    const scan_job *job  = context;
    uint32_t        size = job->info.sector_size;
    uint32_t        per  = size && size <= 1024 * 1024 ? 1024 * 1024 / size : 1;

    for(uint32_t done = 0; done < count;)
    {
        uint32_t             n       = count - done < per ? count - done : per;
        dos64_sector_request request = {
            .sector = sector + done, .count = n, .buffer = (uint8_t *)buffer + (size_t)done * size};

        if(dos64_ioctl(job->drive, DOS64_IOCTL_READ_SECTORS, (uint64_t)&request) < 0) return false;

        done += n;
    }

    return true;
}

static bool write_sectors(void *context, uint64_t sector, uint32_t count, const void *buffer)
{
    const scan_job      *job     = context;
    dos64_sector_request request = {.sector = sector, .count = count, .buffer = (void *)buffer};

    return dos64_ioctl(job->drive, DOS64_IOCTL_WRITE_SECTORS, (uint64_t)&request) >= 0;
}

static void now(fs_time *time)
{
    dos64_time t;

    memset(time, 0, sizeof(*time));

    if(dos64_get_time(&t) >= 0) *time = (fs_time){t.year, t.month, t.day, t.hour, t.minute, t.second, t.hundredths};
}

/** True when @p drive (1 for A:) is a SUBST drive: a directory of another drive, not a volume. */
static bool substituted(int drive)
{
    dos64_drive_info info;

    return dos64_get_drive_info(drive, &info) >= 0 &&
           (info.flags & (DOS64_DRIVE_FLAG_SUBST | DOS64_DRIVE_FLAG_ASSIGNED));
}

bool job_open(scan_job *job, int drive, const char **why)
{
    const scan_options *options = job->options;

    memset(job, 0, sizeof(*job));
    job->options = options;
    job->drive   = drive;
    job->letter  = (char)('A' + drive - 1);

    if(substituted(drive))
    {
        *why = "ScanDisk cannot check a SUBSTed or ASSIGNed drive";
        return false;
    }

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
                              .write       = write_sectors,
                              .context     = job,
                              .allocate    = malloc,
                              .free        = free,
                              .codepage    = active_codepage(),
                              .now         = now};
    return true;
}

void job_close(scan_job *job)
{
    job_unlock(job);
    undo_close(job);
    free(job->unreadable);
    job->unreadable = NULL;

    for(int area = 0; area < FS_AREA_COUNT; area++)
        for(unsigned i = 0; i < job->listed[area]; i++) free(job->lines[area][i]);
}

void job_describe(const scan_job *job, const char *path, const char *text, char *out, size_t size)
{
    if(*path)
        snprintf(out, size, "%c:%s %s", job->letter, path, text);
    else
        snprintf(out, size, "The volume %s", text);
}

void job_problem(void *context, fs_check_area area, const char *path, const char *text)
{
    scan_job *job = context;

    job->last_listed = false;

    if(job->listed[area] >= MAX_LISTED) return;

    // Room for what became of it, too.
    size_t size = strlen(path) + strlen(text) + 32;
    char  *line = malloc(size);

    if(!line) return;

    job_describe(job, path, text, line, size);
    job->lines[area][job->listed[area]++] = line;
    job->last_listed                      = true;
    job->last_area                        = area;
}

void job_fixed(scan_job *job, fs_fix_choice choice)
{
    if(!job->last_listed) return;

    char *line = job->lines[job->last_area][job->listed[job->last_area] - 1];

    strcat(line, choice == FS_FIX_SKIP ? " (not fixed)" : " (fixed)");
    job->last_listed = false;
}

bool job_lock(scan_job *job)
{
    if(job->options->check_only || job->info.read_only) return false;

    job->locked           = dos64_ioctl(job->drive, DOS64_IOCTL_LOCK_VOLUME, 0) >= 0;
    job->device.read_only = !job->locked;
    return job->locked;
}

void job_unlock(scan_job *job)
{
    if(job->locked) dos64_ioctl(job->drive, DOS64_IOCTL_UNLOCK_VOLUME, 0);

    job->locked           = false;
    job->device.read_only = true;
}

fs_fix_choice job_autofix(const scan_job *job, fs_check_area area, const char *other)
{
    // The lost clusters' choice is the only one with another way in the free space: save them, or free them.
    return job->options->nosave && other && area == FS_AREA_FREE_SPACE ? FS_FIX_OTHER : FS_FIX_REPAIR;
}

// ----- Checking through the job

/** Between fs_check and the caller's callbacks: keeps the undo file, and picks the problems of the second check. */
typedef struct
{
    scan_job                 *job;
    const fs_check_callbacks *outer;
    bool                      only_unreadable;  ///< Only the problems of the clusters the surface scan cannot read.
    uint64_t                  problems, fixes, area_problems[FS_AREA_COUNT];
} relay;

static bool about_unreadable(const char *text) { return strstr(text, "surface scan") != NULL; }

static void relay_problem(void *context, fs_check_area area, const char *path, const char *text)
{
    relay *r = context;

    if(r->only_unreadable && !about_unreadable(text)) return;

    r->problems++;
    r->area_problems[area]++;

    if(r->outer->problem) r->outer->problem(r->outer->context, area, path, text);
}

static void relay_file(void *context, const char *path, uint8_t attributes, uint64_t size, uint32_t fragments)
{
    relay *r = context;

    if(r->outer->file) r->outer->file(r->outer->context, path, attributes, size, fragments);
}

static bool relay_progress(void *context, fs_check_area area, uint64_t done, uint64_t total)
{
    relay *r = context;

    // An action of SCANDISK.INI said Quit.
    if(r->job->quit) return false;

    return !r->outer->progress || r->outer->progress(r->outer->context, area, done, total);
}

static fs_fix_choice relay_fix(void *context, fs_check_area area, const char *path, const char *problem,
                               const char *fix, const char *other)
{
    relay *r = context;

    if(r->only_unreadable && !about_unreadable(problem)) return FS_FIX_SKIP;

    fs_fix_choice choice = r->outer->fix(r->outer->context, area, path, problem, fix, other);

    if(choice != FS_FIX_SKIP) r->fixes++;

    return choice;
}

/** Each sector, before a repair first changes it, goes to the undo file: its number, then what it held. */
static void relay_saving(void *context, uint64_t sector, const void *data, uint32_t size)
{
    scan_job *job = ((relay *)context)->job;
    uint8_t   number[8];

    if(!job->undo) return;

    for(int i = 0; i < 8; i++) number[i] = (uint8_t)(sector >> (8 * i));

    if(fwrite(number, 1, 8, job->undo) != 8 || fwrite(data, 1, size, job->undo) != size) job->undo_failed = true;
}

static fs_status relay_check(scan_job *job, relay *r, fs_check_report *report)
{
    fs_check_callbacks callbacks = {.problem    = relay_problem,
                                    .file       = relay_file,
                                    .progress   = relay_progress,
                                    .fix        = job->locked && r->outer->fix ? relay_fix : NULL,
                                    .saving     = relay_saving,
                                    .unreadable = r->only_unreadable ? job->unreadable : NULL,
                                    .context    = r};

    return fs_check(&job->device, report, &callbacks);
}

/** Whether a volume label has characters DOS does not allow in one. */
static bool bad_label(const char *label)
{
    for(const char *p = label; *p; p++)
        if((unsigned char)*p < ' ' || strchr("*?/\\|.,;:+=[]<>\"", *p)) return true;

    return false;
}

fs_status job_check(scan_job *job, fs_check_callbacks *callbacks)
{
    relay     r      = {.job = job, .outer = callbacks};
    fs_status status = relay_check(job, &r, &job->report);

    // SCANDISK.INI's LabelCheck: the label's characters. LABEL gives the volume another.
    if(status == FS_OK && job->options->ini.label_check && bad_label(job->report.label))
    {
        job->report.errors++;
        job->report.area_errors[FS_AREA_DIRECTORIES]++;

        if(callbacks->problem)
            callbacks->problem(callbacks->context, FS_AREA_DIRECTORIES, "",
                               "has a label with characters DOS does not allow: LABEL gives it another");
    }

    return status;
}

fs_status job_mark_unreadable(scan_job *job, const fs_check_callbacks *callbacks)
{
    relay           r      = {.job = job, .outer = callbacks, .only_unreadable = true};
    fs_check_report report = {0};

    if(!job->unreadable) return FS_OK;

    fs_status status = relay_check(job, &r, &report);

    if(status != FS_OK) return status;

    // The first check's problems stand; this one adds the clusters the surface scan could not read.
    fs_check_report *kept = &job->report;

    kept->errors += r.problems;
    kept->fixed += r.fixes;

    for(int area = 0; area < FS_AREA_COUNT; area++) kept->area_errors[area] += r.area_problems[area];

    kept->free_clusters = report.free_clusters;
    kept->bad_clusters  = report.bad_clusters;
    kept->unreadable    = report.unreadable;
    kept->marked_bad    = report.marked_bad;
    return FS_OK;
}

// ----- The undo file
//
// A 64-byte header: "DOS64UND", the version (1), the sector size, the drive letter, the volume's first sector on its
// disk and its sectors, the disk, and when it was written; then each sector a repair changed: its number in eight
// bytes, and what it held before.

#define UNDO_MAGIC   "DOS64UND"
#define UNDO_HEADER  64
#define UNDO_VERSION 1

static void put_le(uint8_t *p, uint64_t value, int bytes)
{
    for(int i = 0; i < bytes; i++) p[i] = (uint8_t)(value >> (8 * i));
}

static uint64_t get_le(const uint8_t *p, int bytes)
{
    uint64_t value = 0;

    for(int i = 0; i < bytes; i++) value |= (uint64_t)p[i] << (8 * i);

    return value;
}

/** Whether drive @p drive (1 for A:) holds media that can be written. */
static bool writable_drive(int drive, dos64_disk_info *info)
{
    return dos64_ioctl(drive, DOS64_IOCTL_DISK_INFO, (uint64_t)info) >= 0 && info->media_present && !info->read_only &&
           info->kind != DOS64_DRIVE_CDROM;
}

int undo_drives(const scan_job *job, char *letters, int max)
{
    int             count = 0;
    dos64_disk_info info;

    // The drive DOS64 started from first, then the others in order.
    const char *comspec = getenv("COMSPEC");
    int         boot =
        comspec && isalpha((unsigned char)comspec[0]) && comspec[1] == ':' ? toupper((unsigned char)comspec[0]) : 'C';

    if(boot != job->letter && writable_drive(boot - 'A' + 1, &info)) letters[count++] = (char)boot;

    for(int d = 1; d <= 26 && count < max; d++)
        if('A' + d - 1 != job->letter && 'A' + d - 1 != boot && writable_drive(d, &info))
            letters[count++] = (char)('A' + d - 1);

    return count;
}

bool undo_open(scan_job *job, char letter)
{
    uint8_t    header[UNDO_HEADER] = {0};
    dos64_time t                   = {0};

    snprintf(job->undo_path, sizeof(job->undo_path), "%c:\\%s", letter, UNDO_NAME);
    job->undo = fopen(job->undo_path, "wb");

    if(!job->undo)
    {
        job->undo_path[0] = '\0';
        return false;
    }

    dos64_get_time(&t);
    memcpy(header, UNDO_MAGIC, 8);
    put_le(header + 8, UNDO_VERSION, 2);
    put_le(header + 10, job->info.sector_size, 2);
    header[12] = (uint8_t)job->letter;
    put_le(header + 16, job->info.first_sector, 8);
    put_le(header + 24, job->info.sectors, 8);
    header[32] = job->info.disk;
    put_le(header + 36, t.year, 2);
    header[38] = t.month;
    header[39] = t.day;
    header[40] = t.hour;
    header[41] = t.minute;

    if(fwrite(header, 1, UNDO_HEADER, job->undo) != UNDO_HEADER) job->undo_failed = true;

    return true;
}

void undo_close(scan_job *job)
{
    if(job->undo && fclose(job->undo) != 0) job->undo_failed = true;

    job->undo = NULL;
}

/** /UNDO: writes back what the undo file on drive @p letter, or the first drive that has one, kept. */
static int undo_repairs(char letter, bool screen, bool mono)
{
    char            path[16] = "";
    FILE           *file     = NULL;
    dos64_disk_info info;

    for(int d = letter ? letter - 'A' + 1 : 3; d <= 26 + 2 && !file; d++)
    {
        int drive = d > 26 ? d - 26 : d;

        if(letter && drive != letter - 'A' + 1) break;

        if(dos64_ioctl(drive, DOS64_IOCTL_DISK_INFO, (uint64_t)&info) < 0 || !info.media_present) continue;

        snprintf(path, sizeof(path), "%c:\\%s", 'A' + drive - 1, UNDO_NAME);
        file = fopen(path, "rb");
    }

    if(!file)
    {
        printf(letter ? "There is no ScanDisk undo file on drive %c:.\n" : "There is no ScanDisk undo file.\n", letter);
        return 2;
    }

    uint8_t header[UNDO_HEADER];
    char    text[400];

    if(fread(header, 1, UNDO_HEADER, file) != UNDO_HEADER || memcmp(header, UNDO_MAGIC, 8) ||
       get_le(header + 8, 2) != UNDO_VERSION)
    {
        fclose(file);
        printf("%s is not a ScanDisk undo file.\n", path);
        return 2;
    }

    char     target = (char)header[12];
    uint32_t size   = (uint32_t)get_le(header + 10, 2);

    // The volume must be where it was.
    if(dos64_ioctl(target - 'A' + 1, DOS64_IOCTL_DISK_INFO, (uint64_t)&info) < 0 || info.sector_size != size ||
       info.first_sector != get_le(header + 16, 8) || info.sectors != get_le(header + 24, 8) || size > 4096)
    {
        fclose(file);
        printf("Drive %c: is not the drive whose repairs %s can undo.\n", target, path);
        return 2;
    }

    snprintf(text, sizeof(text),
             "ScanDisk will undo the repairs it made to drive %c: on %02u-%02u-%04u at %02u:%02u.\n\n"
             "If drive %c: has changed since, undoing them can damage it.\n\nDo you want to undo the repairs?",
             target, header[38], header[39], (unsigned)get_le(header + 36, 2), header[40], header[41], target);

    bool go;

    if(screen)
        go = screen_ask("ScanDisk Undo", text, "&Undo|&Cancel", mono);
    else
    {
        char answer[8] = "";

        printf("%s (Y/N)? ", text);
        go = fgets(answer, sizeof(answer), stdin) && toupper((unsigned char)answer[0]) == 'Y';
    }

    if(!go)
    {
        fclose(file);
        return 1;
    }

    if(dos64_ioctl(target - 'A' + 1, DOS64_IOCTL_LOCK_VOLUME, 0) < 0)
    {
        fclose(file);
        printf("Drive %c: is in use: close the files open on it and try again.\n", target);
        return 2;
    }

    uint8_t  record[8 + 4096];
    uint64_t restored = 0;
    bool     ok       = true;

    // Backwards would not matter: each sector is kept once, as it was before the first repair.
    while(ok && fread(record, 1, 8 + size, file) == 8 + size)
    {
        dos64_sector_request request = {.sector = get_le(record, 8), .count = 1, .buffer = record + 8};

        ok = request.sector < info.sectors &&
             dos64_ioctl(target - 'A' + 1, DOS64_IOCTL_WRITE_SECTORS, (uint64_t)&request) >= 0;
        restored += ok;
    }

    dos64_ioctl(target - 'A' + 1, DOS64_IOCTL_UNLOCK_VOLUME, 0);
    fclose(file);

    // Undone once: the file goes, so that it cannot be written back over later changes.
    if(ok) remove(path);

    snprintf(text, sizeof(text),
             ok ? "ScanDisk undid its repairs to drive %c:.\n%llu sectors are as they were."
                : "ScanDisk could not undo all its repairs to drive %c:.\n%llu sectors were written back.",
             target, (unsigned long long)restored);

    if(screen)
        screen_ask("ScanDisk Undo", text, "OK", mono);
    else
        printf("%s\n", text);

    return ok ? 0 : 2;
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

/** Reads sectors as many times as SCANDISK.INI's NumPasses says: false when one of them fails. */
static bool read_passes(scan_job *job, uint64_t sector, uint32_t count, void *buffer)
{
    unsigned passes = job->options->ini.passes ? job->options->ini.passes : 1;

    for(unsigned pass = 0; pass < passes; pass++)
        if(!read_sectors(job, sector, count, buffer)) return false;

    return true;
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

        if(n * sectors * job->info.sector_size <= sizeof(buffer) && read_passes(job, sector, n * sectors, buffer))
        {
            state->examined += n;
            continue;
        }

        // One cluster at a time, to find the ones that cannot be read.
        for(uint32_t i = 0; i < n; i++)
        {
            uint64_t start = s->data_start + (uint64_t)(first + at + i - 2) * sectors;

            if(sectors * job->info.sector_size > sizeof(buffer) || !read_passes(job, start, sectors, buffer))
            {
                uint32_t cluster = first + at + i;

                if(!state->unreadable) state->unreadable = calloc((s->clusters + 7) / 8, 1);

                if(state->unreadable) state->unreadable[(cluster - 2) / 8] |= (uint8_t)(1 << (cluster - 2) % 8);

                bad++;
            }

            state->examined++;
        }
    }

    state->bad_found += bad;
    return bad;
}

void surface_done(scan_job *job, surface_state *state, bool finished)
{
    job->surface_scanned  = finished;
    job->surface_clusters = state->surface.clusters;
    job->surface_bad      = state->bad_found;
    free(job->unreadable);
    job->unreadable   = state->unreadable;
    state->unreadable = NULL;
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

    if(r->marked_bad) ADD("%llu clusters marked bad", (unsigned long long)r->marked_bad);

    if(r->fixed) ADD("%llu of %llu problems fixed", (unsigned long long)r->fixed, (unsigned long long)r->errors);

    if(job->undo_path[0]) ADD("Undo information: %s%s", job->undo_path, job->undo_failed ? ", not complete" : "");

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

bool log_save(const scan_job *job, char *path, size_t size, bool append)
{
    // The root of the drive DOS64 started from, as MS-DOS ScanDisk saved its log on C:.
    const char *comspec = getenv("COMSPEC");
    char        drive   = comspec && isalpha((unsigned char)comspec[0]) && comspec[1] == ':'
                              ? (char)toupper((unsigned char)comspec[0])
                              : 'C';

    snprintf(path, size, "%c:\\SCANDISK.LOG", drive);

    unsigned count;
    char   **lines = log_lines(job, &count);
    FILE    *file  = lines ? fopen(path, append ? "a" : "w") : NULL;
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

/** /AUTOFIX's answers, in the report. */
static fs_fix_choice report_fix(void *context, fs_check_area area, const char *path, const char *problem,
                                const char *fix, const char *other)
{
    scan_job *job    = context;
    int       answer = custom_answer(job, area, problem, fix, other);

    if(answer < 0 && job->options->autofix) answer = job_autofix(job, area, other);

    // Prompt, with /CUSTOM: asked on the console, when there is one to answer.
    if(answer < 0 && dos64_is_console(0))
    {
        char what[400], line[8] = "";

        job_describe(job, path, problem, what, sizeof(what));
        fprintf(stderr, "%s.\nFix it: %s (Y/N)? ", what, fix);
        answer =
            fgets(line, sizeof(line), stdin) && toupper((unsigned char)line[0]) == 'Y' ? FS_FIX_REPAIR : FS_FIX_SKIP;
    }

    fs_fix_choice choice = answer < 0 ? FS_FIX_SKIP : (fs_fix_choice)answer;

    job_fixed(job, choice);
    return choice;
}

/** The problems kept from @p from on, in each area. */
static void print_lines(const scan_job *job, const unsigned *from)
{
    for(int area = 0; area < FS_AREA_COUNT; area++)
        for(unsigned i = from ? from[area] : 0; i < job->listed[area]; i++) printf("      %s\n", job->lines[area][i]);
}

static int report_scan(scan_job *job, const scan_options *options)
{
    fs_check_callbacks callbacks = {.problem = job_problem, .context = job};
    fs_check_report   *r         = &job->report;

    printf("\nScanDisk is checking drive %c:\n\n", job->letter);

    // Repairs only with /AUTOFIX or /CUSTOM: there is no screen to ask on.
    if(options->autofix || options->custom)
    {
        if(job_lock(job))
            callbacks.fix = report_fix;
        else
            printf("Drive %c: is in use, or cannot be written: ScanDisk will check it without fixing it.\n\n",
                   job->letter);
    }

    fs_status status = job_check(job, &callbacks);

    if(status == FS_NOT_FS)
    {
        printf("Drive %c: has no FAT or exFAT file system.\n", job->letter);
        return 2;
    }

    if(job->quit)
    {
        printf("ScanDisk stopped on drive %c:, as SCANDISK.INI says.\n", job->letter);
        return 3;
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

    if(options->surface || (options->custom && options->ini.surface == 'A'))
    {
        surface_state state = {0};

        if(fs_surface_open(&job->device, &state.surface) == FS_OK)
        {
            surface_read(job, &state, 2, state.surface.clusters);
            surface_done(job, &state, true);
            printf("  Surface scan ................ %s\n", state.bad_found ? "bad clusters found" : "OK");

            if(state.bad_found) printf("      %u clusters cannot be read\n", state.bad_found);

            fs_surface_close(&job->device, &state.surface);

            // What files had in them is moved, and they are marked bad.
            unsigned before[FS_AREA_COUNT];

            memcpy(before, job->listed, sizeof(before));

            if(state.bad_found && job_mark_unreadable(job, &callbacks) == FS_OK) print_lines(job, before);
        }
    }

    job_unlock(job);

    if(r->lost_clusters)
        printf("\n  %llu lost allocation units in %llu chains.\n", (unsigned long long)r->lost_clusters,
               (unsigned long long)r->lost_chains);

    if(r->marked_bad) printf("\n  %llu clusters marked bad.\n", (unsigned long long)r->marked_bad);

    // /CUSTOM's DriveSummary: always, never, or when there were problems.
    char each = options->custom ? options->ini.drive_summary : 'O';

    if(options->summary && (each == 'O' || (each == 'A' && r->errors))) summary(r);

    if(!r->errors)
    {
        printf("\nScanDisk found no problems on drive %c:.\n", job->letter);
        return 0;
    }

    uint64_t left = r->errors > r->fixed ? r->errors - r->fixed : 0;

    if(!left)
    {
        printf("\nScanDisk found and fixed %llu problem%s on drive %c:.\n", (unsigned long long)r->errors,
               r->errors == 1 ? "" : "s", job->letter);
        return 0;
    }

    printf("\nScanDisk found %llu problem%s on drive %c:", (unsigned long long)r->errors, r->errors == 1 ? "" : "s",
           job->letter);

    if(r->fixed)
        printf(", and fixed %llu of them.\n", (unsigned long long)r->fixed);
    else
        printf(". SCANDISK /AUTOFIX fixes what can be fixed.\n");

    return 1;
}

// ----- /FRAGMENT

/**
 * What /FRAGMENT looks for: a directory and a name, each by its long and its short form, the name a pattern. FAT's
 * paths in the check are short names, exFAT's long ones.
 */
typedef struct
{
    char     directory[2][260];
    char     pattern[2][260];
    char     letter;
    unsigned matched;
} fragment_search;

/** DOS's wildcards, without regard to case: '*' for any characters, '?' for one; "*.*" is every name. */
static bool wild_match(const char *pattern, const char *name)
{
    if(!strcmp(pattern, "*.*")) pattern = "*";

    for(; *pattern; pattern++, name++)
    {
        if(*pattern == '*')
        {
            for(const char *rest = name;; rest++)
            {
                if(wild_match(pattern + 1, rest)) return true;
                if(!*rest) return false;
            }
        }

        if(!*name || (*pattern != '?' && toupper((unsigned char)*pattern) != toupper((unsigned char)*name)))
            return false;
    }

    return !*name;
}

static void fragment_file(void *context, const char *path, uint8_t attributes, uint64_t size, uint32_t fragments)
{
    fragment_search *f    = context;
    const char      *name = strrchr(path, '\\');
    bool             in = false, named = false;

    (void)attributes;
    (void)size;

    if(!name) return;

    // The root's files are "\NAME": their directory is "\".
    size_t length = (size_t)(name - path);

    for(int i = 0; i < 2; i++)
    {
        const char *d = f->directory[i];

        if(*d && (length ? strlen(d) == length && !dos64_strnicmp(d, path, length) : !strcmp(d, "\\"))) in = true;
        if(f->pattern[i][0] && wild_match(f->pattern[i], name + 1)) named = true;
    }

    if(!in || !named) return;

    f->matched++;

    if(fragments <= 1)
        printf("%c:%s %s.\n", f->letter, path, fragments ? "is not fragmented" : "holds no data");
    else
        printf("%c:%s contains %u noncontiguous blocks.\n", f->letter, path, fragments);
}

/** Splits a full path, "D:\DIR\NAME", into its directory without the drive ("\" for the root) and its last name. */
static void split_path(const char *full, char *directory, char *name)
{
    const char *slash = strrchr(full, '\\');

    if(!slash || full[1] != ':')
    {
        strcpy(directory, "\\");
        snprintf(name, 260, "%s", full);
        return;
    }

    if(slash == full + 2)
        strcpy(directory, "\\");
    else
        snprintf(directory, 260, "%.*s", (int)(slash - full - 2), full + 2);

    snprintf(name, 260, "%s", slash + 1);
}

/** /FRAGMENT: how many pieces the files @p spec names are in. */
static int fragment(const char *spec, const scan_options *options)
{
    fragment_search f = {0};
    char            full[260], short_full[260], target[260];

    // With wildcards, the directory is looked up and the last name is the pattern.
    const char *last   = strrchr(spec, '\\');
    const char *drive  = spec[0] && spec[1] == ':' ? spec + 2 : spec;
    const char *base   = last ? last + 1 : drive;
    bool        wild   = strpbrk(base, "*?") != NULL;
    int         prefix = (int)(base - spec);

    if(!wild)
        snprintf(target, sizeof(target), "%s", spec);
    else if(base == drive)
        snprintf(target, sizeof(target), "%.*s.", prefix, spec);
    else if(base == drive + 1)
        snprintf(target, sizeof(target), "%.*s", prefix, spec);  // "D:\*.*": the root, with its backslash.
    else
        snprintf(target, sizeof(target), "%.*s", prefix - 1, spec);

    if(dos64_truename(target, full, sizeof(full)) < 0)
    {
        printf("%s was not found.\n", spec);
        return 2;
    }

    bool has_short = dos64_short_name(target, short_full, sizeof(short_full)) >= 0;

    if(wild)
    {
        snprintf(f.directory[0], sizeof(f.directory[0]), "%s", full[2] && full[3] ? full + 2 : "\\");
        snprintf(f.pattern[0], sizeof(f.pattern[0]), "%s", base);

        if(has_short) snprintf(f.directory[1], sizeof(f.directory[1]), "%s", short_full[3] ? short_full + 2 : "\\");
    }
    else
    {
        split_path(full, f.directory[0], f.pattern[0]);

        if(has_short) split_path(short_full, f.directory[1], f.pattern[1]);
    }

    f.letter = (char)toupper((unsigned char)full[0]);

    scan_job    job;
    const char *why;

    job.options = options;

    if(!job_open(&job, f.letter - 'A' + 1, &why))
    {
        printf("%s - %c:\n", why, f.letter);
        return 2;
    }

    fs_check_callbacks callbacks = {.file = fragment_file, .context = &f};
    fs_status          status    = fs_check(&job.device, &job.report, &callbacks);

    job_close(&job);

    if(status != FS_OK)
    {
        printf("Drive %c: cannot be checked.\n", f.letter);
        return 2;
    }

    if(!f.matched)
    {
        printf("%s was not found.\n", spec);
        return 2;
    }

    return 0;
}

/** SCANDISK.INI's path: in SCANDISK.EXE's directory, or \\DOS64 on the drive DOS64 started from. */
static void ini_location(const char *program, char *path, size_t size)
{
    const char *slash = strrchr(program, '\\');

    if(slash)
    {
        snprintf(path, size, "%.*s\\SCANDISK.INI", (int)(slash - program), program);
        return;
    }

    const char *comspec = getenv("COMSPEC");
    char        drive   = comspec && isalpha((unsigned char)comspec[0]) && comspec[1] == ':' ? comspec[0] : 'C';

    snprintf(path, size, "%c:\\DOS64\\SCANDISK.INI", drive);
}

static void usage(void)
{
    printf("Checks disks for errors.\n\n"
           "SCANDISK [drive: [drive: ...] | /ALL] [/CHECKONLY | /AUTOFIX [/NOSAVE] |\n"
           "         /CUSTOM] [/SURFACE] [/MONO] [/NOSUMMARY]\n"
           "SCANDISK /UNDO [drive:] [/MONO]\n"
           "SCANDISK /FRAGMENT [drive:][path]filename\n\n"
           "  drive:      The drives to check; the current one when none is given.\n"
           "  /ALL        Checks every local drive.\n"
           "  /CHECKONLY  Checks, and fixes nothing; no surface scan unless /SURFACE.\n"
           "  /AUTOFIX    Fixes what it finds without asking, and keeps no undo\n"
           "              information.\n"
           "  /CUSTOM     Does what the [Custom] section of SCANDISK.INI says.\n"
           "  /NOSAVE     With /AUTOFIX, frees lost clusters rather than saving them as\n"
           "              files.\n"
           "  /SURFACE    Scans the surface of each drive without asking.\n"
           "  /MONO       Shows ScanDisk's screens for a monochrome display.\n"
           "  /NOSUMMARY  Leaves out the summary of each drive.\n"
           "  /UNDO       Undoes the repairs, with the undo file " UNDO_NAME " on drive: or\n"
           "              the first drive that has one.\n"
           "  /FRAGMENT   Says how many pieces each file is in; wildcards are allowed.\n\n"
           "ScanDisk checks the media descriptor, the file allocation tables, the\n"
           "directory structure, the file system and the free space of FAT and exFAT\n"
           "drives, and their surface. It asks before each repair, and can keep what the\n"
           "repairs change in an undo file on another drive. With its output redirected\n"
           "it fixes only with /AUTOFIX.\n");
}

int main(int argc, char **argv)
{
    int          drives[26], count = 0;
    bool         all = false, undo = false;
    const char  *fragment_spec = NULL;
    scan_options options       = {.summary = true};

    if(argc) program_path = argv[0];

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
        else if(!dos64_stricmp(a, "/ALL"))
            all = true;
        else if(!dos64_stricmp(a, "/NOSUMMARY"))
            options.summary = false;
        else if(!dos64_stricmp(a, "/SURFACE"))
            options.surface = true;
        else if(!dos64_stricmp(a, "/CHECKONLY"))
            options.check_only = true;
        else if(!dos64_stricmp(a, "/MONO"))
            options.mono = true;
        else if(!dos64_stricmp(a, "/AUTOFIX"))
            options.autofix = true;
        else if(!dos64_stricmp(a, "/NOSAVE"))
            options.nosave = true;
        else if(!dos64_stricmp(a, "/UNDO"))
            undo = true;
        else if(!dos64_stricmp(a, "/FRAGMENT"))
        {
            if(i + 1 >= argc)
            {
                printf("Required parameter missing - /FRAGMENT\n");
                return 2;
            }

            fragment_spec = argv[++i];
        }
        else if(!dos64_stricmp(a, "/CUSTOM"))
            options.custom = true;
        else
        {
            printf("Invalid parameter - %s\n", a);
            return 2;
        }
    }

    if(options.check_only + options.autofix + options.custom > 1)
    {
        printf("/CHECKONLY, /AUTOFIX and /CUSTOM cannot be used together.\n");
        return 2;
    }

    // SCANDISK.INI, beside SCANDISK.EXE: [Environment] always, [Custom] with /CUSTOM.
    char ini_path[260];

    ini_defaults(&options.ini);
    ini_location(argc ? argv[0] : "", ini_path, sizeof(ini_path));
    ini_read(&options.ini, ini_path);

    if(options.ini.display == 'M') options.mono = true;

    screen_use_mouse(options.ini.mouse);

    if(fragment_spec) return fragment(fragment_spec, &options);

    if(undo) return undo_repairs(count ? (char)('A' + drives[0] - 1) : 0, dos64_is_console(1), options.mono);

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

    // ScanDisk's screens on the console, unless SCANDISK.INI's Display is Off; a report where the output goes
    // elsewhere.
    bool               screen = dos64_is_console(1) && options.ini.display != 'O';
    int                worst = 0, checked = 0;
    char               letters[26];
    int                results[26];
    unsigned long long found[26], fixed[26];

    for(int i = 0; i < count; i++)
    {
        scan_job    job;
        const char *why;
        int         result;

        job.options = &options;

        if(!job_open(&job, drives[i], &why))
        {
            printf("%s - %c:\n", why, 'A' + drives[i] - 1);
            result = 2;
        }
        else
        {
            result = screen ? screen_scan(&job, &options) : report_scan(&job, &options);

            // /CUSTOM's SaveLog: each drive's log, added to the last or in its place.
            if(options.custom && options.ini.save_log != 'F' && result != 2)
            {
                char path[32];

                log_save(&job, path, sizeof(path), options.ini.save_log == 'A' && checked > 0);
            }

            letters[checked] = job.letter;
            results[checked] = result;
            found[checked]   = job.report.errors;
            fixed[checked]   = job.report.fixed;
            checked++;
        }

        job_close(&job);

        if(result > worst) worst = result;

        // Exit in the screens ends ScanDisk.
        if(result == 3) break;
    }

    // /CUSTOM's AllSummary: a line for each drive, always or when one had problems.
    char every = options.custom ? options.ini.all_summary : 'F';

    if(checked > 1 && (every == 'O' || (every == 'A' && worst)))
    {
        printf("\nScanDisk checked %d drives:\n", checked);

        for(int i = 0; i < checked; i++)
            if(!found[i])
                printf("  %c: no problems%s\n", letters[i], results[i] == 3 ? ", stopped" : "");
            else
                printf("  %c: %llu problems, %llu fixed%s\n", letters[i], found[i], fixed[i],
                       results[i] == 3 ? ", stopped" : "");
    }

    return worst > 2 ? 2 : worst;
}