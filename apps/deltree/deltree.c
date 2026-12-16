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
 * The exit code is 0, or 1 when something could not be deleted.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <copy/copy.h>
#include <dos64/dos64.h>

#define PATH_BYTES 1024

#define EVERYTHING \
    (DOS64_ATTR_READ_ONLY | DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM | DOS64_ATTR_DIRECTORY | DOS64_ATTR_ARCHIVE)

static int result;

typedef struct
{
    char    name[768];
    uint8_t attributes;
} entry;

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

/** Deletes a file, whatever its attributes. */
static void delete_file(const char *path)
{
    dos64_set_attributes(path, 0);

    if(dos64_delete(path) < 0)
    {
        printf("Unable to delete file - %s\n", path);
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
        printf("Unable to remove directory - %s\n", path);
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

/** Deletes what @p argument names, asking first unless @p yes. */
static void deltree(const char *argument, bool yes)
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
                snprintf(question, sizeof(question), "Delete directory \"%s\" and all its subdirectories? [yn] ", path);
            else
                snprintf(question, sizeof(question), "Delete file \"%s\"? [yn] ", path);

            if(!confirm(question)) continue;
        }

        if(tree && holds_current(path))
        {
            printf("Cannot delete the current directory - %s\n", path);
            result = 1;
            continue;
        }

        printf("Deleting %s...\n", path);

        if(tree)
            delete_tree(path);
        else
            delete_file(path);
    }

    free(entries);
}

int main(int argc, char **argv)
{
    bool yes   = false;
    int  paths = 0;

    for(int i = 1; i < argc; i++)
    {
        if(argv[i][0] != '/') continue;

        if(!strcmp(argv[i], "/?"))
        {
            printf("Deletes a directory and all the subdirectories and files in it.\n\n"
                   "To delete one or more files and directories:\n"
                   "DELTREE [/Y] [drive:]path [[drive:]path[...]]\n\n"
                   "  /Y              Suppresses prompting to confirm you want to delete\n"
                   "                  the subdirectory.\n"
                   "  [drive:]path    Specifies the name of the directory you want to delete.\n\n"
                   "Note: Use DELTREE cautiously. Every file and subdirectory within the\n"
                   "specified directory will be deleted.\n");
            return 0;
        }

        if(strcasecmp(argv[i], "/Y"))
        {
            printf("Invalid switch - %s\n", argv[i]);
            return 1;
        }

        yes = true;
    }

    for(int i = 1; i < argc; i++)
        if(argv[i][0] != '/')
        {
            deltree(argv[i], yes);
            paths++;
        }

    if(!paths)
    {
        printf("Required parameter missing\n");
        return 1;
    }

    return result;
}