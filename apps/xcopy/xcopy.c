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
 * @file xcopy.c
 * @brief XCOPY: copies files and directory trees.
 *
 * The switches are the union of MS-DOS 6.22's, PC-DOS 7's and MS-DOS 7's (/A /M /D[:date] /P /S /E /V /W /C /I /Q /F
 * /L /H /R /T /U /K /N /Y /-Y) with Windows NT's /Z and /EXCLUDE:. Names are long names throughout; /N gives the
 * copies the sources' short names. The exit codes are MS-DOS's: 0 when the files were copied, 1 when there were none
 * to copy, 2 when the user stopped it with Ctrl-C, 4 for a bad command line, a missing source or a full disk, and 5
 * for an error writing.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <copy/copy.h>
#include <dos64.h>
#include <shell/encoding.h>
#include <shell/listing.h>
#include <shell/select.h>

_Static_assert(sizeof(copy_time) == sizeof(dos64_time), "copy_time is laid out as dos64_time");

#define PATH_BYTES 1024
#define BUFFER     (256 * 1024)
#define CHECKPOINT (4 * 1024 * 1024)  ///< /Z records how far a copy is at least this often.

#define EXIT_OK    0
#define EXIT_NONE  1
#define EXIT_BREAK 2
#define EXIT_INIT  4
#define EXIT_WRITE 5

typedef struct
{
    bool      archive;      ///< /A: only files with the archive attribute.
    bool      reset;        ///< /M: as /A, and the source's archive attribute is cleared.
    bool      newer;        ///< /D without a date: only files newer than their copies.
    bool      dated;        ///< /D:date.
    bool      prompt;       ///< /P.
    bool      recurse;      ///< /S.
    bool      empty;        ///< /E.
    bool      verify;       ///< /V.
    bool      wait;         ///< /W.
    bool      go_on;        ///< /C: errors do not stop it.
    bool      directory;    ///< /I: a missing destination of several files is a directory.
    bool      quiet;        ///< /Q.
    bool      full;         ///< /F.
    bool      list;         ///< /L.
    bool      hidden;       ///< /H.
    bool      read_only;    ///< /R.
    bool      tree;         ///< /T.
    bool      update;       ///< /U.
    bool      keep;         ///< /K.
    bool      short_names;  ///< /N.
    bool      restartable;  ///< /Z.
    bool      ask;          ///< Ask before overwriting: /-Y, the default; /Y clears it.
    copy_time date;
    char    **excluded;
    size_t    excluded_count;
} options;

static options opt = {.ask = true};

/** The source: the absolute directory, the pattern in it, and the directory as the user typed it, for the names shown.
 */
static char source_directory[PATH_BYTES], source_pattern[PATH_BYTES], source_shown[PATH_BYTES];
static char target_shown[PATH_BYTES];  ///< The directory copied to as /F shows it, while /L has not made it.

/** The destination: a directory, a file (the F answer), or a directory and a pattern to rename by. */
static char destination[PATH_BYTES], destination_mask[PATH_BYTES];
static bool destination_file;

static unsigned long copied, found;
static int           result = EXIT_OK;
static volatile bool interrupted;
static char         *buffer;

/** Ctrl-C: XCOPY stops after the file it is copying, with exit code 2. */
static int on_break(void)
{
    interrupted = true;
    return 1;
}

/** A key, in upper case; 0 for Ctrl-C. Extended keys are skipped. */
static int read_key(void)
{
    for(;;)
    {
        int key = (int)(dos64_console_read(0) & 0xFF);

        // The kernel takes Ctrl-C itself, shows ^C and calls on_break().
        if(interrupted || key == 3) return 0;

        if(!key)
        {
            dos64_console_read(0);
            continue;
        }

        return toupper(key);
    }
}

/** Reads a line of up to @p size - 1 characters, echoing it; false for Ctrl-C. */
static bool read_line(char *text, size_t size)
{
    size_t length = 0;

    for(;;)
    {
        int key = (int)(dos64_console_read(0) & 0xFF);

        if(interrupted || key == 3) return false;

        if(!key)
        {
            dos64_console_read(0);
            continue;
        }

        if(key == '\r')
        {
            printf("\n");
            text[length] = '\0';
            return true;
        }

        // Esc starts the answer again.
        if(key == 27)
            for(; length; length--) printf("\b \b");
        else if(key == '\b' && length)
        {
            length--;
            printf("\b \b");
        }
        else if(key >= ' ' && length + 1 < size)
        {
            text[length++] = (char)key;
            printf("%c", key);
        }

        fflush(stdout);
    }
}

