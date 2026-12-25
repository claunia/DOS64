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
 * @file deltree.c
 * @brief DELTREE: deletes directories with all they hold, and files, whatever their attributes.
 *
 * Each argument may have wildcards, which match files and directories alike, hidden and system ones too. Without /Y
 * each match is confirmed first, with MS-DOS's question. Read-only, hidden and system files are deleted as any other.
 * DR-DOS 6's XDEL is here too: /S deletes a pattern's files in every subdirectory and keeps the directories, /D
 * removes the subdirectories left empty, /O overwrites files before deleting them, and /N is /Y. The exit code is 0,
 * or 1 when something could not be deleted.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <copy/copy.h>
#include <dos64.h>
#include <shell/listing.h>

#define PATH_BYTES 1024
#define WIPE_BYTES 65536  ///< What /O writes at a time.

#define EVERYTHING \
    (DOS64_ATTR_READ_ONLY | DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM | DOS64_ATTR_DIRECTORY | DOS64_ATTR_ARCHIVE)

static int result;

/** The switches. */
static bool yes, subdirectories, empty_ones, overwrite;

typedef struct
{
    char    name[768];
    uint8_t attributes;
} entry;

/** A path found, as messages show it: each name the code page does not spell by its alias, which can be typed. */
static const char *shown(const char *path)
{
    static char listed[PATH_BYTES];

    return shell_list_path(path, listed, sizeof(listed));
}

/** The entries of @p directory that match @p pattern, without . and ..; NULL when there are none. */
static entry *list(const char *directory, const char *pattern, size_t *count)
{
    char            path[PATH_BYTES];
    dos64_find_data data;
    entry          *entries = NULL;

    *count = 0;

    if(!copy_join(directory, pattern, path, sizeof(path))) return NULL;

    int64_t search = dos64_find_first(path, EVERYTHING, &data);

    for(int64_t status = search; status >= 0; status = dos64_find_next(search, &data))
    {
        if(!strcmp(data.name, ".") || !strcmp(data.name, "..") || (data.info.attributes & DOS64_ATTR_VOLUME)) continue;

        entry *grown = realloc(entries, (*count + 1) * sizeof(*entries));

        if(!grown) break;

        entries = grown;
        snprintf(entries[*count].name, sizeof(entries[*count].name), "%s", data.name);
        entries[*count].attributes = data.info.attributes;
        (*count)++;
    }

    if(search >= 0) dos64_find_close(search);

    return entries;
}

/** /O: writes zeros over all of a file, and makes sure they are on the disk, so that nothing can bring it back. */
static bool wipe(const char *path)
{
    static uint8_t  zeros[WIPE_BYTES];
    dos64_file_info info;
    int64_t         handle = dos64_open(path, DOS64_OPEN_WRITE, 0);
    bool            done   = handle >= 0 && dos64_handle_info(handle, &info) >= 0;

    for(uint64_t left = done ? info.size : 0; done && left;)
    {
        size_t  n       = left < sizeof(zeros) ? (size_t)left : sizeof(zeros);
        int64_t written = dos64_write(handle, zeros, n);

        done = written == (int64_t)n;
        left -= n;
    }

    if(done) done = dos64_flush(handle) >= 0;

    if(handle >= 0) dos64_close(handle);

    return done;
}

/** Deletes a file, whatever its attributes; with /O, overwritten first. */
static void delete_file(const char *path)
{
    dos64_set_attributes(path, 0);

    if(overwrite && !wipe(path))
    {
        printf("Unable to overwrite file - %s\n", shown(path));
        result = 1;
        return;
    }

    if(dos64_delete(path) < 0)
    {
        printf("Unable to delete file - %s\n", shown(path));
        result = 1;
    }
}

