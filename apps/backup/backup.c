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
 * @file backup.c
 * @brief BACKUP: copies files of a drive or directory into BACKUP.nnn, which CONTROL.nnn describes, for RESTORE
 * (D180, D181).
 *
 *     BACKUP source destination [/S] [/M] [/A] [/D:date] [/T:time] [/L[:[drive:][path]logfile]]
 *
 * The source is a directory, or a pattern in one ("C:\DOCS\*.TXT"); the destination a drive, whose root holds the
 * backup on a removable disk and its \BACKUP directory on a fixed one, or a directory. The files are written in DOS64's
 * variant of MS-DOS's format, with their long names; each one's directory is kept from the root of its drive, as
 * RESTORE puts it back. Without /A, the backup files already in the destination are erased first. Each file backed up
 * loses its archive bit, as with MS-DOS's BACKUP. On diskettes, a file that does not fit goes on in the next one,
 * asked for as MS-DOS asks for it (D183).
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <copy/copy.h>
#include <dos64.h>
#include <shell/listing.h>

#include "format.h"

#define PATH_BYTES 512
#define CHUNK      65536

static struct
{
    char      directory[PATH_BYTES];  ///< The source's, with its backslash: "C:\DOCS\".
    char      pattern[256];
    bool      subdirectories, modified, add, log;
    char      log_path[PATH_BYTES];
    bool      since_date, since_time;
    copy_time since;
    char      target[PATH_BYTES];  ///< Where BACKUP.nnn goes, with its backslash.
    char      target_drive;
    bool      removable;
    bool      started;  ///< The destination is ready: the old backup erased, or reopened with /A.

    bk_control control;
    FILE      *data, *log_file;
    uint64_t   data_size;
    uint64_t   free_at_start, data_at_start;  ///< The diskette's free bytes and BACKUP.nnn's size when it was started.
    uint32_t   cluster;
    uint8_t    disk;
    unsigned   files, failed;
    uint8_t   *buffer;
} b;

static void usage(void)
{
    printf("Backs up files to a drive or a directory, for RESTORE.\n\n"
           "BACKUP source destination [/S] [/M] [/A] [/D:date] [/T:time]\n"
           "       [/L[:[drive:][path]logfile]]\n\n"
           "  source       The files to back up: a drive, a directory, or a pattern in one.\n"
           "  destination  A drive, or a directory, to back up to.\n"
           "  /S           Backs up the subdirectories' files too.\n"
           "  /M           Backs up only the files changed since the last backup.\n"
           "  /A           Adds to the backup already in the destination.\n"
           "  /D:date      Backs up only the files changed on or after the date.\n"
           "  /T:time      Backs up only the files changed at or after the time on that\n"
           "               date.\n"
           "  /L:logfile   Writes a log of the files backed up, BACKUP.LOG in the source's\n"
           "               root without a name.\n");
}

/** Reads hh:mm[:ss] into the time of @p t: false when it is not a time. */
static bool parse_time(const char *text, copy_time *t)
{
    unsigned hour, minute, second = 0;
    int      n = 0;

    if(sscanf(text, "%u:%u%n", &hour, &minute, &n) != 2) return false;

    if(text[n] == ':' && sscanf(text + n + 1, "%u", &second) != 1) return false;

    if(hour > 23 || minute > 59 || second > 59) return false;

    t->hour   = (uint8_t)hour;
    t->minute = (uint8_t)minute;
    t->second = (uint8_t)second;
    return true;
}

static uint16_t dos_date(const dos64_time *t)
{ return t->year < 1980 ? 0 : (uint16_t)((t->year - 1980) << 9 | t->month << 5 | t->day); }

static uint16_t dos_time(const dos64_time *t) { return (uint16_t)(t->hour << 11 | t->minute << 5 | t->second / 2); }

/** Whether the file changed on or after /D's date, at or after /T's time on it: /T counts only with /D. */
static bool recent(const dos64_time *t)
{
    copy_time when = {t->year, t->month, t->day, t->hour, t->minute, t->second, 0};

    return !b.since_date || copy_compare_times(&when, &b.since) >= 0;
}

