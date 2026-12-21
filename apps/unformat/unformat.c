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
 * @file unformat.c
 * @brief UNFORMAT: puts a FAT or exFAT drive back from the image MIRROR or FORMAT saved, and the disks' partition
 * tables from MIRROR /PARTN's PARTNSAV.FIL (D196).
 *
 *     UNFORMAT drive: [/J] [/L] [/TEST] [/P]
 *     UNFORMAT drive: /U [/L] [/TEST] [/P]
 *     UNFORMAT /PARTN [/L]
 *
 * The image is found through \MIRORSAV.FIL, or the one saved before it in \MIRROR.BAK, whose sectors MIRROR and a safe
 * FORMAT left alone; with the drive locked, its saved sectors are written back where they were read from. Without an
 * image, or with /U, the FAT or exFAT volume is rebuilt from the directories left in its data area (scan.c,
 * scan_exfat.c).
 */

#include <ctype.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <base/crc32.h>
#include <dos64.h>
#include <ioctl.h>
#include <mirror/volume.h>

#include "scan.h"

static int64_t printer = -1;  ///< PRN, with /P.

static void out(const char *format, ...) __attribute__((format(printf, 1, 2)));

/** Writes to the screen, and with /P to the printer too. */
static void out(const char *format, ...)
{
    char    text[1024];
    va_list args;

    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);

    fputs(text, stdout);
    fflush(stdout);

    if(printer >= 0)
        for(const char *p = text; *p; p++)
        {
            if(*p == '\n') dos64_write(printer, "\r", 1);

            dos64_write(printer, p, 1);
        }
}

static void usage(void)
{
    out("Puts a drive back as MIRROR or FORMAT saved it, or the disks' partition\n"
        "tables as MIRROR /PARTN saved them.\n\n"
        "UNFORMAT drive: [/J] [/L] [/TEST] [/P]\n"
        "UNFORMAT drive: /U [/L] [/TEST] [/P]\n"
        "UNFORMAT /PARTN [/L]\n\n"
        "  drive:   The drive to put back.\n"
        "  /J       Only checks the image against the drive; writes nothing.\n"
        "  /U       Rebuilds the drive from the directories left on it, without\n"
        "           an image.\n"
        "  /L       Lists the files of the drive put back, or found; with /PARTN,\n"
        "           the partitions saved.\n"
        "  /TEST    Shows what would be written, or found; writes nothing.\n"
        "  /P       Sends the messages to the printer too.\n"
        "  /PARTN   Puts back the partition tables from PARTNSAV.FIL.\n");
}

static int read_key(void)
{
    int key = (int)(dos64_console_read(0) & 0xFF);

    if(!key) dos64_console_read(0);

    return key;
}

/** Asks until one of @p keys, upper case, or Esc, is pressed; returns it. */
static int ask(const char *question, const char *keys)
{
    out("%s", question);

    for(;;)
    {
        int key = toupper(read_key());

        if(key == 27 || (key && strchr(keys, key)))
        {
            out("%c\n", key == 27 ? ' ' : key);
            return key;
        }
    }
}

static const char *saved_by(const mirror_info *info) { return info->by == MIRROR_BY_FORMAT ? "FORMAT" : "MIRROR"; }

static const char *filesystem_name(const mirror_info *info)
{
    switch(info->filesystem)
    {
        case MIRROR_FAT12:
            return "FAT12";
        case MIRROR_FAT16:
            return "FAT16";
        case MIRROR_FAT32:
            return "FAT32";
        default:
            return "exFAT";
    }
}

static void describe(const char *which, const mirror_info *info)
{
    // FAT's boot sector says NO NAME for a volume without a label.
    bool labelled = info->label[0] && strncmp(info->label, "NO NAME", 7);

    out("The %s image was saved by %s at %02u:%02u on %02u-%02u-%04u,\nof a %s volume%s%s.\n", which, saved_by(info),
        info->hour, info->minute, info->month, info->day, info->year, filesystem_name(info),
        labelled ? " labelled " : "", labelled ? info->label : "");
}

// ----- Comparing and writing back