/** Asks @p question until the answer's first letter is one of @p letters; 0 when the user stops. */
static int ask(const char *question, const char *letters)
{
    for(;;)
    {
        char answer[16];

        printf("%s", question);
        fflush(stdout);

        if(!read_line(answer, sizeof(answer))) return 0;

        int letter = toupper((unsigned char)answer[0]);

        if(letter && strchr(letters, letter)) return letter;
    }
}

/** Stops: the user pressed Ctrl-C or answered with it. */
static _Noreturn void stop_by_user(void)
{
    printf("%lu File(s) copied\n", copied);
    exit(EXIT_BREAK);
}

/** An error: XCOPY ends with @p code, unless /C keeps it going. */
static void fail(int code, const char *format, const char *name)
{
    char listed[PATH_BYTES];

    // A name found in a directory is shown by its alias where the code page does not spell it.
    printf(format, shell_list_path(name, listed, sizeof(listed)));
    printf("\n");

    if(code > result) result = code;

    if(!opt.go_on)
    {
        printf("%lu File(s) copied\n", copied);
        exit(code);
    }
}

static void usage(void)
{
    printf("Copies files and directory trees.\n\n"
           "XCOPY source [destination] [/A | /M] [/D[:date]] [/P] [/S [/E]] [/V] [/W]\n"
           "                           [/C] [/I] [/Q] [/F] [/L] [/H] [/R] [/T] [/U]\n"
           "                           [/K] [/N] [/Z] [/EXCLUDE:file1[+file2]...]\n"
           "                           [/Y | /-Y]\n\n"
           "  source       Specifies the file(s) to copy.\n"
           "  destination  Specifies the location and/or name of new files.\n"
           "  /A           Copies only files with the archive attribute set,\n"
           "               doesn't change the attribute.\n"
           "  /M           Copies only files with the archive attribute set,\n"
           "               turns off the archive attribute.\n"
           "  /D:date      Copies files changed on or after the specified date.\n"
           "               If no date is given, copies only those files whose\n"
           "               source time is newer than the destination time.\n"
           "  /EXCLUDE:file1[+file2]...\n"
           "               Files with lines of text; files whose full path holds\n"
           "               any of them are not copied.\n"
           "  /P           Prompts you before creating each destination file.\n"
           "  /S           Copies directories and subdirectories except empty ones.\n"
           "  /E           Copies directories and subdirectories, including empty ones.\n"
           "               Same as /S /E. May be used to modify /T.\n"
           "  /V           Verifies each new file.\n"
           "  /W           Prompts you to press a key before copying.\n"
           "  /C           Continues copying even if errors occur.\n"
           "  /I           If destination does not exist and copying more than one\n"
           "               file, assumes that destination must be a directory.\n"
           "  /Q           Does not display file names while copying.\n"
           "  /F           Displays full source and destination file names while copying.\n"
           "  /L           Displays files that would be copied.\n"
           "  /H           Copies hidden and system files also.\n"
           "  /R           Overwrites read-only files.\n"
           "  /T           Creates directory structure, but does not copy files. Does not\n"
           "               include empty directories or subdirectories. /T /E includes\n"
           "               empty directories and subdirectories.\n"
           "  /U           Copies only files that already exist in destination.\n"
           "  /K           Copies attributes. Normal XCOPY will reset read-only attributes.\n"
           "  /N           Copies using the generated short names.\n"
           "  /Z           Copies in restartable mode: a copy cut off by Ctrl-C, an error\n"
           "               or a power cut resumes where it stopped when run again.\n"
           "  /Y           Suppresses prompting to confirm you want to overwrite an\n"
           "               existing destination file.\n"
           "  /-Y          Causes prompting to confirm you want to overwrite an\n"
           "               existing destination file.\n\n"
           "The switch /Y may be preset in the COPYCMD environment variable.\n"
           "This may be overridden with /-Y on the command line.\n");
}

/** Reads the files of /EXCLUDE:, separated by +; false after saying which one could not be read. */
static bool read_excluded(const char *files)
{
    char list[PATH_BYTES];

    snprintf(list, sizeof(list), "%s", files);

    for(char *name = strtok(list, "+"); name; name = strtok(NULL, "+"))
    {
        FILE *file = fopen(name, "r");

        if(!file)
        {
            printf("Can't read file: %s\n", name);
            return false;
        }

        char line[PATH_BYTES];

        while(fgets(line, sizeof(line), file))
        {
            line[strcspn(line, "\r\n")] = '\0';

            if(!line[0]) continue;

            char **grown = realloc(opt.excluded, (opt.excluded_count + 1) * sizeof(char *));

            if(!grown || !(grown[opt.excluded_count] = strdup(line)))
            {
                printf("Insufficient memory\n");
                fclose(file);
                return false;
            }

            opt.excluded = grown;
            opt.excluded_count++;
        }

        fclose(file);
    }

    return true;
}