/// The destination.

/** Where the backup goes: a drive's root or \BACKUP, or a directory, made when it is not there. */
static bool locate_target(const char *destination)
{
    char path[PATH_BYTES];

    if(isalpha((unsigned char)destination[0]) && destination[1] == ':' && !destination[2])
    {
        dos64_drive_info info;
        int              drive = toupper((unsigned char)destination[0]) - 'A' + 1;

        if(dos64_get_drive_info(drive, &info) < 0)
        {
            printf("Invalid drive specification - %s\n", destination);
            return false;
        }

        b.target_drive = (char)toupper((unsigned char)destination[0]);
        b.removable    = info.kind == DOS64_DRIVE_FLOPPY;
        snprintf(b.target, sizeof(b.target), "%c:\\%s", b.target_drive, b.removable ? "" : "BACKUP\\");

        if(!b.removable)
        {
            snprintf(path, sizeof(path), "%c:\\BACKUP", b.target_drive);
            dos64_mkdir(path);
        }

        return true;
    }

    if(dos64_truename(destination, path, sizeof(path)) < 0)
    {
        printf("Invalid path - %s\n", destination);
        return false;
    }

    if(dos64_get_attributes(path) < 0 && dos64_mkdir(path) < 0)
    {
        printf("Unable to create directory - %s\n", path);
        return false;
    }

    b.target_drive = (char)toupper((unsigned char)path[0]);
    snprintf(b.target, sizeof(b.target), "%s%s", path, path[strlen(path) - 1] == '\\' ? "" : "\\");
    return true;
}

static void wait_key(void)
{
    printf("Press any key to continue . . .");
    fflush(stdout);

    // An extended key comes as two reads.
    if(!(dos64_console_read(0) & 0xFF)) dos64_console_read(0);

    printf("\n");
}

/** Whether the destination holds a backup's files. */
static bool old_backup(const char *name)
{
    char            pattern[PATH_BYTES + 16];
    dos64_find_data data;

    snprintf(pattern, sizeof(pattern), "%s%s", b.target, name);

    int64_t search = dos64_find_first(pattern, 0, &data);

    if(search >= 0) dos64_find_close(search);

    return search >= 0;
}

/** Erases the BACKUP.nnn and CONTROL.nnn in the destination, after saying so and waiting for a key. */
static void erase_old(void)
{
    static const char *const names[2] = {"BACKUP.???", "CONTROL.???"};
    char                     pattern[PATH_BYTES + 16], path[PATH_BYTES + 16];
    dos64_find_data          data;

    if(!old_backup(names[0]) && !old_backup(names[1])) return;

    printf("Warning! The backup files in %s will be erased\n", b.target);
    wait_key();

    for(int i = 0; i < 2; i++)
    {
        snprintf(pattern, sizeof(pattern), "%s%s", b.target, names[i]);

        int64_t search = dos64_find_first(pattern, 0, &data);

        for(bool more = search >= 0; more; more = dos64_find_next(search, &data) >= 0)
        {
            snprintf(path, sizeof(path), "%s%s", b.target, data.name);
            dos64_delete(path);
        }

        if(search >= 0) dos64_find_close(search);
    }
}

static bool keep(void *context, const bk_file *file) { return bk_control_add(context, file); }