/** Deletes @p path and everything below it. */
static void delete_tree(const char *path)
{
    size_t count;
    entry *entries = list(path, "*", &count);

    for(size_t i = 0; i < count; i++)
    {
        char below[PATH_BYTES];

        if(!copy_join(path, entries[i].name, below, sizeof(below))) continue;

        if(entries[i].attributes & DOS64_ATTR_DIRECTORY)
            delete_tree(below);
        else
            delete_file(below);
    }

    free(entries);
    dos64_set_attributes(path, DOS64_ATTR_DIRECTORY);

    if(dos64_rmdir(path) < 0)
    {
        printf("Unable to remove directory - %s\n", shown(path));
        result = 1;
    }
}

/** Asks @p question until the answer is Y or N; true for Y. */
static bool confirm(const char *question)
{
    printf("%s", question);
    fflush(stdout);

    for(;;)
    {
        int key = toupper((int)(dos64_console_read(0) & 0xFF));

        if(!key)
        {
            dos64_console_read(0);
            continue;
        }

        if(key == 'Y' || key == 'N')
        {
            printf("%c\n", key);
            return key == 'Y';
        }
    }
}

/** Whether the current directory of @p path's drive is @p path or below it. */
static bool holds_current(const char *path)
{
    char cwd[PATH_BYTES], whole[PATH_BYTES];
    int  drive = path[0] && path[1] == ':' ? toupper((unsigned char)path[0]) - 'A' + 1 : 0;

    if(dos64_getcwd(drive, cwd, sizeof(cwd)) < 0 || !copy_absolute(path, cwd, whole, sizeof(whole))) return false;

    return copy_path_inside(whole, cwd);
}

/** Whether @p directory has nothing in it. */
static bool is_empty(const char *directory)
{
    size_t count;
    entry *entries = list(directory, "*", &count);

    free(entries);
    return count == 0;
}

/**
 * XDEL's way: deletes the files of @p directory that match @p pattern and, with /S, those of its subdirectories; with
 * /D, the subdirectories left empty go too.
 */
static void sweep(const char *directory, const char *pattern)
{
    size_t count;
    entry *entries = list(directory, pattern, &count);

    for(size_t i = 0; i < count; i++)
    {
        char path[PATH_BYTES];

        if((entries[i].attributes & DOS64_ATTR_DIRECTORY) || !copy_join(directory, entries[i].name, path, sizeof(path)))
            continue;

        printf("Deleting %s...\n", shown(path));
        delete_file(path);
    }

    free(entries);

    if(!subdirectories && !empty_ones) return;

    entries = list(directory, "*", &count);

    for(size_t i = 0; i < count; i++)
    {
        char path[PATH_BYTES];

        if(!(entries[i].attributes & DOS64_ATTR_DIRECTORY) ||
           !copy_join(directory, entries[i].name, path, sizeof(path)))
            continue;

        if(subdirectories) sweep(path, pattern);

        if(empty_ones && is_empty(path) && !holds_current(path))
        {
            printf("Removing %s...\n", shown(path));
            dos64_set_attributes(path, DOS64_ATTR_DIRECTORY);

            if(dos64_rmdir(path) < 0)
            {
                printf("Unable to remove directory - %s\n", shown(path));
                result = 1;
            }
        }
    }

    free(entries);
}

/** /S and /D: the files a pattern names, in the directory and with /S below it, after one question. */
static void xdel(const char *argument)
{
    char        directory[PATH_BYTES];
    const char *pattern = copy_name_part(argument);
    int64_t     kind    = dos64_get_attributes(argument);

    // A directory named alone stands for all its files.
    if(!pattern[0] || !strcmp(pattern, ".") || !strcmp(pattern, "..") ||
       (kind >= 0 && (kind & DOS64_ATTR_DIRECTORY) && !strpbrk(pattern, "*?")))
    {
        snprintf(directory, sizeof(directory), "%s", argument);
        pattern = "*.*";
    }
    else
        snprintf(directory, sizeof(directory), "%.*s", (int)(pattern - argument), argument);

    if(dos64_get_attributes(directory[0] ? directory : ".") < 0)
    {
        printf("Invalid path - %s\n", argument);
        result = 1;
        return;
    }

    if(!yes)
    {
        char whole[PATH_BYTES];

        shell_list_full_path(directory[0] ? directory : ".", whole, sizeof(whole));

        printf("Path:  %s\nFiles: %s\n", whole, pattern);

        if(subdirectories) printf("Files in its subdirectories will be deleted too.\n");

        if(empty_ones) printf("Subdirectories left empty will be removed.\n");

        if(!confirm("Is this what you wish to do? [yn] ")) return;
    }

    sweep(directory, pattern);
}