typedef struct
{
    const mirror_drive *d;
    uint8_t            *current;
    uint64_t            differ;  ///< Sectors that differ from the image.
    bool                failed;
} compare;

static bool compare_piece(void *context, uint64_t sector, uint64_t count, const void *data)
{
    compare *c = context;

    if(!mirror_drive_read(c->d, sector, count, c->current))
    {
        c->failed = true;
        return false;
    }

    for(uint64_t i = 0; i < count; i++)
        if(memcmp(c->current + i * c->d->sector_size, (const uint8_t *)data + i * c->d->sector_size, c->d->sector_size))
            c->differ++;

    return true;
}

static bool write_piece(void *context, uint64_t sector, uint64_t count, const void *data)
{
    compare *c = context;

    if(!mirror_drive_write(c->d, sector, count, data))
    {
        c->failed = true;
        return false;
    }

    return true;
}

/** The sectors of the drive that differ from the image now; false when they cannot be read. */
static bool count_differences(const mirror_drive *d, const mirror_info *info, const mirror_range *ranges,
                              const mirror_range *runs, uint64_t *differ)
{
    compare c = {d, malloc((size_t)1024 * d->sector_size), 0, false};
    bool    ok;

    ok = c.current && mirror_read_data(d, info, ranges, runs, compare_piece, &c) && !c.failed;
    free(c.current);
    *differ = c.differ;
    return ok;
}

/** Lists the files of a directory and those below it, as /L does once the drive is put back. */
static void list_tree(const char *directory, unsigned depth)
{
    char            pattern[600];
    dos64_find_data found;

    snprintf(pattern, sizeof(pattern), "%s\\*", directory);

    int64_t search = dos64_find_first(pattern, 0x16, &found);

    if(search < 0 || depth > 32) return;

    do
    {
        if(!strcmp(found.name, ".") || !strcmp(found.name, "..")) continue;

        bool dir = found.info.attributes & DOS64_ATTR_DIRECTORY;

        if(dir)
            out("%s\\%s  <DIR>\n", directory, found.name);
        else
            out("%s\\%s  %llu\n", directory, found.name, (unsigned long long)found.info.size);

        if(dir)
        {
            char path[600];

            snprintf(path, sizeof(path), "%s\\%s", directory, found.name);
            list_tree(path, depth + 1);
        }
    } while(dos64_find_next(search, &found) >= 0);

    dos64_find_close(search);
}

static int rebuild_drive(int drive, bool list, bool test);

static void show_progress(void *context, unsigned percent)
{
    (void)context;
    printf("\r%3u percent searched.%s", percent, percent == 100 ? "\n" : "");
    fflush(stdout);
}