/** Appending (/A): the last CONTROL.nnn there, read back into b.control, and its BACKUP.nnn to add to. */
static bool reopen(void)
{
    char            pattern[PATH_BYTES + 16], path[PATH_BYTES + 16];
    dos64_find_data data;
    int             last = 0;

    snprintf(pattern, sizeof(pattern), "%sCONTROL.???", b.target);

    int64_t search = dos64_find_first(pattern, 0, &data);

    for(bool more = search >= 0; more; more = dos64_find_next(search, &data) >= 0)
        if(isdigit((unsigned char)data.name[8]) && atoi(data.name + 8) > last) last = atoi(data.name + 8);

    if(search >= 0) dos64_find_close(search);

    if(!last) return false;

    snprintf(path, sizeof(path), "%sCONTROL.%03d", b.target, last);

    FILE *file = fopen(path, "rb");

    if(!file) return false;

    fseek(file, 0, SEEK_END);

    long     length = ftell(file);
    uint8_t *text   = length > 0 ? malloc((size_t)length) : NULL;

    fseek(file, 0, SEEK_SET);

    bool read = text && fread(text, 1, (size_t)length, file) == (size_t)length;

    fclose(file);

    bk_header header;

    // The files it lists go into the new one as they are, the new ones after them, in the same format.
    if(!read || !bk_read_header(text, (size_t)length, &header) || !header.last ||
       !bk_control_start(&b.control, header.format, header.sequence) ||
       !bk_control_read(text, (size_t)length, &header, keep, &b.control))
    {
        free(text);
        printf("Last backup diskette not inserted\n");
        return false;
    }

    free(text);
    b.disk = header.sequence;
    snprintf(path, sizeof(path), "%sBACKUP.%03d", b.target, b.disk);

    // Its size from its directory entry, as ftell's long cannot hold one of 2 GiB.
    dos64_find_data found;
    int64_t         one = dos64_find_first(path, 0, &found);

    if(one < 0 || !(b.data = fopen(path, "ab"))) return false;

    dos64_find_close(one);
    b.data_size = found.info.size;
    return true;
}

/** Notes the diskette's free space, from which room() counts what still fits on it. */
static void measure(void)
{
    dos64_drive_info info;

    if(!b.removable || dos64_get_drive_info(b.target_drive - 'A' + 1, &info) < 0 || !info.cluster_size) return;

    b.cluster       = info.cluster_size;
    b.free_at_start = info.free_clusters * info.cluster_size;
    b.data_at_start = b.data_size;
}

static uint64_t round_up(uint64_t n) { return (n + b.cluster - 1) / b.cluster * b.cluster; }

/**
 * The bytes of data that still fit in BACKUP.nnn: the diskette's free clusters when it was started, less those that
 * CONTROL.nnn will take with a block or two more, and those written since. Unbounded but on a diskette.
 */
static uint64_t room(void)
{
    if(!b.removable || !b.cluster) return UINT64_MAX;

    uint64_t control = round_up(b.control.length + 2 * (BK_PATH_MAX + BK_NAME_MAX + 64));

    if(b.free_at_start <= control) return 0;

    uint64_t most = round_up(b.data_at_start) + (b.free_at_start - control) / b.cluster * b.cluster;

    return most > b.data_size ? most - b.data_size : 0;
}

/** Starts the diskette, or the directory, of number @p disk: an empty BACKUP.nnn and a CONTROL.nnn in memory. */
static bool start_disk(uint8_t disk)
{
    char path[PATH_BYTES + 16];

    b.disk = disk;
    snprintf(path, sizeof(path), "%sBACKUP.%03d", b.target, b.disk);
    b.data_size = 0;

    if(!(b.data = fopen(path, "wb")) || !bk_control_start(&b.control, BK_DOS64, b.disk))
    {
        if(b.data) fclose(b.data);

        b.data = NULL;
        printf("Target can not be used for backup\n");
        return false;
    }

    measure();

    if(b.removable) printf("Diskette Number: %02u\n\n", b.disk);

    return true;
}

/** Writes CONTROL.nnn for the disk, saying whether it is the backup's last. */
static bool finish_disk(bool last)
{
    char path[PATH_BYTES + 16];

    bk_control_finish(&b.control, last);
    snprintf(path, sizeof(path), "%sCONTROL.%03d", b.target, b.disk);

    FILE *file = fopen(path, "wb");
    bool  ok   = file && fwrite(b.control.data, 1, b.control.length, file) == b.control.length;

    if(file) ok = fclose(file) == 0 && ok;

    if(b.data) ok = fclose(b.data) == 0 && ok;

    b.data = NULL;
    bk_control_free(&b.control);
    return ok;
}