/** Reads one switch, without its slash; false when it is not one. */
static bool parse_switch(const char *text)
{
    if(!dos64_strnicmp(text, "EXCLUDE:", 8)) return read_excluded(text + 8);

    if(toupper((unsigned char)text[0]) == 'D')
    {
        if(!text[1])
        {
            opt.newer = true;
            return true;
        }

        if(text[1] != ':' || !copy_parse_date(text + 2, &opt.date))
        {
            printf("Invalid date\n");
            exit(EXIT_INIT);
        }

        opt.dated = true;
        return true;
    }

    if(!strcmp(text, "-Y") || !strcmp(text, "-y"))
    {
        opt.ask = true;
        return true;
    }

    if(text[1]) return false;

    switch(toupper((unsigned char)text[0]))
    {
        case 'A':
            opt.archive = true;
            break;
        case 'M':
            opt.reset = true;
            break;
        case 'P':
            opt.prompt = true;
            break;
        case 'S':
            opt.recurse = true;
            break;
        case 'E':
            opt.recurse = opt.empty = true;
            break;
        case 'V':
            opt.verify = true;
            break;
        case 'W':
            opt.wait = true;
            break;
        case 'C':
            opt.go_on = true;
            break;
        case 'I':
            opt.directory = true;
            break;
        case 'Q':
            opt.quiet = true;
            break;
        case 'F':
            opt.full = true;
            break;
        case 'L':
            opt.list = true;
            break;
        case 'H':
            opt.hidden = true;
            break;
        case 'R':
            opt.read_only = true;
            break;
        case 'T':
            opt.tree = opt.recurse = true;
            break;
        case 'U':
            opt.update = true;
            break;
        case 'K':
            opt.keep = true;
            break;
        case 'N':
            opt.short_names = true;
            break;
        case 'Z':
            opt.restartable = true;
            break;
        case 'Y':
            opt.ask = false;
            break;
        default:
            return false;
    }

    return true;
}

/** Reads the switches in @p argument, which may run together ("/S/E"); false when one is not a switch. */
static bool parse_switches(const char *argument, char *bad, size_t size)
{
    char copy[PATH_BYTES];

    snprintf(copy, sizeof(copy), "%s", argument);

    // /EXCLUDE: holds names, which may not be split at slashes.
    for(char *start = copy + 1; start;)
    {
        char *next = dos64_strnicmp(start, "EXCLUDE:", 8) ? strchr(start, '/') : NULL;

        if(next) *next++ = '\0';

        if(!parse_switch(start))
        {
            snprintf(bad, size, "/%s", start);
            return false;
        }

        start = next;
    }

    return true;
}

/** The current directory of @p path's drive, for copy_absolute(). */
static bool absolute(const char *path, char *out, size_t size)
{
    char cwd[PATH_BYTES];
    int  drive = path[0] && path[1] == ':' ? toupper((unsigned char)path[0]) - 'A' + 1 : 0;

    if(dos64_getcwd(drive, cwd, sizeof(cwd)) < 0) return false;

    return copy_absolute(path, cwd, out, size);
}

/** Makes @p path and the directories above it that are missing; false when one cannot be made. */
static bool make_directories(const char *path)
{
    int64_t attributes = dos64_get_attributes(path);

    if(attributes >= 0) return (attributes & DOS64_ATTR_DIRECTORY) != 0;

    char copy[PATH_BYTES];

    snprintf(copy, sizeof(copy), "%s", path);

    for(char *p = copy + 3; *p; p++)
        if(*p == '\\')
        {
            *p = '\0';

            if(dos64_get_attributes(copy) < 0 && dos64_mkdir(copy) < 0) return false;

            *p = '\\';
        }

    return dos64_mkdir(copy) >= 0;
}

/** /V: whether @p target holds what @p source does. */
static bool same_data(const char *source, const char *target)
{
    int64_t a = dos64_open(source, DOS64_OPEN_READ, 0), b = dos64_open(target, DOS64_OPEN_READ, 0);
    bool    same  = a >= 0 && b >= 0;
    char   *other = same ? malloc(BUFFER) : NULL;

    same = other != NULL;

    while(same)
    {
        int64_t n = dos64_read(a, buffer, BUFFER);

        if(n <= 0)
        {
            same = n == 0 && dos64_read(b, other, 1) == 0;
            break;
        }

        same = dos64_read(b, other, (size_t)n) == n && !memcmp(buffer, other, (size_t)n);
    }

    free(other);

    if(a >= 0) dos64_close(a);
    if(b >= 0) dos64_close(b);

    return same;
}