/** Deletes what @p argument names, asking first unless /Y. */
static void deltree(const char *argument)
{
    const char *name = copy_name_part(argument);
    char        directory[PATH_BYTES];

    if(!name[0] || !strcmp(name, ".") || !strcmp(name, ".."))
    {
        printf("Invalid path - %s\n", argument);
        result = 1;
        return;
    }

    snprintf(directory, sizeof(directory), "%.*s", (int)(name - argument), argument);

    size_t count;
    entry *entries = list(directory, name, &count);

    for(size_t i = 0; i < count; i++)
    {
        char path[PATH_BYTES], question[PATH_BYTES + 64];
        bool tree = entries[i].attributes & DOS64_ATTR_DIRECTORY;

        if(!copy_join(directory, entries[i].name, path, sizeof(path))) continue;

        if(!yes)
        {
            if(tree)
                snprintf(question, sizeof(question), "Delete directory \"%s\" and all its subdirectories? [yn] ",
                         shown(path));
            else
                snprintf(question, sizeof(question), "Delete file \"%s\"? [yn] ", shown(path));

            if(!confirm(question)) continue;
        }

        if(tree && holds_current(path))
        {
            printf("Cannot delete the current directory - %s\n", shown(path));
            result = 1;
            continue;
        }

        printf("Deleting %s...\n", shown(path));

        if(tree)
            delete_tree(path);
        else
            delete_file(path);
    }

    free(entries);
}

int main(int argc, char **argv)
{
    int paths = 0;

    for(int i = 1; i < argc; i++)
    {
        if(argv[i][0] != '/') continue;

        if(!strcmp(argv[i], "/?"))
        {
            printf("Deletes directories, with every file and subdirectory in them, and files.\n\n"
                   "DELTREE [/Y | /N] [/S] [/D] [/O] [drive:]path [[drive:]path ...]\n\n"
                   "  [drive:]path  A directory or file to delete; wildcards name several.\n"
                   "  /Y or /N      Deletes without asking first.\n"
                   "  /S            Deletes the files the path names in every subdirectory too,\n"
                   "                and keeps the directories.\n"
                   "  /D            Removes the subdirectories that are left empty.\n"
                   "  /O            Overwrites files before deleting them, so that nothing can\n"
                   "                bring them back.\n\n"
                   "Everything under a directory deleted is gone: use it with care.\n");
            return 0;
        }

        if(!dos64_stricmp(argv[i], "/Y") || !dos64_stricmp(argv[i], "/N"))
            yes = true;
        else if(!dos64_stricmp(argv[i], "/S"))
            subdirectories = true;
        else if(!dos64_stricmp(argv[i], "/D"))
            empty_ones = true;
        else if(!dos64_stricmp(argv[i], "/O"))
            overwrite = true;
        else
        {
            printf("Invalid switch - %s\n", argv[i]);
            return 1;
        }
    }

    for(int i = 1; i < argc; i++)
        if(argv[i][0] != '/')
        {
            if(subdirectories || empty_ones)
                xdel(argv[i]);
            else
                deltree(argv[i]);

            paths++;
        }

    if(!paths)
    {
        printf("Required parameter missing\n");
        return 1;
    }

    return result;
}