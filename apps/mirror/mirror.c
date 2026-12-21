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
 * @file mirror.c
 * @brief MIRROR: saves a FAT or exFAT drive's system area for UNFORMAT, and the disks' partition tables (D196).
 *
 *     MIRROR [drive: [...]] [/1] [/Tdrive[-entries] [...]]
 *     MIRROR /U
 *     MIRROR /PARTN
 *
 * The image, \MIRROR.FIL, holds the boot area, the FATs and the root directory, and on exFAT the allocation bitmap
 * and the up-case table, as they are now; \MIRORSAV.FIL finds it. The image saved before is kept as \MIRROR.BAK
 * unless /1 is given. /PARTN writes PARTNSAV.FIL, on a drive the user names, with every fixed disk's partition
 * tables, for UNFORMAT /PARTN. /T starts the Delete Tracker on a drive, as UNDELETE /T does but without saving it in
 * UNDELETE.INI, and /U stops it on every drive (D198).
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <base/crc32.h>
#include <dos64.h>
#include <ioctl.h>
#include <mirror/volume.h>

#define DRIVES     26
#define RANGES_MAX 256  ///< Ranges saved of a drive: its system area and the runs of a few cluster chains.
#define SAVE_RUNS  30   ///< Runs of MIRROR.FIL that MIRORSAV.FIL holds.

/** A drive being mirrored: its layout and where its FAT is. */
typedef struct
{
    mirror_drive  d;
    mirror_layout layout;
    uint64_t      fat;       ///< The FAT's first sector.
    uint64_t      clusters;  ///< Clusters of the volume.
    uint8_t      *sector;    ///< The FAT sector last read.
    uint64_t      cached;    ///< Its number, or UINT64_MAX.
} volume;

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static uint64_t get64(const uint8_t *p) { return get32(p) | (uint64_t)get32(p + 4) << 32; }

static void usage(void)
{
    printf("Saves a drive's system area, for UNFORMAT to put back, and starts the\n"
           "Delete Tracker.\n\n"
           "MIRROR [drive: [...]] [/1] [/Tdrive[-entries] [...]]\n"
           "MIRROR /U\n"
           "MIRROR /PARTN\n\n"
           "  drive:   A FAT or exFAT drive to save; the current one when none is given.\n"
           "  /1       Keeps only the newest image, with no MIRROR.BAK.\n"
           "  /Tdrive  Starts the Delete Tracker on the drive, remembering the number\n"
           "           of deleted files given, from 1 to 999, or its size's number.\n"
           "  /U       Stops the Delete Tracker on every drive.\n"
           "  /PARTN   Saves the fixed disks' partition tables in PARTNSAV.FIL.\n\n"
           "The image is MIRROR.FIL, in the drive's root directory, found through\n"
           "MIRORSAV.FIL. FORMAT saves one too, unless given /U.\n");
}

/** The FAT entry of @p cluster: FAT32's and exFAT's are four bytes. False when the FAT cannot be read. */
static bool fat_entry(volume *v, uint32_t cluster, uint32_t *next)
{
    uint64_t byte = (uint64_t)cluster * 4, sector = v->fat + byte / v->d.sector_size;

    if(sector != v->cached)
    {
        if(!mirror_drive_read(&v->d, sector, 1, v->sector)) return false;

        v->cached = sector;
    }

    *next = get32(v->sector + byte % v->d.sector_size);

    if(v->layout.filesystem == MIRROR_FAT32) *next &= 0x0FFFFFFF;

    return true;
}

/** Adds a run of sectors, joined to the last one when it follows it. */
static bool add_range(mirror_range *ranges, uint32_t *count, uint64_t sector, uint64_t sectors)
{
    if(*count && ranges[*count - 1].sector + ranges[*count - 1].count == sector)
    {
        ranges[*count - 1].count += sectors;
        return true;
    }

    if(*count == RANGES_MAX) return false;

    ranges[(*count)++] = (mirror_range){sector, sectors};
    return true;
}

static uint64_t cluster_sector(const volume *v, uint32_t cluster)
{ return v->layout.system_sectors + (uint64_t)(cluster - 2) * v->layout.cluster_sectors; }

/**
 * Adds the sectors of the cluster chain from @p first; an exFAT chain the FAT does not hold, with an entry of 0, is
 * taken as @p length bytes of clusters one after another.
 */