/** /Z: writes @p record to @p marker, hidden; false when it cannot be written. */
static bool write_restart(const char *marker, const copy_restart *record)
{
    uint8_t bytes[COPY_RESTART_BYTES];
    size_t  size = copy_restart_encode(record, bytes, sizeof(bytes));

    if(!size) return false;

    // Written over the old record in place: a power cut leaves one record or the other, or a torn one that
    // copy_restart_decode() rejects.
    int64_t handle = dos64_open(marker, DOS64_OPEN_WRITE | DOS64_OPEN_CREATE, DOS64_ATTR_HIDDEN);

    if(handle < 0) return false;

    bool ok = dos64_write(handle, bytes, size) == (int64_t)size && dos64_truncate(handle) >= 0;

    dos64_close(handle);

    return ok;
}

/** /Z: where the copy of @p source in @p target resumes, from the restart record beside it; 0 to start again. */
static uint64_t restart_point(const char *source, const char *target, const dos64_find_data *data, uint64_t target_size)
{
    char marker[PATH_BYTES];

    if(!copy_restart_name(target, marker, sizeof(marker))) return 0;

    int64_t handle = dos64_open(marker, DOS64_OPEN_READ, 0);

    if(handle < 0) return 0;

    uint8_t      bytes[COPY_RESTART_BYTES];
    int64_t      got = dos64_read(handle, bytes, sizeof(bytes));
    copy_restart saved, now = {.size = data->info.size};

    dos64_close(handle);

    if(got <= 0 || !copy_restart_decode(bytes, (size_t)got, &saved)) return 0;

    memcpy(&now.modified, &data->info.modified, sizeof(now.modified));
    snprintf(now.source, sizeof(now.source), "%s", source);

    return copy_restart_resume(&saved, &now, target_size);
}

/**
 * /Z: makes the first @p done bytes of the copy last through a power cut, then records them. The copy's entry, with
 * its size, is only written when it is closed, so the copy is closed and opened again before the cache is flushed.
 */
static bool checkpoint(int64_t *output, const char *target, const char *marker, copy_restart *record, uint64_t done)
{
    dos64_close(*output);

    *output = dos64_open(target, DOS64_OPEN_WRITE, 0);

    if(*output < 0 || dos64_seek(*output, (int64_t)done, DOS64_SEEK_SET) < 0 || dos64_flush(*output) < 0) return false;

    // The record counts only bytes that are already on the disk.
    record->done = done;

    return write_restart(marker, record) && dos64_flush(*output) >= 0;
}

/**
 * Copies @p source to @p target with its date and time, from byte @p resume of both on (/Z); false after saying what
 * went wrong. With /Z the copy keeps a restart record beside it until it is whole, and a copy cut off by Ctrl-C, an
 * error or a power cut is kept, for the same XCOPY /Z to resume.
 */