/** UNFORMAT drive: from the image. */
static int unformat_drive(int drive, bool check, bool list, bool test)
{
    char          letter = (char)('A' + drive - 1);
    mirror_drive  d;
    mirror_info   last, prior;
    mirror_range *last_ranges, *last_runs, *prior_ranges, *prior_runs;

    if(!mirror_drive_open(drive, &d))
    {
        out("Drive %c: cannot be read.\n", letter);
        return 1;
    }

    dos64_commit_buffers(0);

    mirror_status found     = mirror_find_image(&d, &last, &last_ranges, &last_runs);
    mirror_status found_bak = mirror_find_file_image(&d, "MIRROR.BAK", &prior, &prior_ranges, &prior_runs);

    if(found == MIRROR_E_DAMAGED) out("The image MIRORSAV.FIL names on drive %c: is damaged.\n", letter);

    // Without MIRORSAV.FIL, the image is looked for sector by sector.
    if(found != MIRROR_OK)
    {
        out("Searching drive %c: for an image...\n", letter);

        if((found = mirror_search_image(&d, &last, &last_ranges, &last_runs, show_progress, NULL)) == MIRROR_OK)
            out("An image was found.\n");
        else
            out("No image was found.\n");
    }

    if(found_bak == MIRROR_E_DAMAGED) out("The image in MIRROR.BAK on drive %c: is damaged.\n", letter);

    if(found != MIRROR_OK && found_bak != MIRROR_OK)
    {
        out("Drive %c: has no UNFORMAT information that can be used.\n", letter);

        if(check) return 1;

        out("\n");
        return rebuild_drive(drive, list, test);
    }

    out("UNFORMAT puts drive %c: back as the image says: files written to it since\n"
        "the image was saved are lost, and so are files the image's FAT no longer\n"
        "describes as they are now.\n\n",
        letter);

    if(found == MIRROR_OK) describe("last", &last);

    if(found_bak == MIRROR_OK) describe("prior", &prior);

    bool use_prior = found != MIRROR_OK;

    if(found == MIRROR_OK && found_bak == MIRROR_OK)
    {
        int key = ask("\nPress L to use the last image, P the prior one, or Esc to cancel: ", "LP");

        if(key == 27) return 1;

        use_prior = key == 'P';
    }

    const mirror_info  *info   = use_prior ? &prior : &last;
    const mirror_range *ranges = use_prior ? prior_ranges : last_ranges;
    const mirror_range *runs   = use_prior ? prior_runs : last_runs;
    int                 code   = 0;

    if(info->volume_sectors != d.sectors)
    {
        out("The image is of a volume of %llu sectors; drive %c: has %llu now.\n",
            (unsigned long long)info->volume_sectors, letter, (unsigned long long)d.sectors);
        code = 1;
        goto done;
    }

    uint64_t differ;

    if(!count_differences(&d, info, ranges, runs, &differ))
    {
        out("The image cannot be read.\n");
        code = 1;
        goto done;
    }

    out("\nThe image is checked: %llu of its %llu sectors differ from the drive now.\n", (unsigned long long)differ,
        (unsigned long long)info->data_sectors);

    if(test)
        for(uint32_t i = 0; i < info->range_count; i++)
            out("Would write sectors %llu to %llu.\n", (unsigned long long)ranges[i].sector,
                (unsigned long long)(ranges[i].sector + ranges[i].count - 1));

    if(check || test || !differ)
    {
        if(!differ) out("Drive %c: is as the image says; there is nothing to put back.\n", letter);

        goto done;
    }

    char question[64];

    snprintf(question, sizeof(question), "\nPut back the system area of drive %c: (Y/N)? ", letter);

    if(ask(question, "YN") != 'Y')
    {
        code = 1;
        goto done;
    }

    if(dos64_ioctl(drive, DOS64_IOCTL_LOCK_VOLUME, 0) < 0)
    {
        out("Drive %c: is in use: close the files open on it and try again.\n", letter);
        code = 1;
        goto done;
    }

    compare c = {&d, NULL, 0, false};
    bool    ok;

    ok = mirror_read_data(&d, info, ranges, runs, write_piece, &c) && !c.failed;
    dos64_ioctl(drive, DOS64_IOCTL_UNLOCK_VOLUME, 0);

    if(!ok)
    {
        out("Drive %c: could not be written; it may be unusable.\n", letter);
        code = 1;
        goto done;
    }

    out("Drive %c: is put back. Run CHKDSK on it to check its files.\n", letter);

    if(list)
    {
        char root[4] = {letter, ':', '\0'};

        out("\n");
        list_tree(root, 0);
    }

done:
    if(found == MIRROR_OK)
    {
        free(last_ranges);
        free(last_runs);
    }

    if(found_bak == MIRROR_OK)
    {
        free(prior_ranges);
        free(prior_runs);
    }

    return code;
}

// ----- Without an image

static bool drive_read(void *context, uint64_t sector, uint32_t count, void *buffer)
{ return mirror_drive_read(context, sector, count, buffer); }

static bool drive_write(void *context, uint64_t sector, uint32_t count, const void *buffer)
{ return mirror_drive_write(context, sector, count, buffer); }

static void print_found(void *context, const char *path, bool directory, uint64_t size, bool truncated)
{
    (void)context;

    if(directory)
        out("%s  <DIR>\n", path);
    else
        out("%s  %llu%s\n", path, (unsigned long long)size, truncated ? "  (cut)" : "");
}