static bool add_chain(volume *v, uint32_t first, uint64_t length, mirror_range *ranges, uint32_t *count)
{
    uint32_t cluster = first;

    for(uint64_t n = 0; n < v->clusters && cluster >= 2 && cluster < v->clusters + 2; n++)
    {
        uint32_t next;

        if(!fat_entry(v, cluster, &next)) return false;

        if(!add_range(ranges, count, cluster_sector(v, cluster), v->layout.cluster_sectors)) return false;

        if(next == 0 && v->layout.filesystem == MIRROR_EXFAT)
        {
            uint64_t bytes = (uint64_t)v->layout.cluster_sectors * v->d.sector_size;
            uint64_t rest  = length > bytes ? (length - bytes + bytes - 1) / bytes : 0;

            if(rest > v->clusters + 1 - cluster) rest = v->clusters + 1 - cluster;

            return !rest || add_range(ranges, count, cluster_sector(v, cluster + 1), rest * v->layout.cluster_sectors);
        }

        length  = length > (uint64_t)v->layout.cluster_sectors * v->d.sector_size
                      ? length - (uint64_t)v->layout.cluster_sectors * v->d.sector_size
                      : 0;
        cluster = next;
    }

    return true;
}

/** exFAT's allocation bitmaps and up-case table, from the root directory's entries. */
static bool add_exfat_tables(volume *v, const mirror_range *root, uint32_t root_count, mirror_range *ranges,
                             uint32_t *count)
{
    uint8_t *sector = malloc(v->d.sector_size);
    bool     ok     = sector != NULL;

    for(uint32_t r = 0; ok && r < root_count; r++)
        for(uint64_t s = 0; ok && s < root[r].count; s++)
        {
            ok = mirror_drive_read(&v->d, root[r].sector + s, 1, sector);

            for(uint32_t e = 0; ok && e < v->d.sector_size; e += 32)
            {
                uint8_t type = sector[e];

                if(type == 0x00)
                {
                    free(sector);
                    return true;
                }

                if(type == 0x81 || type == 0x82)
                    ok = add_chain(v, get32(sector + e + 20), get64(sector + e + 24), ranges, count);
            }
        }

    free(sector);
    return ok;
}

/** The sectors MIRROR saves of a drive: its system area, and the root directory's clusters and exFAT's tables. */
static bool drive_ranges(volume *v, const uint8_t *boot, mirror_range *ranges, uint32_t *count)
{
    *count = 0;

    // exFAT's: the main and backup boot regions, then the FATs, without the alignment between them.
    if(v->layout.filesystem == MIRROR_EXFAT)
    {
        add_range(ranges, count, 0, 24);
        add_range(ranges, count, get32(boot + 80), (uint64_t)get32(boot + 84) * (boot[110] ? boot[110] : 1));
    }
    else
        add_range(ranges, count, 0, v->layout.system_sectors);

    if(v->layout.filesystem == MIRROR_FAT12 || v->layout.filesystem == MIRROR_FAT16) return true;

    uint32_t root;

    if(v->layout.filesystem == MIRROR_FAT32)
    {
        v->fat = get16(boot + 14);
        root   = get32(boot + 44);
    }
    else
    {
        v->fat = get32(boot + 80);
        root   = get32(boot + 96);
    }

    v->clusters = (v->layout.sectors - v->layout.system_sectors) / v->layout.cluster_sectors;
    v->cached   = UINT64_MAX;

    uint32_t first = *count;

    if(!add_chain(v, root, 0, ranges, count)) return false;

    if(v->layout.filesystem != MIRROR_EXFAT) return true;

    // The root's runs, apart, as the tables' runs are added after them.
    mirror_range root_runs[RANGES_MAX];
    uint32_t     root_count = *count - first;

    memcpy(root_runs, ranges + first, root_count * sizeof(mirror_range));
    return add_exfat_tables(v, root_runs, root_count, ranges, count);
}