/// The files.

/** Asks for the next diskette, erases the backup files on it, and starts it: false when it cannot be used. */
static bool next_disk(void)
{
    if(!finish_disk(false))
    {
        printf("Target can not be used for backup\n");
        return false;
    }

    if(b.disk == 255)
    {
        printf("Too many backup diskettes\n");
        return false;
    }

    for(;;)
    {
        printf("Insert backup diskette %02u in drive %c:\n", b.disk + 1, b.target_drive);
        wait_key();
        erase_old();

        if(!start_disk((uint8_t)(b.disk + 1))) return false;

        if(room()) return true;

        // Full of other files: the same number, on another diskette.
        printf("Insufficient space on diskette\n");
        fclose(b.data);
        b.data = NULL;
        bk_control_free(&b.control);
    }
}

/**
 * Makes the destination ready for the first file, not before, so that a backup that finds nothing to back up leaves
 * the last one as it was: the old files erased, or with /A reopened. False when it cannot be used.
 */
static bool ready(void)
{
    // A diskette that could not be started ends the backup.
    if(b.started) return b.data != NULL;

    if(b.removable)
    {
        if(b.add)
            printf("Insert last backup diskette in drive %c:\n", b.target_drive);
        else
            printf("Insert backup diskette 01 in drive %c:\n", b.target_drive);

        wait_key();
    }

    if(b.add)
    {
        if(!reopen()) return false;

        measure();

        if(b.removable) printf("Diskette Number: %02u\n\n", b.disk);
    }
    else if(erase_old(), !start_disk(1))
        return false;

    b.started = true;
    return true;
}

/**
 * Backs up one file: its data at the end of BACKUP.nnn, and its block in CONTROL.nnn. On diskettes, what does not fit
 * goes on in the next one, as the file's next part.
 */
static void back_up(const char *path, const dos64_find_data *found)
{
    bk_file f;

    if(!ready())
    {
        b.failed++;
        return;
    }

    FILE *in = fopen(path, "rb");

    memset(&f, 0, sizeof(f));

    // Its directory from the root of its drive, without the drive and the slashes at its ends.
    const char *slash = strrchr(path, '\\');
    size_t      n     = slash && slash > path + 3 ? (size_t)(slash - path - 3) : 0;

    memcpy(f.directory, path + 3, n < sizeof(f.directory) ? n : sizeof(f.directory) - 1);
    snprintf(f.name, sizeof(f.name), "%s", found->name);
    snprintf(f.short_name, sizeof(f.short_name), "%s", found->short_name[0] ? found->short_name : found->name);
    f.size       = found->info.size;
    f.attributes = found->info.attributes;
    f.time       = dos_time(&found->info.modified);
    f.date       = dos_date(&found->info.modified);

    // Its name as listings show it, on the screen and in the log, which only people read; the backup keeps the name.
    char listed[PATH_BYTES];

    printf("%s\n", shell_list_path(path, listed, sizeof(listed)) + 2);

    uint8_t  first = b.disk;
    uint64_t left  = f.size;
    bool     ok    = in != NULL;

    for(f.part = 1; ok; f.part++)
    {
        uint64_t fits = room();

        // Not a byte more on this diskette: the file starts, or goes on, in the next one.
        if(!fits && left)
        {
            ok = next_disk();

            if(f.part == 1) first = b.disk;

            f.part--;
            continue;
        }

        uint64_t part = left < fits ? left : fits, copied = 0;

        f.offset = b.data_size;

        while(ok && copied < part)
        {
            size_t want = part - copied < CHUNK ? (size_t)(part - copied) : CHUNK;
            size_t got  = fread(b.buffer, 1, want, in);

            ok = got == want && fwrite(b.buffer, 1, got, b.data) == got;
            copied += got;
        }

        left -= copied;
        b.data_size += copied;
        f.part_size = copied;
        f.flags     = (left ? 0 : BK_LAST_PART) | (ok ? BK_COMPLETE : 0);
        ok          = bk_control_add(&b.control, &f) && ok;

        if(!left) break;

        ok = ok && next_disk();
    }

    if(in) fclose(in);

    if(!ok)
    {
        printf("*** Not able to backup file ***\n");
        b.failed++;
        return;
    }

    b.files++;

    // Backed up: its archive bit goes, so that /M leaves it until it changes again.
    if(f.attributes & DOS64_ATTR_ARCHIVE) dos64_set_attributes(path, f.attributes & ~DOS64_ATTR_ARCHIVE);

    if(b.log_file) fprintf(b.log_file, "%03u  %s\n", first, listed + 2);
}

