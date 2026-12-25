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
 * @file chkdsk.c
 * @brief CHKDSK: reports a volume's state and the errors on it; SCANDISK repairs them (D038).
 *
 * The report follows MS-DOS's: the label and when it was written, the serial number, the space in hidden files,
 * directories and user files and what is free, and the allocation units. With a file name, CHKDSK says which of the
 * files are fragmented; /V lists every file. /F is not available: CHKDSK changes nothing and sends the user to
 * SCANDISK.
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <fs/check.h>
#include <fs/names.h>
#include <ioctl.h>
#include <nls/dbcsfile.h>
#include <shell/listing.h>

/** Room for a path as listings show it: 260 characters of up to four bytes each in UTF-8. */
#define LISTED_BYTES 1040

typedef struct
{
    int      drive;  ///< 1 for A:.
    char     letter;
    bool     verbose;
    char     directory[260];  ///< With a file name: the directory to look in, "\DIR", in capitals.
    char     pattern[64];     ///< The file name, perhaps with wildcards, in capitals; empty without one.
    unsigned fragmented, matched;
    uint32_t sector_size;
} chkdsk_job;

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
    const chkdsk_job *job = context;
    uint32_t          per = job->sector_size && job->sector_size <= 1024 * 1024 ? 1024 * 1024 / job->sector_size : 1;

    for(uint32_t done = 0; done < count;)
    {
        uint32_t             n       = count - done < per ? count - done : per;
        dos64_sector_request request = {
            .sector = sector + done, .count = n, .buffer = (uint8_t *)buffer + (size_t)done * job->sector_size};

        if(dos64_ioctl(job->drive, DOS64_IOCTL_READ_SECTORS, (uint64_t)&request) < 0) return false;

        done += n;
    }

    return true;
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

/**
 * A path of the volume as CHKDSK shows it, with the drive letter: each name the code page does not spell (an exFAT long
 * name, a Greek one with code page 437) by its 8.3 alias, as DIR lists it.
 */
static const char *shown(const chkdsk_job *job, const char *path, char *out, size_t size)
{
    char whole[300];

    snprintf(whole, sizeof(whole), "%c:%s", job->letter, path);
    return shell_list_path(whole, out, size);
}

static void problem(void *context, fs_check_area area, const char *path, const char *text)
{
    (void)area;

    const chkdsk_job *job = context;

    char listed[LISTED_BYTES];

    if(*path)
        printf("%s\n   %s\n", shown(job, path, listed, sizeof(listed)), text);
    else
        printf("The volume %s\n", text);
}

static void file(void *context, const char *path, uint8_t attributes, uint64_t size, uint32_t fragments)
{
    chkdsk_job *job = context;

    (void)size;

    char listed[LISTED_BYTES];

    if(job->verbose) printf("%s\n", shown(job, path, listed, sizeof(listed)));

    if(!job->pattern[0] || (attributes & FS_ATTR_DIRECTORY)) return;

    // The files the name given matches, in the directory it names.
    const char *slash     = strrchr(path, '\\');
    size_t      directory = slash > path ? (size_t)(slash - path) : 1;

    if(strlen(job->directory) != directory || dos64_strnicmp(path, job->directory, directory) ||
       !fs_wildcard_match(job->pattern, slash + 1))
        return;

    job->matched++;

    if(fragments > 1)
    {
        job->fragmented++;
        printf("%s\n   Contains %u non-contiguous blocks\n", shown(job, path, listed, sizeof(listed)), fragments);
    }
}

/** Reads the name given, as a directory to look in and a name to match there. */
static void split_name(chkdsk_job *job, const char *spec)
{
    char cwd[260];

    if(spec[0] == '\\')
        snprintf(cwd, sizeof(cwd), "%s", spec);
    else
    {
        char here[260];

        // The drive's current directory, without its letter.
        if(dos64_getcwd(job->drive, here, sizeof(here)) < 0) snprintf(here, sizeof(here), "%c:\\", job->letter);

        const char *rest = here[1] == ':' ? here + 2 : here;

        snprintf(cwd, sizeof(cwd), "%s%s%s", rest, rest[strlen(rest) - 1] == '\\' ? "" : "\\", spec);
    }

    char *slash = strrchr(cwd, '\\');

    snprintf(job->pattern, sizeof(job->pattern), "%s", slash + 1);
    *slash = '\0';
    snprintf(job->directory, sizeof(job->directory), "%s", cwd[0] ? cwd : "\\");
}

/** True when @p drive (1 for A:) is a SUBST drive: a directory of another drive, not a volume. */
static bool substituted(int drive)
{
    dos64_drive_info info;

    return dos64_get_drive_info(drive, &info) >= 0 &&
           (info.flags & (DOS64_DRIVE_FLAG_SUBST | DOS64_DRIVE_FLAG_ASSIGNED));
}