/** Saves one drive's system area: false when it could not. */
static bool mirror_one(int drive, bool keep_last)
{
    static mirror_range ranges[RANGES_MAX];
    static mirror_range runs[MIRROR_RUNS_MAX];
    char                letter = (char)('A' + drive - 1);
    volume              v      = {0};
    uint32_t            count, run_count;

    printf("Saving the system area of drive %c:\n", letter);

    // What the volume's files have waiting goes to the disk first, so that the sectors read are the volume's own.
    dos64_commit_buffers(0);

    if(!mirror_drive_open(drive, &v.d) || !(v.sector = malloc(v.d.sector_size)) ||
       !mirror_drive_read(&v.d, 0, 1, v.sector) || !mirror_layout_read(v.sector, v.d.sector_size, &v.layout))
    {
        printf("Drive %c: is not a FAT or exFAT drive MIRROR can save.\n", letter);
        free(v.sector);
        return false;
    }

    uint8_t *boot = malloc(v.d.sector_size);
    bool     ok   = boot != NULL;

    if(ok) memcpy(boot, v.sector, v.d.sector_size);

    if(ok && !drive_ranges(&v, boot, ranges, &count))
    {
        printf("Drive %c:'s FAT or root directory cannot be read.\n", letter);
        ok = false;
    }

    free(boot);
    free(v.sector);

    if(!ok) return false;

    mirror_status status =
        mirror_save_image(&v.d, MIRROR_BY_MIRROR, ranges, count, NULL, 0, keep_last, runs, MIRROR_RUNS_MAX, &run_count);

    switch(status)
    {
        case MIRROR_OK:
            break;
        case MIRROR_E_SPACE:
            printf("There is not enough room on drive %c: for MIRROR.FIL.\n", letter);
            return false;
        case MIRROR_E_DRIVE:
            printf("Drive %c: cannot be read.\n", letter);
            return false;
        default:
            printf("MIRROR.FIL cannot be written on drive %c:.\n", letter);
            return false;
    }

    if(run_count > SAVE_RUNS || !mirror_write_save_file(&v.d, runs, run_count))
    {
        printf("MIRORSAV.FIL cannot be written on drive %c:%s.\n", letter,
               run_count > SAVE_RUNS ? ": MIRROR.FIL is in too many pieces; DEFRAG the drive" : "");
        return false;
    }

    printf("Drive %c:'s system area is saved.\n", letter);
    return true;
}

/** Writes one disk's record and partition tables to PARTNSAV.FIL. */
static bool save_disk(int64_t handle, uint8_t number, const dos64_disk_info *info)
{
    mirror_drive d = {number, info->sector_size, info->sectors};
    mirror_partn record;
    uint8_t     *sector1 = malloc(info->sector_size), bytes[MIRROR_PARTN_RECORD];
    bool         ok      = sector1 && mirror_drive_read(&d, 1, 1, sector1);

    if(!ok)
    {
        free(sector1);
        return false;
    }

    memset(&record, 0, sizeof(record));
    mirror_partn_ranges(sector1, info->sector_size, info->sectors, &record);
    record.disk = number;
    free(sector1);

    uint64_t sectors = 0;

    for(uint32_t r = 0; r < record.range_count; r++) sectors += record.ranges[r].count;

    uint8_t *data = malloc((size_t)(sectors * info->sector_size)), *p = data;

    for(uint32_t r = 0; data && r < record.range_count; r++)
    {
        if(!mirror_drive_read(&d, record.ranges[r].sector, record.ranges[r].count, p))
        {
            free(data);
            return false;
        }

        p += record.ranges[r].count * info->sector_size;
    }

    if(!data) return false;

    size_t length   = (size_t)(sectors * info->sector_size);
    record.data_crc = base_crc32(0, data, length);
    mirror_partn_write(bytes, &record);
    ok = dos64_write(handle, bytes, sizeof(bytes)) == (int64_t)sizeof(bytes) &&
         dos64_write(handle, data, length) == (int64_t)length;
    free(data);
    return ok;
}

/** MIRROR /PARTN: every fixed disk's partition tables, into PARTNSAV.FIL on a drive the user names. */
static int save_partitions(void)
{
    char line[64];

    printf("The partition tables of the fixed disks are saved in PARTNSAV.FIL, for\n"
           "UNFORMAT /PARTN to put back. Keep it on a diskette, away from the disks.\n\n"
           "Drive to save it on (Enter for A:)? ");
    fflush(stdout);

    if(!fgets(line, sizeof(line), stdin)) return 1;

    char letter = (char)toupper((unsigned char)line[0]);

    if(letter == '\n' || letter == '\r' || !letter) letter = 'A';

    if(letter < 'A' || letter > 'Z')
    {
        printf("Invalid drive.\n");
        return 1;
    }

    char path[32];

    snprintf(path, sizeof(path), "%c:\\PARTNSAV.FIL", letter);

    if(dos64_get_attributes(path) >= 0) dos64_set_attributes(path, 0);

    int64_t handle = dos64_open(path, DOS64_OPEN_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_TRUNCATE, 0);

    if(handle < 0)
    {
        printf("%s cannot be created.\n", path);
        return 1;
    }

    bool ok    = true;
    int  saved = 0;

    for(int n = 0; ok && n < 64; n++)
    {
        dos64_disk_info info;

        if(dos64_ioctl(DOS64_DISK_FIRST + n, DOS64_IOCTL_DISK_INFO, (uint64_t)&info) < 0) break;

        if(info.removable || !info.media_present || !info.sector_size) continue;

        ok = save_disk(handle, (uint8_t)(DOS64_DISK_FIRST + n), &info);

        if(ok)
        {
            printf("Disk %d (%s): partition tables saved.\n", n + 1, info.name);
            saved++;
        }
    }

    // The record that ends the file.
    uint8_t      end[MIRROR_PARTN_RECORD];
    mirror_partn last = {0};

    mirror_partn_write(end, &last);
    ok = ok && dos64_write(handle, end, sizeof(end)) == (int64_t)sizeof(end);
    ok = dos64_close(handle) >= 0 && ok;

    if(!ok)
    {
        printf("PARTNSAV.FIL cannot be written.\n");
        return 1;
    }

    if(!saved) printf("There are no fixed disks to save.\n");

    printf("\nThe partition tables are saved in %s.\n", path);
    return 0;
}

