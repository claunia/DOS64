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
 * @file restore.c
 * @brief RESTORE: puts back the files a backup holds, BACKUP's of MS-DOS 3.3 to 5 or DOS64's (D180, D182).
 *
 *     RESTORE source target[path[name]] [/S] [/P] [/B:date] [/A:date] [/E:time] [/L:time] [/M] [/N] [/D]
 *
 * The source is a drive, whose root holds the backup on a removable disk and its \BACKUP directory on a fixed one, or
 * a directory. The target names the files to restore by where they were: a directory from the root of the drive and
 * a pattern, the files of its subdirectories too with /S. Each goes back to its own directory, on the target's drive,
 * with its attributes, time and date. MS-DOS's backups hold 8.3 names in the code page, which become UTF-8 here. From
 * diskettes, each one is asked for in turn, and a file split between them is put together again (D183).
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <copy/copy.h>
#include <dos64.h>
#include <nls/codepage.h>
#include <shell/listing.h>

#include "format.h"

#define PATH_BYTES 512
#define CHUNK      65536

static struct
{
    char                source[PATH_BYTES];     ///< Where CONTROL.nnn are, with its backslash.
    bool                removable;              ///< The source is a diskette drive: each diskette is asked for.
    char                drive;                  ///< The target's.
    char                directory[PATH_BYTES];  ///< The target's directory from the root, without slashes at its ends.
    char                pattern[256];
    bool                subdirectories, prompt, modified, missing, display;
    bool                before_date, after_date, earlier, later;
    copy_time           before, after, earliest, latest;
    bk_format           format;
    int64_t             data;                               ///< BACKUP.nnn's handle.
    char                current[PATH_BYTES + BK_NAME_MAX];  ///< The file whose first part was restored, for the next.
    unsigned            files, failed;
    uint8_t            *buffer;
    const nls_codepage *codepage;
} r;

static void usage(void)
{
    printf("Restores the files that BACKUP backed up.\n\n"
           "RESTORE source target[path[name]] [/S] [/P] [/B:date] [/A:date] [/E:time]\n"
           "        [/L:time] [/M] [/N] [/D]\n\n"
           "  source     The drive, or the directory, that holds the backup.\n"
           "  target     The drive, and the directory and files, to restore.\n"
           "  /S         Restores the subdirectories' files too.\n"
           "  /P         Asks before replacing a read-only file, or one changed since the\n"
           "             backup.\n"
           "  /B:date    Restores only the files changed on or before the date.\n"
           "  /A:date    Restores only the files changed on or after the date.\n"
           "  /E:time    Restores only the files changed at or before the time.\n"
           "  /L:time    Restores only the files changed at or after the time.\n"
           "  /M         Restores only the files changed or deleted since the backup.\n"
           "  /N         Restores only the files that are not on the target.\n"
           "  /D         Lists the files that would be restored, restoring none.\n");
}

static bool parse_time(const char *text, copy_time *t)
{
    unsigned hour, minute, second = 0;
    int      n = 0;

    if(sscanf(text, "%u:%u%n", &hour, &minute, &n) != 2) return false;

    if(text[n] == ':' && sscanf(text + n + 1, "%u", &second) != 1) return false;

    if(hour > 23 || minute > 59 || second > 59) return false;

    memset(t, 0, sizeof(*t));
    t->hour   = (uint8_t)hour;
    t->minute = (uint8_t)minute;
    t->second = (uint8_t)second;
    return true;
}

static dos64_time from_dos(uint16_t date, uint16_t time)
{
    dos64_time t;

    memset(&t, 0, sizeof(t));
    t.year   = (uint16_t)(1980 + (date >> 9));
    t.month  = (uint8_t)((date >> 5) & 15);
    t.day    = (uint8_t)(date & 31);
    t.hour   = (uint8_t)(time >> 11);
    t.minute = (uint8_t)((time >> 5) & 63);
    t.second = (uint8_t)((time & 31) * 2);
    return t;
}

/** An MS-DOS backup's name, bytes in the code page, as UTF-8. */
static void to_utf8(const char *in, char *out, size_t size)
{
    size_t n = 0;

    for(; *in && n + 4 < size; in++)
    {
        uint8_t  byte      = (uint8_t)*in;
        uint32_t character = byte < 0x80 || !r.codepage ? byte : nls_byte_to_unicode(r.codepage, byte);

        n += nls_utf8_encode(character ? character : '?', out + n);
    }

    out[n] = '\0';
}

/// Which files.

/** Whether @p directory is @p target, or below it with /S. */
static bool under(const char *directory, const char *target)
{
    size_t n = strlen(target);

    if(!n) return r.subdirectories || !directory[0];

    if(dos64_strnicmp(directory, target, n)) return false;

    return !directory[n] || (r.subdirectories && directory[n] == '\\');
}