static bool copy_data(const char *source, const char *target, const dos64_find_data *data, uint64_t resume)
{
    char         marker[PATH_BYTES];
    copy_restart record      = {.size = data->info.size};
    bool         restartable = opt.restartable && copy_restart_name(target, marker, sizeof(marker));

    if(restartable)
    {
        memcpy(&record.modified, &data->info.modified, sizeof(record.modified));
        snprintf(record.source, sizeof(record.source), "%s", source);
    }

    int64_t input = dos64_open(source, DOS64_OPEN_READ, 0);

    if(input < 0)
    {
        fail(EXIT_WRITE,
             input == -DOS64_E_ACCESS_DENIED || input == -DOS64_E_SHARING_VIOLATION
                 ? "Sharing violation reading source - %s"
                 : "Unable to open source - %s",
             source);
        return false;
    }

    // A new copy gets its record first; a source too long for one is copied as without /Z.
    if(restartable && !resume) restartable = write_restart(marker, &record);

    int64_t output = resume ? dos64_open(target, DOS64_OPEN_WRITE, 0) : dos64_create(target, 0);

    if(output >= 0 && resume &&
       (dos64_seek(input, (int64_t)resume, DOS64_SEEK_SET) < 0 ||
        dos64_seek(output, (int64_t)resume, DOS64_SEEK_SET) < 0 || dos64_truncate(output) < 0))
    {
        dos64_close(output);
        output = -DOS64_E_ACCESS_DENIED;
    }

    if(output < 0)
    {
        dos64_close(input);
        fail(EXIT_WRITE, output == -DOS64_E_ACCESS_DENIED ? "Access denied - %s" : "File creation error - %s", target);
        return false;
    }

    uint64_t total = data->info.size, done = resume, since = 0;
    bool     ok = true, full = false, stopped = false;
    int64_t  got = 0;

    while(!(stopped = restartable && interrupted) && (got = dos64_read(input, buffer, BUFFER)) > 0)
    {
        // The kernel sees a Ctrl-C typed ahead only at console calls, as DOS does with BREAK OFF.
        dos64_console_status();

        int64_t put = dos64_write(output, buffer, (size_t)got);

        if(put != got)
        {
            full = put >= 0 || put == -DOS64_E_DISK_FULL;
            ok   = false;
            break;
        }

        done += (uint64_t)got;
        since += (uint64_t)got;

        if(restartable && since >= CHECKPOINT)
        {
            since = 0;

            if(!checkpoint(&output, target, marker, &record, done))
            {
                ok = false;
                break;
            }
        }

        // /Z shows how far the file is.
        if(opt.restartable && total)
        {
            printf("\r%3u%%", (unsigned)(done * 100 / total));
            fflush(stdout);
        }
    }

    if(opt.restartable && total) printf("\r    \r");

    // /Z keeps what was copied of a file cut off, and records how far it got.
    if(restartable && (stopped || !ok || got < 0) && output >= 0) checkpoint(&output, target, marker, &record, done);

    dos64_close(input);

    if(output >= 0) dos64_close(output);

    if(stopped) stop_by_user();

    if(ok && got < 0)
    {
        if(!restartable) dos64_delete(target);

        fail(EXIT_WRITE, "Read error - %s", source);
        return false;
    }

    if(!ok)
    {
        if(!restartable) dos64_delete(target);

        if(full)
        {
            // A full disk stops XCOPY even with /C.
            opt.go_on = false;
            fail(EXIT_INIT, "Insufficient disk space%s", "");
        }

        fail(EXIT_WRITE, "Write error - %s", target);
        return false;
    }

    dos64_set_times(target, NULL, &data->info.modified, NULL);

    // The copy has the archive attribute and no read-only one, unless /K keeps the source's attributes.
    unsigned attributes =
        data->info.attributes & (DOS64_ATTR_READ_ONLY | DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM | DOS64_ATTR_ARCHIVE);

    if(!opt.keep) attributes = (attributes & ~DOS64_ATTR_READ_ONLY) | DOS64_ATTR_ARCHIVE;

    dos64_set_attributes(target, attributes);

    // The copy is whole: its record goes, and so does one an earlier XCOPY /Z left beside a copy this one replaced.
    if((restartable || copy_restart_name(target, marker, sizeof(marker))) && dos64_get_attributes(marker) >= 0)
    {
        // Hidden files are not deleted.
        dos64_set_attributes(marker, 0);
        dos64_delete(marker);
    }

    if(opt.verify && !same_data(source, target))
    {
        fail(EXIT_WRITE, "Verify error - %s", target);
        return false;
    }

    return true;
}

/** The name a source file takes in the destination directory, in @p out. */
static bool target_name(const dos64_find_data *data, char *out, size_t size)
{
    const char *name = opt.short_names && data->short_name[0] ? data->short_name : data->name;

    if(destination_mask[0]) return shell_wildcard_target(destination_mask, name, out, size);

    return snprintf(out, size, "%s", name) < (int)size;
}