/** /T: the Delete Tracker on @p drive (1 for A:), remembering @p entries files, or its size's number with 0. */
static bool start_tracker(int drive, uint32_t entries)
{
    dos64_delete_protection p;

    if(dos64_get_protection(drive, &p) < 0) return false;

    p.mode    = DOS64_PROTECT_TRACKER;
    p.entries = entries;

    if(dos64_set_protection(drive, &p) < 0) return false;

    printf("The Delete Tracker protects drive %c:.\n", 'A' + drive - 1);
    return true;
}

/** /U: the Delete Tracker stopped on every drive; the Sentry stays. */
static int stop_trackers(void)
{
    for(int drive = 1; drive <= DRIVES; drive++)
    {
        dos64_delete_protection p;

        if(dos64_get_protection(drive, &p) >= 0 && p.mode == DOS64_PROTECT_TRACKER)
        {
            p.mode = DOS64_PROTECT_NONE;
            dos64_set_protection(drive, &p);
        }
    }

    printf("The Delete Tracker is stopped.\n");
    return 0;
}

int main(int argc, char **argv)
{
    bool     drives[DRIVES + 1] = {false}, any = false, keep_last = true, partn = false, tracked = false;
    uint32_t track[DRIVES + 1]   = {0};
    bool     tracker[DRIVES + 1] = {false};

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(a[0] == '/')
        {
            if(!strcmp(a, "/?"))
            {
                usage();
                return 0;
            }
            else if(!strcmp(a, "/1"))
                keep_last = false;
            else if(!dos64_stricmp(a, "/PARTN"))
                partn = true;
            else if(!dos64_stricmp(a, "/U"))
                return stop_trackers();
            else if(toupper((unsigned char)a[1]) == 'T' && isalpha((unsigned char)a[2]) && (!a[3] || a[3] == '-'))
            {
                int      drive   = toupper((unsigned char)a[2]) - 'A' + 1;
                uint32_t entries = a[3] ? (uint32_t)strtoul(a + 4, NULL, 10) : 0;

                if(a[3] && (entries < 1 || entries > 999))
                {
                    printf("Invalid number of entries - %s\n", a);
                    return 1;
                }

                tracker[drive] = tracked = true;
                track[drive]             = entries;
            }
            else
            {
                printf("Invalid switch - %s\n", a);
                return 1;
            }

            continue;
        }

        if(!isalpha((unsigned char)a[0]) || a[1] != ':' || a[2])
        {
            printf("Invalid drive - %s\n", a);
            return 1;
        }

        drives[toupper((unsigned char)a[0]) - 'A' + 1] = true;
        any                                            = true;
    }

    if(partn)
    {
        if(any || !keep_last || tracked)
        {
            printf("/PARTN is given alone.\n");
            return 1;
        }

        return save_partitions();
    }

    int failed = 0;

    for(int drive = 1; drive <= DRIVES; drive++)
        if(tracker[drive] && !start_tracker(drive, track[drive])) failed++;

    // /T alone saves no drive.
    if(!any && tracked) return failed ? 1 : 0;

    if(!any) drives[dos64_get_drive() + 1] = true;

    for(int drive = 1; drive <= DRIVES; drive++)
        if(drives[drive] && !mirror_one(drive, keep_last)) failed++;

    return failed ? 1 : 0;
}