/**
 * Whether @p path is BACKUP's own, not to be backed up: the destination's directory, the backup's files in it, or the
 * log.
 */
static bool own(const char *path, bool directory)
{
    size_t n = strlen(b.target) - 1;  // Without its backslash.

    if(directory) return strlen(path) == n && !dos64_strnicmp(path, b.target, n);

    const char *slash = strrchr(path, '\\');

    if(slash && (size_t)(slash - path) + 1 == n + 1 && !dos64_strnicmp(path, b.target, n + 1) &&
       (dos64_match_name("BACKUP.???", slash + 1) > 0 || dos64_match_name("CONTROL.???", slash + 1) > 0))
        return true;

    return b.log && !dos64_stricmp(path, b.log_path);
}

/** The files of @p directory ("C:\DOCS\") that match, then its subdirectories' with /S. */
static void walk(const char *directory)
{
    char            pattern[PATH_BYTES + 4], path[PATH_BYTES];
    dos64_find_data data;
    unsigned        all = DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM | DOS64_ATTR_READ_ONLY | DOS64_ATTR_DIRECTORY;

    snprintf(pattern, sizeof(pattern), "%s*", directory);

    // The names first, as backing up may change the directory being listed.
    char   **names   = NULL;
    bool    *folders = NULL;
    unsigned count   = 0;
    int64_t  search  = dos64_find_first(pattern, all, &data);

    for(bool more = search >= 0; more; more = dos64_find_next(search, &data) >= 0)
    {
        if(!strcmp(data.name, ".") || !strcmp(data.name, "..")) continue;

        char **grown   = realloc(names, (count + 1) * sizeof(*names));
        bool  *folder2 = realloc(folders, (count + 1) * sizeof(*folders));

        if(!grown || !folder2)
        {
            free(grown ? grown : names);
            free(folder2 ? folder2 : folders);
            return;
        }

        names            = grown;
        folders          = folder2;
        names[count]     = strdup(data.name);
        folders[count++] = (data.info.attributes & DOS64_ATTR_DIRECTORY) != 0;
    }

    if(search >= 0) dos64_find_close(search);

    for(unsigned i = 0; i < count; i++)
    {
        snprintf(path, sizeof(path), "%s%s", directory, names[i]);

        if(folders[i] || own(path, false) || dos64_match_name(b.pattern, names[i]) <= 0) continue;

        dos64_find_data found;
        int64_t         one = dos64_find_first(path, all, &found);

        if(one < 0) continue;

        dos64_find_close(one);

        if((!b.modified || (found.info.attributes & DOS64_ATTR_ARCHIVE)) && recent(&found.info.modified))
            back_up(path, &found);
    }

    for(unsigned i = 0; i < count && b.subdirectories; i++)
    {
        snprintf(path, sizeof(path), "%s%s", directory, names[i]);

        if(!folders[i] || own(path, true)) continue;

        strncat(path, "\\", sizeof(path) - strlen(path) - 1);
        walk(path);
    }

    for(unsigned i = 0; i < count; i++) free(names[i]);

    free(names);
    free(folders);
}