/** Copies one file found in @p directory to @p target_directory, @p shown being how the directory is shown. */
static void copy_one(const char *directory, const char *target_directory, const char *shown,
                     const dos64_find_data *data)
{
    char source[PATH_BYTES], target[PATH_BYTES], name[PATH_BYTES], seen[PATH_BYTES];

    if(!copy_join(directory, data->name, source, sizeof(source)) ||
       !copy_join(shown, shell_list_entry(data), seen, sizeof(seen)))
        return;

    if(opt.excluded_count && copy_excluded((const char *const *)opt.excluded, opt.excluded_count, source)) return;

    if(destination_file)
        snprintf(target, sizeof(target), "%s", destination);
    else if(!target_name(data, name, sizeof(name)) || !copy_join(target_directory, name, target, sizeof(target)))
    {
        fail(EXIT_INIT, "Invalid path - %s", seen);
        return;
    }

    dos64_file_info existing;
    bool            exists = dos64_get_info(target, &existing) >= 0;

    if(exists && (existing.attributes & DOS64_ATTR_DIRECTORY))
    {
        fail(EXIT_WRITE, "File creation error - %s", target);
        return;
    }

    // /Z resumes a copy an earlier XCOPY /Z left with a restart record beside it.
    uint64_t resume = exists && opt.restartable ? restart_point(source, target, data, existing.size) : 0;

    // /U copies only what the destination has; /D, only what is newer than the copy there, which a partial copy is
    // not.
    if(opt.update && !exists) return;
    if(opt.newer && exists && !resume &&
       copy_compare_times((const copy_time *)&data->info.modified, (const copy_time *)&existing.modified) <= 0)
        return;

    char true_source[PATH_BYTES], true_target[PATH_BYTES];

    if(exists && dos64_truename(source, true_source, sizeof(true_source)) >= 0 &&
       dos64_truename(target, true_target, sizeof(true_target)) >= 0 && !dos64_stricmp(true_source, true_target))
    {
        fail(EXIT_INIT, "File cannot be copied onto itself%s", "");
        return;
    }

    if(opt.tree)
    {
        if(!opt.list && !make_directories(target_directory)) fail(EXIT_WRITE, "Unable to create directory%s", "");

        return;
    }

    if(opt.prompt)
    {
        char question[PATH_BYTES + 16];

        snprintf(question, sizeof(question), "%s (Y/N)?", seen);

        int answer = ask(question, "YN");

        if(!answer) stop_by_user();
        if(answer == 'N') return;
    }

    // A partial copy is XCOPY's own: it is resumed without asking.
    if(exists && opt.ask && !opt.list && !resume)
    {
        char question[PATH_BYTES + 32];

        char listed[PATH_BYTES];

        snprintf(question, sizeof(question), "Overwrite %s (Yes/No/All)?",
                 shell_list_path(target, listed, sizeof(listed)));

        int answer = ask(question, "YNA");

        if(!answer) stop_by_user();
        if(answer == 'N') return;
        if(answer == 'A') opt.ask = false;
    }

    if(exists && (existing.attributes & DOS64_ATTR_READ_ONLY) && !opt.list)
    {
        if(!opt.read_only)
        {
            fail(EXIT_WRITE, "Access denied - %s", target);
            return;
        }

        dos64_set_attributes(target, existing.attributes & ~DOS64_ATTR_READ_ONLY);
    }

    // The directory is made first, so that /F shows the aliases of its names the code page does not spell.
    if(!opt.list && !destination_file && !make_directories(target_directory))
    {
        fail(EXIT_WRITE, "Unable to create directory - %s", target_directory);
        return;
    }

    if(opt.full)
    {
        char listed_source[PATH_BYTES], listed[PATH_BYTES];

        // A directory /L did not make has no aliases yet: the names of the source's, as the copy's would be.
        if(destination_file || dos64_get_attributes(target_directory) >= 0)
            shell_list_new_path(target, data->short_name, listed, sizeof(listed));
        else
            copy_join(target_shown, shell_listed_name(name, data->short_name, shell_listing_codepage()), listed,
                      sizeof(listed));

        printf("%s -> %s\n", shell_list_path(source, listed_source, sizeof(listed_source)), listed);
    }
    else if(!opt.quiet)
        printf("%s\n", seen);

    if(opt.list)
    {
        copied++;
        return;
    }

    if(!copy_data(source, target, data, resume)) return;

    copied++;

    // /M clears the archive attribute of what it copied.
    if(opt.reset) dos64_set_attributes(source, data->info.attributes & ~DOS64_ATTR_ARCHIVE);
}

/** Whether a file the search found is one to copy. */
static bool selected(const dos64_find_data *data)
{
    uint8_t attributes = data->info.attributes;

    if(attributes & (DOS64_ATTR_DIRECTORY | DOS64_ATTR_VOLUME)) return false;
    if((attributes & (DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM)) && !opt.hidden) return false;
    if((opt.archive || opt.reset) && !(attributes & DOS64_ATTR_ARCHIVE)) return false;
    if(opt.dated)
    {
        copy_time day = *(const copy_time *)&data->info.modified;

        day.hour = day.minute = day.second = day.hundredths = 0;

        if(copy_compare_times(&day, &opt.date) < 0) return false;
    }

    return true;
}

typedef struct
{
    char name[768];
    char short_name[13 * 6];
} subdirectory;