/** UNFORMAT /U, and without an image: the volume rebuilt from the directories left in its data area. */
static int rebuild_drive(int drive, bool list, bool test)
{
    char         letter = (char)('A' + drive - 1);
    mirror_drive d;
    scan_result  result;

    if(!mirror_drive_open(drive, &d))
    {
        out("Drive %c: cannot be read.\n", letter);
        return 1;
    }

    fs_device device = {.sector_size = d.sector_size,
                        .sectors     = d.sectors,
                        .read        = drive_read,
                        .write       = drive_write,
                        .context     = &d,
                        .allocate    = malloc,
                        .free        = free};

    out("UNFORMAT looks for the directories left in drive %c:'s data area. The files\n"
        "that were in the root directory are lost, and the top directories come back\n"
        "as SUBDIR.1, SUBDIR.2 and on; files in pieces come back damaged.\n\n"
        "Searching the disk...\n",
        letter);

    dos64_commit_buffers(0);

    // A FAT volume, or else an exFAT one.
    scan_status (*rebuild)(const fs_device *, bool, scan_each, void *, scan_result *) = scan_fat;
    scan_status status = rebuild(&device, false, list || test ? print_found : NULL, NULL, &result);

    if(status == SCAN_NOT_FAT)
    {
        rebuild = scan_exfat;
        status  = rebuild(&device, false, list || test ? print_found : NULL, NULL, &result);
    }

    switch(status)
    {
        case SCAN_OK:
            break;
        case SCAN_NOT_FAT:
            out("Drive %c: has no FAT or exFAT filesystem to rebuild into.\n", letter);
            return 1;
        case SCAN_NONE:
            out("No directories were found on drive %c:.\n", letter);
            return 1;
        default:
            out("Drive %c: cannot be read.\n", letter);
            return 1;
    }

    out("\n%u directories and %u files found, %u of them cut short.\n", result.directories, result.files,
        result.truncated);

    if(test) return 0;

    char question[64];

    snprintf(question, sizeof(question), "\nRebuild drive %c: with them (Y/N)? ", letter);

    if(ask(question, "YN") != 'Y') return 1;

    if(dos64_ioctl(drive, DOS64_IOCTL_LOCK_VOLUME, 0) < 0)
    {
        out("Drive %c: is in use: close the files open on it and try again.\n", letter);
        return 1;
    }

    status = rebuild(&device, true, NULL, NULL, &result);
    dos64_ioctl(drive, DOS64_IOCTL_UNLOCK_VOLUME, 0);

    if(status != SCAN_OK)
    {
        out("Drive %c: could not be written; it may be unusable.\n", letter);
        return 1;
    }

    out("Drive %c: is rebuilt. Run CHKDSK on it to check its files.\n", letter);
    return 0;
}

// ----- Partition tables

static void list_partitions(const mirror_partn *record, const uint8_t *data)
{
    if(record->range_count == 2)
    {
        uint32_t entries = data[record->sector_size + 80] | data[record->sector_size + 81] << 8;

        out("  GPT, %u partition entries.\n", entries);
        return;
    }

    for(int i = 0; i < 4; i++)
    {
        const uint8_t *e     = data + 446 + i * 16;
        uint32_t       start = e[8] | e[9] << 8 | e[10] << 16 | (uint32_t)e[11] << 24;
        uint32_t       size  = e[12] | e[13] << 8 | e[14] << 16 | (uint32_t)e[15] << 24;

        if(e[4])
            out("  %d  type %02X%s  from sector %lu, %lu sectors\n", i + 1, e[4], e[0] & 0x80 ? "  active" : "",
                (unsigned long)start, (unsigned long)size);
    }
}