int main(int argc, char **argv)
{
    chkdsk_job  job  = {0};
    bool        fix  = false;
    const char *spec = NULL;

    if(argc) program_path = argv[0];

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(!strcmp(a, "/?"))
        {
            printf("Reports the state of a disk, and the errors on it.\n\n"
                   "CHKDSK [drive:][[path]filename] [/V]\n\n"
                   "  [drive:][path]filename  The files to report fragmentation for.\n"
                   "  /V                      Lists every file and directory.\n\n"
                   "CHKDSK changes nothing: SCANDISK repairs what it finds.\n");
            return 0;
        }

        if(!dos64_stricmp(a, "/V"))
            job.verbose = true;
        else if(!dos64_stricmp(a, "/F"))
            fix = true;
        else if(a[0] == '/')
        {
            printf("Invalid parameter - %s\n", a);
            return 1;
        }
        else
        {
            if(isalpha((unsigned char)a[0]) && a[1] == ':')
            {
                job.drive = toupper((unsigned char)a[0]) - 'A' + 1;
                a += 2;
            }

            if(*a) spec = a;
        }
    }

    if(!job.drive) job.drive = (int)dos64_get_drive() + 1;

    job.letter = (char)('A' + job.drive - 1);

    if(fix) printf("CHKDSK does not repair disks: run SCANDISK %c: to correct the errors it finds.\n\n", job.letter);

    dos64_disk_info info;

    if(substituted(job.drive))
    {
        printf("Cannot CHKDSK a SUBSTed or ASSIGNed drive\n");
        return 1;
    }

    if(dos64_ioctl(job.drive, DOS64_IOCTL_DISK_INFO, (uint64_t)&info) < 0)
    {
        printf("Invalid drive specification\n");
        return 1;
    }

    if(info.kind == DOS64_DRIVE_CDROM)
    {
        printf("CHKDSK cannot check a CD-ROM drive\n");
        return 1;
    }

    if(spec) split_name(&job, spec);

    job.sector_size = info.sector_size;

    fs_device          device    = {.sector_size = info.sector_size,
                                    .sectors     = info.sectors,
                                    .read_only   = true,
                                    .read        = read_sectors,
                                    .context     = &job,
                                    .allocate    = malloc,
                                    .free        = free,
                                    .codepage    = active_codepage()};
    fs_check_callbacks callbacks = {.problem = problem, .file = file, .context = &job};
    fs_check_report    r;
    fs_status          status = fs_check(&device, &r, &callbacks);

    if(status == FS_NOT_FS)
    {
        printf("Drive %c: has no FAT or exFAT file system\n", job.letter);
        return 1;
    }

    if(status != FS_OK)
    {
        printf("Unable to check drive %c: %s\n", job.letter,
               status == FS_NO_MEMORY ? "there is not enough memory for its FAT" : "it cannot be read");
        return 1;
    }

    if(r.lost_clusters)
        printf("%llu lost allocation unit%s found in %llu chain%s.\n", (unsigned long long)r.lost_clusters,
               r.lost_clusters == 1 ? "" : "s", (unsigned long long)r.lost_chains, r.lost_chains == 1 ? "" : "s");

    if(r.errors) printf("\n");

    char               a[32], b[32];
    unsigned long long unit = r.cluster_size;

    if(r.label[0] && r.label_time.year)
    {
        unsigned hour = r.label_time.hour % 12 ? r.label_time.hour % 12 : 12;

        printf("Volume %s created %02u-%02u-%04u %u:%02u%c\n", r.label, r.label_time.month, r.label_time.day,
               r.label_time.year, hour, r.label_time.minute, r.label_time.hour < 12 ? 'a' : 'p');
    }
    else if(r.label[0])
        printf("Volume %s\n", r.label);

    printf("Volume Serial Number is %04X-%04X\n\n", (unsigned)(r.serial >> 16), (unsigned)(r.serial & 0xFFFF));
    printf("%15s bytes total disk space\n", grouped(r.clusters * unit, a, sizeof(a)));

    if(r.bad_clusters) printf("%15s bytes in bad sectors\n", grouped(r.bad_clusters * unit, a, sizeof(a)));

    printf("%15s bytes in %s hidden files\n", grouped(r.hidden_clusters * unit, a, sizeof(a)),
           grouped(r.hidden_files, b, sizeof(b)));
    printf("%15s bytes in %s directories\n", grouped(r.directory_clusters * unit, a, sizeof(a)),
           grouped(r.directories, b, sizeof(b)));
    printf("%15s bytes in %s user files\n", grouped(r.file_clusters * unit, a, sizeof(a)),
           grouped(r.files, b, sizeof(b)));

    if(r.lost_clusters) printf("%15s bytes in lost allocation units\n", grouped(r.lost_clusters * unit, a, sizeof(a)));

    printf("%15s bytes available on disk\n\n", grouped(r.free_clusters * unit, a, sizeof(a)));
    printf("%15s bytes in each allocation unit\n", grouped(unit, a, sizeof(a)));
    printf("%15s total allocation units on disk\n", grouped(r.clusters, a, sizeof(a)));
    printf("%15s available allocation units on disk\n", grouped(r.free_clusters, a, sizeof(a)));

    if(spec)
    {
        printf("\n");

        if(!job.matched)
            printf("File not found - %s\n", spec);
        else if(!job.fragmented)
            printf("All specified file(s) are contiguous.\n");
    }

    if(r.errors)
    {
        printf("\n%llu error%s found. Run SCANDISK %c: to correct %s.\n", (unsigned long long)r.errors,
               r.errors == 1 ? "" : "s", job.letter, r.errors == 1 ? "it" : "them");
        return 1;
    }

    return 0;
}