/**
 * Whether the file, @p name in @p directory, is one the target names: in its directory and matching its pattern; or,
 * the target's last name having no wildcard, in the directory of that name, which the disk may no longer have.
 */
static bool targeted(const char *directory, const char *name, const char *short_name)
{
    if(under(directory, r.directory) &&
       (dos64_match_name(r.pattern, name) > 0 || dos64_match_name(r.pattern, short_name) > 0))
        return true;

    if(strpbrk(r.pattern, "*?")) return false;

    char named[BK_PATH_MAX];

    snprintf(named, sizeof(named), "%s%s%s", r.directory, r.directory[0] ? "\\" : "", r.pattern);
    return under(directory, named);
}

/** /B, /A, /E and /L: whether the file's time is within them. */
static bool in_time(const bk_file *f)
{
    dos64_time t    = from_dos(f->date, f->time);
    copy_time  day  = {t.year, t.month, t.day, 0, 0, 0, 0};
    copy_time  hour = {0, 0, 0, t.hour, t.minute, t.second, 0};

    if(r.before_date && copy_compare_times(&day, &r.before) > 0) return false;

    if(r.after_date && copy_compare_times(&day, &r.after) < 0) return false;

    if(r.earlier && copy_compare_times(&hour, &r.earliest) > 0) return false;

    if(r.later && copy_compare_times(&hour, &r.latest) < 0) return false;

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

/** Asks @p question about @p path: true for Y. */
static bool ask(const char *path, const char *question)
{
    char listed[PATH_BYTES];

    printf("Warning! File %s\n%s\nReplace the file (Y/N)?", shell_list_path(path, listed, sizeof(listed)), question);
    fflush(stdout);

    for(;;)
    {
        int key = (int)(dos64_console_read(0) & 0xFF);

        if(toupper(key) == 'Y' || toupper(key) == 'N')
        {
            printf("%c\n", toupper(key));
            return toupper(key) == 'Y';
        }
    }
}

/** Whether to restore the file at @p path, as /M, /N and /P say of what is there now. */
static bool wanted(const char *path, const bk_file *f)
{
    dos64_find_data now;
    int64_t         search = dos64_find_first(path, DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM | DOS64_ATTR_READ_ONLY, &now);

    // Not there: restored, by /M and /N too.
    if(search < 0) return true;

    dos64_find_close(search);

    if(r.missing) return false;

    dos64_time backed  = from_dos(f->date, f->time);
    copy_time  then    = {backed.year, backed.month, backed.day, backed.hour, backed.minute, backed.second, 0};
    copy_time  since   = {now.info.modified.year,
                          now.info.modified.month,
                          now.info.modified.day,
                          now.info.modified.hour,
                          now.info.modified.minute,
                          (uint8_t)(now.info.modified.second & ~1),
                          0};
    bool       changed = copy_compare_times(&since, &then) > 0 || (now.info.attributes & DOS64_ATTR_ARCHIVE);

    if(r.modified && !changed) return false;

    if(r.prompt && (now.info.attributes & DOS64_ATTR_READ_ONLY) && !ask(path, "is a read-only file")) return false;

    if(r.prompt && copy_compare_times(&since, &then) > 0 && !ask(path, "was changed after it was backed up"))
        return false;

    return true;
}

/// Restoring.

/** Makes each directory of @p path, the file's, that is not there. */
static void make_directories(const char *path)
{
    char part[PATH_BYTES];

    for(const char *p = path + 3; (p = strchr(p, '\\')) != NULL; p++)
    {
        snprintf(part, sizeof(part), "%.*s", (int)(p - path), path);
        dos64_mkdir(part);
    }
}

/** Writes a part of a file from BACKUP.nnn: a first part makes the file anew, the others are added to it. */
static bool restore_part(const char *path, const bk_file *f)
{
    if(dos64_get_attributes(path) >= 0) dos64_set_attributes(path, 0);

    int64_t out = dos64_open(path, DOS64_OPEN_WRITE | DOS64_OPEN_CREATE | (f->part <= 1 ? DOS64_OPEN_TRUNCATE : 0), 0);

    if(out < 0 || dos64_seek(out, 0, f->part <= 1 ? DOS64_SEEK_SET : DOS64_SEEK_END) < 0 ||
       dos64_seek(r.data, (int64_t)f->offset, DOS64_SEEK_SET) < 0)
    {
        if(out >= 0) dos64_close(out);

        return false;
    }

    bool     ok   = true;
    uint64_t left = f->part_size;

    while(ok && left)
    {
        size_t  want = left < CHUNK ? (size_t)left : CHUNK;
        int64_t got  = dos64_read(r.data, r.buffer, want);

        ok = got == (int64_t)want && dos64_write(out, r.buffer, want) == (int64_t)want;
        left -= want;
    }

    dos64_close(out);

    // The last part gives the file its time, date and attributes, less the archive bit: it is as backed up, so /M
    // leaves it until it changes again.
    if(ok && (f->flags & BK_LAST_PART))
    {
        dos64_time t = from_dos(f->date, f->time);

        dos64_set_times(path, NULL, &t, NULL);
        dos64_set_attributes(path, f->attributes & ~(DOS64_ATTR_DIRECTORY | DOS64_ATTR_ARCHIVE));
    }

    return ok;
}

static bool visit(void *context, const bk_file *f)
{
    (void)context;

    char name[BK_NAME_MAX], directory[BK_PATH_MAX], path[PATH_BYTES + BK_NAME_MAX];

    if(r.format == BK_MSDOS)
    {
        to_utf8(f->name, name, sizeof(name));
        to_utf8(f->directory, directory, sizeof(directory));
    }
    else
    {
        snprintf(name, sizeof(name), "%s", f->name);
        snprintf(directory, sizeof(directory), "%s", f->directory);
    }

    if(!targeted(directory, name, f->short_name) || !in_time(f)) return true;

    snprintf(path, sizeof(path), "%c:\\%s%s%s", r.drive, directory, directory[0] ? "\\" : "", name);

    // A later part of a file is restored when its first part was, without listing the file again.
    if(f->part > 1)
    {
        if(dos64_stricmp(path, r.current)) return true;
    }
    else
    {
        r.current[0] = '\0';

        if(!wanted(path, f)) return true;

        // Its directories are made first, so that their names the code page does not spell are shown by their aliases;
        // the file's own name by the alias it was backed up with until it is restored.
        char listed[PATH_BYTES + BK_NAME_MAX];

        if(!r.display) make_directories(path);

        shell_list_new_path(path, r.format == BK_DOS64 ? f->short_name : NULL, listed, sizeof(listed));
        printf("%s\n", listed + 2);
        r.files++;
        snprintf(r.current, sizeof(r.current), "%s", path);
    }

    if(r.display) return true;

    if(!(f->flags & BK_COMPLETE) || !restore_part(path, f))
    {
        printf("*** Not able to restore file ***\n");
        r.failed++;
        r.current[0] = '\0';
    }

    return true;
}

/// The backup.

/** Where the backup is: a drive's root or \BACKUP, or a directory. */
static bool locate_source(const char *source)
{
    char path[PATH_BYTES];

    if(isalpha((unsigned char)source[0]) && source[1] == ':' && !source[2])
    {
        dos64_drive_info info;
        char             letter = (char)toupper((unsigned char)source[0]);

        if(dos64_get_drive_info(letter - 'A' + 1, &info) < 0)
        {
            printf("Invalid drive specification - %s\n", source);
            return false;
        }

        r.removable = info.kind == DOS64_DRIVE_FLOPPY;
        snprintf(r.source, sizeof(r.source), "%c:\\%s", letter, r.removable ? "" : "BACKUP\\");
        return true;
    }

    if(dos64_truename(source, path, sizeof(path)) < 0)
    {
        printf("Invalid path - %s\n", source);
        return false;
    }

    snprintf(r.source, sizeof(r.source), "%s%s", path, path[strlen(path) - 1] == '\\' ? "" : "\\");
    return true;
}

/** The files to restore: "C:", "C:\DOCS\", "C:\DOCS\*.TXT", or a directory there is, "C:\DOCS". */
static bool locate_target(const char *target)
{
    char path[PATH_BYTES];

    if(!isalpha((unsigned char)target[0]) || target[1] != ':')
    {
        printf("Invalid drive specification - %s\n", target);
        return false;
    }

    r.drive = (char)toupper((unsigned char)target[0]);

    // The path as written, below the root; a relative one is below the drive's current directory.
    if(dos64_truename(target, path, sizeof(path)) < 0) snprintf(path, sizeof(path), "%c:\\", r.drive);

    int64_t attributes = strpbrk(path + 3, "*?") ? -1 : dos64_get_attributes(path);
    size_t  n          = strlen(path);

    if(n <= 3 || path[n - 1] == '\\' || (attributes >= 0 && (attributes & DOS64_ATTR_DIRECTORY)))
    {
        snprintf(r.directory, sizeof(r.directory), "%s", path + 3);
        strcpy(r.pattern, "*");
    }
    else
    {
        char *slash = strrchr(path, '\\');

        snprintf(r.pattern, sizeof(r.pattern), "%s", slash + 1);
        *slash = '\0';
        snprintf(r.directory, sizeof(r.directory), "%s", strlen(path) > 3 ? path + 3 : "");
    }

    n = strlen(r.directory);

    if(n && r.directory[n - 1] == '\\') r.directory[n - 1] = '\0';

    return true;
}

/**
 * Reads CONTROL.nnn and restores what it lists from BACKUP.nnn: 1 when it did, 0 when the source holds no backup files,
 * -1 when they are another diskette's.
 */
static int restore_disk(unsigned disk, bk_header *header)
{
    char path[PATH_BYTES + 16];

    snprintf(path, sizeof(path), "%sCONTROL.%03u", r.source, disk);

    FILE *file = fopen(path, "rb");

    // Another diskette's CONTROL.nnn there instead is a diskette out of sequence.
    if(!file)
    {
        dos64_find_data other;

        snprintf(path, sizeof(path), "%sCONTROL.???", r.source);

        int64_t search = dos64_find_first(path, 0, &other);

        if(search >= 0) dos64_find_close(search);

        return search >= 0 ? -1 : 0;
    }

    fseek(file, 0, SEEK_END);

    long     length = ftell(file);
    uint8_t *text   = length > 0 ? malloc((size_t)length) : NULL;

    fseek(file, 0, SEEK_SET);

    bool read = text && fread(text, 1, (size_t)length, file) == (size_t)length;

    fclose(file);

    if(!read || !bk_read_header(text, (size_t)length, header))
    {
        free(text);
        return 0;
    }

    if(header->sequence != disk)
    {
        free(text);
        return -1;
    }

    r.format = header->format;
    snprintf(path, sizeof(path), "%sBACKUP.%03u", r.source, disk);

    if((r.data = dos64_open(path, DOS64_OPEN_READ, 0)) < 0)
    {
        free(text);
        return 0;
    }

    // The backup's date is its CONTROL file's.
    if(disk == 1)
    {
        dos64_find_data found;
        char            control[PATH_BYTES + 16];

        snprintf(control, sizeof(control), "%sCONTROL.001", r.source);

        int64_t search = dos64_find_first(control, 0, &found);

        if(search >= 0)
        {
            dos64_find_close(search);
            printf("*** Files were backed up %02u-%02u-%04u ***\n", found.info.modified.month, found.info.modified.day,
                   found.info.modified.year);
        }
    }

    bool ok = bk_control_read(text, (size_t)length, header, visit, NULL);

    dos64_close(r.data);
    free(text);

    if(!ok) printf("*** Not able to restore file ***\n");

    return 1;
}

/**
 * Restores every diskette's files, from the first to the one marked last, asking for each one from a diskette drive
 * until the right one is in: false when the source holds no backup.
 */
static bool restore_all(void)
{
    bk_header header = {0};

    for(unsigned disk = 1;; disk++)
    {
        int done;

        for(;;)
        {
            if(r.removable)
            {
                printf("Insert backup diskette %02u in drive %c:\n", disk, r.source[0]);
                wait_key();
            }

            done = restore_disk(disk, &header);

            // The first diskette without a backup is no backup at all.
            if(done > 0 || !r.removable || (disk == 1 && !done)) break;

            // Diskettes are changed until the right one is in, as with MS-DOS's RESTORE.
            printf(done < 0 ? "Diskette out of sequence\n" : "Source does not contain backup files\n");
        }

        if(done < 0) printf("Diskette out of sequence\n");

        if(done <= 0) return disk > 1;

        if(header.last) return true;
    }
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
            r.subdirectories = true;
        else if(s == 'P' && !a[2])
            r.prompt = true;
        else if(s == 'M' && !a[2])
            r.modified = true;
        else if(s == 'N' && !a[2])
            r.missing = true;
        else if(s == 'D' && !a[2])
            r.display = true;
        else if(s == 'B' && a[2] == ':' && copy_parse_date(a + 3, &r.before))
            r.before_date = true;
        else if(s == 'A' && a[2] == ':' && copy_parse_date(a + 3, &r.after))
            r.after_date = true;
        else if(s == 'E' && a[2] == ':' && parse_time(a + 3, &r.earliest))
            r.earlier = true;
        else if(s == 'L' && a[2] == ':' && parse_time(a + 3, &r.latest))
            r.later = true;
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

    int64_t page = dos64_syscall(DOS64_SYS_NLS_GET_CODEPAGE, 0, 0, 0, 0, 0, 0);

    r.codepage = nls_codepage_find(page > 0 ? (uint16_t)page : 437);

    if(!(r.buffer = malloc(CHUNK))) return 4;

    printf("\n*** Restoring files from %s ***\n", r.source);

    if(!restore_all())
    {
        printf("Source does not contain backup files\n");
        return 4;
    }

    if(!r.files)
    {
        printf("\nWarning! No files were found to restore\n");
        return 1;
    }

    return r.failed ? 4 : 0;
}