/** UNFORMAT /PARTN: the partition tables PARTNSAV.FIL holds, put back on the disks they are of. */
static int unformat_partitions(bool list)
{
    char line[64];

    out("UNFORMAT /PARTN puts back the partition tables MIRROR /PARTN saved.\n\n"
        "Drive with PARTNSAV.FIL (Enter for A:)? ");

    if(!fgets(line, sizeof(line), stdin)) return 1;

    char letter = (char)toupper((unsigned char)line[0]);

    if(letter == '\n' || letter == '\r' || !letter) letter = 'A';

    char path[32];

    snprintf(path, sizeof(path), "%c:\\PARTNSAV.FIL", letter);

    int64_t handle = dos64_open(path, DOS64_OPEN_READ, 0);

    if(handle < 0)
    {
        out("%s cannot be opened.\n", path);
        return 1;
    }

    int code = 0;

    for(;;)
    {
        uint8_t      bytes[MIRROR_PARTN_RECORD];
        mirror_partn record;

        if(dos64_read(handle, bytes, sizeof(bytes)) != (int64_t)sizeof(bytes) || !mirror_partn_read(bytes, &record))
        {
            out("PARTNSAV.FIL is damaged.\n");
            code = 1;
            break;
        }

        if(!record.disk) break;

        uint64_t sectors = 0;

        for(uint32_t r = 0; r < record.range_count; r++) sectors += record.ranges[r].count;

        size_t   length = (size_t)(sectors * record.sector_size);
        uint8_t *data   = malloc(length);

        if(!data || dos64_read(handle, data, length) != (int64_t)length ||
           base_crc32(0, data, length) != record.data_crc)
        {
            out("PARTNSAV.FIL is damaged.\n");
            free(data);
            code = 1;
            break;
        }

        int number = record.disk - DOS64_DISK_FIRST + 1;

        out("\nDisk %d, %llu sectors of %u bytes:\n", number, (unsigned long long)record.sectors, record.sector_size);

        if(list) list_partitions(&record, data);

        dos64_disk_info info;

        if(dos64_ioctl(record.disk, DOS64_IOCTL_DISK_INFO, (uint64_t)&info) < 0 || info.sectors != record.sectors ||
           info.sector_size != record.sector_size)
        {
            out("  Disk %d is not the disk saved; it is left alone.\n", number);
            free(data);
            continue;
        }

        if(list || ask("Put back its partition tables (Y/N)? ", "YN") != 'Y')
        {
            free(data);
            continue;
        }

        mirror_drive   d  = {record.disk, record.sector_size, record.sectors};
        const uint8_t *p  = data;
        bool           ok = true;

        for(uint32_t r = 0; ok && r < record.range_count; r++)
        {
            ok = mirror_drive_write(&d, record.ranges[r].sector, record.ranges[r].count, p);
            p += record.ranges[r].count * record.sector_size;
        }

        free(data);

        if(!ok)
        {
            out("  Disk %d could not be written.\n", number);
            code = 1;
        }
        else
            out("  Disk %d's partition tables are put back. Restart DOS64 to use them.\n", number);
    }

    dos64_close(handle);
    return code;
}

int main(int argc, char **argv)
{
    int  drive = 0;
    bool check = false, list = false, test = false, partn = false, scan = false;

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(isalpha((unsigned char)a[0]) && a[1] == ':' && !a[2])
        {
            drive = toupper((unsigned char)a[0]) - 'A' + 1;
            continue;
        }

        if(a[0] != '/')
        {
            out("Invalid parameter - %s\n", a);
            return 1;
        }

        if(!strcmp(a, "/?"))
        {
            usage();
            return 0;
        }
        else if(!dos64_stricmp(a, "/J"))
            check = true;
        else if(!dos64_stricmp(a, "/L"))
            list = true;
        else if(!dos64_stricmp(a, "/TEST"))
            test = true;
        else if(!dos64_stricmp(a, "/P"))
        {
            if(printer < 0) printer = dos64_open("PRN", DOS64_OPEN_WRITE, 0);
        }
        else if(!dos64_stricmp(a, "/PARTN"))
            partn = true;
        else if(!dos64_stricmp(a, "/U"))
            scan = true;
        else
        {
            out("Invalid switch - %s\n", a);
            return 1;
        }
    }

    int code;

    if(partn)
        code = drive || check || test || scan ? (out("/PARTN takes no drive, and only /L.\n"), 1)
                                              : unformat_partitions(list);
    else if(scan && check)
    {
        out("/J checks an image, which /U does not use.\n");
        code = 1;
    }
    else if(scan && drive)
        code = rebuild_drive(drive, list, test);
    else if(!drive)
    {
        out("Required parameter missing - drive letter\n");
        code = 1;
    }
    else
        code = unformat_drive(drive, check, list, test);

    if(printer >= 0) dos64_close(printer);

    return code;
}