/** Copies what @p directory holds to @p target_directory, and with /S its subdirectories too. */
static void walk(const char *directory, const char *target_directory, const char *shown)
{
    char            pattern[PATH_BYTES];
    dos64_find_data data;
    unsigned        files = DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM | DOS64_ATTR_READ_ONLY | DOS64_ATTR_ARCHIVE;

    if(interrupted) stop_by_user();

    // /E makes every directory, even an empty one; /S only those that get files.
    if(opt.empty && !opt.list && !destination_file && !make_directories(target_directory))
        fail(EXIT_WRITE, "Unable to create directory - %s", target_directory);

    if(copy_join(directory, source_pattern, pattern, sizeof(pattern)))
    {
        int64_t search = dos64_find_first(pattern, files, &data);

        for(int64_t status = search; status >= 0; status = dos64_find_next(search, &data))
        {
            if(!selected(&data)) continue;

            found++;
            copy_one(directory, target_directory, shown, &data);

            if(interrupted)
            {
                dos64_find_close(search);
                stop_by_user();
            }
        }

        if(search >= 0) dos64_find_close(search);
    }

    if(!opt.recurse) return;

    // The subdirectories are listed first, so that no search stays open while they are copied.
    subdirectory *list  = NULL;
    size_t        count = 0;

    if(!copy_join(directory, "*", pattern, sizeof(pattern))) return;

    int64_t search = dos64_find_first(pattern, files | DOS64_ATTR_DIRECTORY, &data);

    for(int64_t status = search; status >= 0; status = dos64_find_next(search, &data))
    {
        if(!(data.info.attributes & DOS64_ATTR_DIRECTORY)) continue;
        if(!strcmp(data.name, ".") || !strcmp(data.name, "..")) continue;
        if((data.info.attributes & (DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM)) && !opt.hidden) continue;

        subdirectory *grown = realloc(list, (count + 1) * sizeof(*list));

        if(!grown) break;

        list = grown;
        snprintf(list[count].name, sizeof(list[count].name), "%s", data.name);
        snprintf(list[count].short_name, sizeof(list[count].short_name), "%s", data.short_name);
        count++;
    }

    if(search >= 0) dos64_find_close(search);

    for(size_t i = 0; i < count; i++)
    {
        char        below[PATH_BYTES], target_below[PATH_BYTES], shown_below[PATH_BYTES];
        const char *name = opt.short_names && list[i].short_name[0] ? list[i].short_name : list[i].name;

        if(!copy_join(directory, list[i].name, below, sizeof(below)) ||
           !copy_join(target_directory, name, target_below, sizeof(target_below)) ||
           !copy_join(shown, shell_listed_name(list[i].name, list[i].short_name, shell_listing_codepage()), shown_below,
                      sizeof(shown_below)))
            continue;

        // A directory is matched with its backslash, so that "\\OBJ\\" excludes the directory OBJ.
        char with_slash[PATH_BYTES + 1];

        snprintf(with_slash, sizeof(with_slash), "%s\\", below);

        if(opt.excluded_count && copy_excluded((const char *const *)opt.excluded, opt.excluded_count, with_slash))
            continue;

        char above[PATH_BYTES];

        snprintf(above, sizeof(above), "%s", target_shown);

        if(!destination_file)
            copy_join(above, shell_listed_name(name, list[i].short_name, shell_listing_codepage()), target_shown,
                      sizeof(target_shown));

        walk(below, destination_file ? target_directory : target_below, shown_below);
        snprintf(target_shown, sizeof(target_shown), "%s", above);
    }

    free(list);
}

/** Whether @p path names a directory that is there. */
static bool is_directory(const char *path)
{
    int64_t attributes = dos64_get_attributes(path);

    return attributes >= 0 && (attributes & DOS64_ATTR_DIRECTORY);
}

/** Works out the source: its directory, the pattern in it and how it is shown. */
static void find_source(const char *source)
{
    size_t length = strlen(source);
    bool   whole  = !shell_has_wildcards(source) &&
                    (is_directory(source) || source[length - 1] == '\\' || (length == 2 && source[1] == ':'));
    char   directory[PATH_BYTES];

    if(whole)
    {
        // A directory: all of it.
        snprintf(directory, sizeof(directory), "%s", source);
        snprintf(source_pattern, sizeof(source_pattern), "*");
        snprintf(source_shown, sizeof(source_shown), "%s", source);
    }
    else
    {
        const char *name = copy_name_part(source);

        snprintf(directory, sizeof(directory), "%.*s", (int)(name - source), source);
        snprintf(source_pattern, sizeof(source_pattern), "%s", name);
        snprintf(source_shown, sizeof(source_shown), "%s", directory);

        if(!directory[0]) snprintf(directory, sizeof(directory), ".");
    }

    if(!absolute(directory, source_directory, sizeof(source_directory)))
    {
        printf("Invalid drive specification\n");
        exit(EXIT_INIT);
    }

    if(!is_directory(source_directory))
    {
        printf("Invalid path\n");
        exit(EXIT_INIT);
    }
}