/** The source: a directory, or a pattern in one, as "C:\DOCS\" and "*.TXT". */
static bool locate_source(const char *source)
{
    char path[PATH_BYTES];
    char given[PATH_BYTES];

    // A drive alone is its current directory.
    snprintf(given, sizeof(given), "%s%s", source,
             isalpha((unsigned char)source[0]) && source[1] == ':' && !source[2] ? "." : "");

    if(dos64_truename(given, path, sizeof(path)) < 0)
    {
        printf("Invalid path - %s\n", source);
        return false;
    }

    int64_t attributes = strpbrk(path + 3, "*?") ? -1 : dos64_get_attributes(path);

    if(attributes >= 0 && (attributes & DOS64_ATTR_DIRECTORY))
    {
        snprintf(b.directory, sizeof(b.directory), "%s%s", path, path[strlen(path) - 1] == '\\' ? "" : "\\");
        strcpy(b.pattern, "*");
        return true;
    }

    char *slash = strrchr(path, '\\');

    snprintf(b.pattern, sizeof(b.pattern), "%s", slash + 1);
    slash[1] = '\0';
    snprintf(b.directory, sizeof(b.directory), "%s", path);

    // The pattern's directory must be there: a source that is not is a mistake, not an empty backup.
    int64_t parent = slash > path + 2 ? (slash[0] = '\0', dos64_get_attributes(path)) : DOS64_ATTR_DIRECTORY;

    if(parent < 0 || !(parent & DOS64_ATTR_DIRECTORY))
    {
        printf("Invalid path - %s\n", source);
        return false;
    }

    return true;
}

int main(int argc, char **argv)
{
    const char *names[2];
    int         count = 0;

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(a[0] != '/')
        {
            if(count == 2)
            {
                printf("Too many parameters - %s\n", a);
                return 4;
            }

            names[count++] = a;
            continue;
        }

        char s = (char)toupper((unsigned char)a[1]);

        if(!strcmp(a, "/?"))
        {
            usage();
            return 0;
        }
        else if(s == 'S' && !a[2])
            b.subdirectories = true;
        else if(s == 'M' && !a[2])
            b.modified = true;
        else if(s == 'A' && !a[2])
            b.add = true;
        else if(s == 'D' && a[2] == ':' && copy_parse_date(a + 3, &b.since))
            b.since_date = true;
        else if(s == 'T' && a[2] == ':' && parse_time(a + 3, &b.since))
            b.since_time = true;
        else if(s == 'L' && (!a[2] || a[2] == ':'))
        {
            b.log = true;

            if(a[2] && a[3]) snprintf(b.log_path, sizeof(b.log_path), "%s", a + 3);
        }
        else
        {
            printf("Invalid switch - %s\n", a);
            return 4;
        }
    }

    if(count != 2)
    {
        printf("Required parameter missing\n");
        return 4;
    }

    if(!locate_source(names[0]) || !locate_target(names[1])) return 4;

    if(!(b.buffer = malloc(CHUNK))) return 4;

    // The log, BACKUP.LOG in the source's root unless named, its lines added to what it has.
    if(b.log)
    {
        char named[PATH_BYTES];

        if(!b.log_path[0]) snprintf(b.log_path, sizeof(b.log_path), "%c:\\BACKUP.LOG", b.directory[0]);

        if(dos64_truename(b.log_path, named, sizeof(named)) >= 0) snprintf(b.log_path, sizeof(b.log_path), "%s", named);

        if((b.log_file = fopen(b.log_path, "a")) != NULL)
        {
            dos64_time now;

            dos64_get_time(&now);
            fprintf(b.log_file, "%02u-%02u-%04u %02u:%02u:%02u\n", now.month, now.day, now.year, now.hour, now.minute,
                    now.second);
        }
    }

    printf("\n*** Backing up files to %s ***\n", b.removable ? (char[]){b.target_drive, ':', 0} : b.target);

    walk(b.directory);

    bool written = !b.started || !b.data || finish_disk(true);

    if(b.log_file) fclose(b.log_file);

    if(!written)
    {
        printf("Target can not be used for backup\n");
        return 4;
    }

    if(!b.files && !b.failed)
    {
        printf("\nWarning! No files were found to back up\n");
        return 1;
    }

    return b.failed ? 4 : 0;
}