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
 * @file attrib.c
 * @brief ATTRIB: shows or changes the read-only, archive, system and hidden attributes of files.
 *
 * MS-DOS's syntax and listing, ATTRIB [+R|-R] [+A|-A] [+S|-S] [+H|-H] [[drive:][path]filename] [/S], with Windows' /D,
 * which makes wildcards and /S reach directories as well; a directory named without wildcards is always itself. The
 * attribute changes and the wildcards are lib/shell's, which COMMAND.COM's ATTRIB uses too.
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include <dos64.h>
#include <shell/attrib.h>
#include <shell/listing.h>
#include <shell/select.h>

#define PATH_BYTES 1024
#define MAX_NAMES  64

typedef struct
{
    shell_attribute_change change;
    bool                   recurse;      ///< /S.
    bool                   directories;  ///< /D: wildcards match directories too.
    int                    result;
} options;

static void usage(void)
{
    printf("Displays or changes file attributes.\n\n"
           "ATTRIB [+R | -R] [+A | -A] [+S | -S] [+H | -H] [[drive:][path]filename]\n"
           "       [/S [/D]]\n\n"
           "  +   Sets an attribute.\n"
           "  -   Clears an attribute.\n"
           "  R   Read-only file attribute.\n"
           "  A   Archive file attribute.\n"
           "  S   System file attribute.\n"
           "  H   Hidden file attribute.\n"
           "  /S  Processes files in all directories in the specified path.\n"
           "  /D  Processes directories as well.\n");
}

/** Splits a file specification into its directory, with its final backslash or colon, and its name. */
static void split(const char *spec, char *directory, size_t size, const char **name)
{
    const char *last = NULL;

    for(const char *p = spec; *p; p++)
        if(*p == '\\' || *p == '/' || (*p == ':' && p == spec + 1)) last = p;

    size_t length = last ? (size_t)(last - spec) + 1 : 0;

    snprintf(directory, size, "%.*s", (int)length, spec);
    *name = spec + length;
}

static bool dots(const char *name) { return !strcmp(name, ".") || !strcmp(name, ".."); }

/** Shows or changes the attributes of one file or directory. */
static void visit(options *o, const char *path, uint8_t attributes)
{
    char full[PATH_BYTES], columns[12];

    // Its full path, each name the code page does not spell by its alias, which can be typed back.
    shell_list_full_path(path, full, sizeof(full));

    if(o->change.set || o->change.clear)
    {
        uint8_t changes = o->change.set | o->change.clear;

        // As MS-DOS: a system or hidden file is changed only when the change says what becomes of S and H.
        if((attributes & (DOS64_ATTR_SYSTEM | DOS64_ATTR_HIDDEN)) &&
           !(changes & (DOS64_ATTR_SYSTEM | DOS64_ATTR_HIDDEN)))
        {
            printf("Not resetting %s file - %s\n", attributes & DOS64_ATTR_SYSTEM ? "system" : "hidden", full);
            return;
        }

        uint8_t now = shell_attribute_apply(&o->change, attributes);

        if(now != attributes && dos64_set_attributes(path, now & (uint8_t)~DOS64_ATTR_DIRECTORY) < 0)
        {
            printf("Access denied - %s\n", full);
            o->result = 1;
        }

        return;
    }

    shell_attribute_columns(attributes, columns);
    printf("%s%s\n", columns, full);
}

/** Handles the entries of @p directory that match @p pattern, then its subdirectories with /S. Returns how many. */
static long walk(options *o, const char *directory, const char *pattern)
{
    char            search[PATH_BYTES], path[PATH_BYTES];
    dos64_find_data data;
    long            count    = 0;
    bool            wildcard = shell_has_wildcards(pattern);
    unsigned        all      = DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM | DOS64_ATTR_DIRECTORY | DOS64_ATTR_READ_ONLY;

    snprintf(search, sizeof(search), "%s*", directory);

    int64_t handle = dos64_find_first(search, all, &data);

    if(handle >= 0)
    {
        do
        {
            bool is_directory = data.info.attributes & DOS64_ATTR_DIRECTORY;

            if(dots(data.name)) continue;

            if(!shell_wildcard(pattern, data.name) && !(data.short_name[0] && shell_wildcard(pattern, data.short_name)))
                continue;

            // Wildcards reach directories only with /D; a directory named alone is itself.
            if(is_directory && wildcard && !o->directories) continue;

            snprintf(path, sizeof(path), "%s%s", directory, data.name);
            visit(o, path, data.info.attributes);
            count++;
        } while(dos64_find_next(handle, &data) >= 0);

        dos64_find_close(handle);
    }

    if(!o->recurse) return count;

    // /S: the same in every directory below, in the order the directory has them.
    if((handle = dos64_find_first(search, all, &data)) < 0) return count;

    do
    {
        if(!(data.info.attributes & DOS64_ATTR_DIRECTORY) || dots(data.name)) continue;

        snprintf(path, sizeof(path), "%s%s\\", directory, data.name);
        count += walk(o, path, pattern);
    } while(dos64_find_next(handle, &data) >= 0);

    dos64_find_close(handle);
    return count;
}

static void process(options *o, const char *spec)
{
    char        directory[PATH_BYTES], whole[PATH_BYTES];
    const char *name;

    // A drive or a directory ending in a backslash means every file in it.
    split(spec, directory, sizeof(directory), &name);

    if(!*name) name = "*.*";

    snprintf(whole, sizeof(whole), "%s%s", directory, name);

    if(walk(o, directory, name)) return;

    printf("File not found - %s\n", whole);
    o->result = 1;
}

int main(int argc, char **argv)
{
    options     o = {0};
    const char *names[MAX_NAMES];
    int         count = 0;

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(a[0] == '/')
        {
            char letter = (char)toupper((unsigned char)a[1]);

            if(a[1] == '?' && !a[2])
            {
                usage();
                return 0;
            }

            if(letter == 'S' && !a[2])
                o.recurse = true;
            else if(letter == 'D' && !a[2])
                o.directories = true;
            else
            {
                printf("Invalid switch - %s\n", a);
                return 1;
            }

            continue;
        }

        if(shell_attribute_is_change(a))
        {
            if(!shell_attribute_change_parse(a, &o.change))
            {
                printf("Parameter format not correct - %s\n", a);
                return 1;
            }

            // D in a change is 4DOS's way of saying /D.
            o.directories |= o.change.directories;
            continue;
        }

        if(count == MAX_NAMES)
        {
            printf("Too many parameters - %s\n", a);
            return 1;
        }

        names[count++] = a;
    }

    if(!count) process(&o, "*.*");

    for(int i = 0; i < count; i++) process(&o, names[i]);

    return o.result;
}