/** Whether the source is more than one file: wildcards, a directory, or /S. */
static bool several_sources(void)
{ return opt.recurse || shell_has_wildcards(source_pattern) || !strcmp(source_pattern, "*"); }

/** Works out the destination: a directory, a file, or a directory and a pattern to rename by. */
static void find_destination(const char *target)
{
    char   path[PATH_BYTES];
    size_t length = strlen(target);

    if(shell_has_wildcards(copy_name_part(target)))
    {
        const char *name = copy_name_part(target);

        snprintf(destination_mask, sizeof(destination_mask), "%s", name);
        snprintf(path, sizeof(path), "%.*s", (int)(name - target), target);

        if(!path[0]) snprintf(path, sizeof(path), ".");
    }
    else
        snprintf(path, sizeof(path), "%s", target);

    if(!absolute(path, destination, sizeof(destination)))
    {
        printf("Invalid drive specification\n");
        exit(EXIT_INIT);
    }

    if(destination_mask[0] || is_directory(destination)) return;

    int64_t attributes = dos64_get_attributes(destination);

    // A file that is there takes the copies; a name ending with \ or a bare drive is a directory.
    if(attributes >= 0)
    {
        destination_file = true;
        return;
    }

    if(target[length - 1] == '\\' || (length == 2 && target[1] == ':')) return;

    if(opt.directory && several_sources()) return;

    for(;;)
    {
        printf("Does %s specify a file name\n"
               "or directory name on the target\n"
               "(F = file, D = directory)?",
               target);
        fflush(stdout);

        int key = read_key();

        if(!key) exit(EXIT_BREAK);

        if(key == 'F' || key == 'D')
        {
            printf("%c\n", key);
            destination_file = key == 'F';
            return;
        }

        printf("\n");
    }
}

int main(int argc, char **argv)
{
    const char *names[2] = {NULL, NULL};
    int         count    = 0;
    char        bad[PATH_BYTES];

    // COPYCMD presets /Y or /-Y; the command line comes after it.
    const char *preset = getenv("COPYCMD");

    if(preset)
    {
        char copy[PATH_BYTES];

        snprintf(copy, sizeof(copy), "%s", preset);

        for(char *word = strtok(copy, " \t"); word; word = strtok(NULL, " \t"))
            if(!dos64_stricmp(word, "/Y"))
                opt.ask = false;
            else if(!dos64_stricmp(word, "/-Y"))
                opt.ask = true;
    }

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(!strcmp(a, "/?"))
        {
            usage();
            return EXIT_OK;
        }

        if(a[0] == '/')
        {
            if(!parse_switches(a, bad, sizeof(bad)))
            {
                printf("Invalid switch - %s\n", bad);
                return EXIT_INIT;
            }

            continue;
        }

        // A name may have switches stuck to it: "SRC\*.*/S".
        char *slash = strchr(a, '/');
        char  name[PATH_BYTES];

        snprintf(name, sizeof(name), "%.*s", slash ? (int)(slash - a) : (int)strlen(a), a);

        if(count == 2)
        {
            printf("Too many parameters - %s\n", name);
            return EXIT_INIT;
        }

        names[count++] = strdup(name);

        if(slash && !parse_switches(slash, bad, sizeof(bad)))
        {
            printf("Invalid switch - %s\n", bad);
            return EXIT_INIT;
        }
    }

    if(!count)
    {
        printf("Invalid number of parameters\n");
        return EXIT_INIT;
    }

    buffer = malloc(BUFFER);

    if(!buffer)
    {
        printf("Insufficient memory\n");
        return EXIT_INIT;
    }

    dos64_set_handler(DOS64_HANDLER_CTRL_C, (void *)on_break);

    find_source(names[0]);
    find_destination(names[1] ? names[1] : ".");

    // Copying a tree into itself would never end.
    if(opt.recurse && !destination_file && copy_path_inside(source_directory, destination))
    {
        printf("Cannot perform a cyclic copy\n");
        return EXIT_INIT;
    }

    if(opt.wait)
    {
        printf("Press any key to begin copying file(s)");
        fflush(stdout);

        if(!read_key()) return EXIT_BREAK;

        printf("\n");
    }

    if(!opt.quiet && !opt.list) printf("Reading source file(s)...\n");

    shell_list_path(destination, target_shown, sizeof(target_shown));
    walk(source_directory, destination, source_shown);

    if(!found)
    {
        printf("File not found - %s\n", names[0]);
        printf("0 File(s) copied\n");
        return result > EXIT_NONE ? result : EXIT_NONE;
    }

    if(opt.list)
        printf("%lu File(s)\n", copied);
    else if(!opt.tree)
        printf("%lu File(s) copied\n", copied);

    return result;
}