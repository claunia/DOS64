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
 * @file replace.c
 * @brief REPLACE: replaces files in a directory with the source files of the same name, or adds the missing ones.
 *
 * The switches are MS-DOS 6.22's and PC-DOS 7's (/A /P /R /S /U /W) and DR-DOS 7's /H, for hidden and system files,
 * and /N, which only shows what would be done. The exit codes are MS-DOS's: 0, 2 when no source file is found, 3 for a
 * path that is not there, 5 for a read-only file without /R or a file that cannot be written, 8 without memory, 11
 * for a bad command line and 15 for a drive that is not there.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <copy/copy.h>
#include <dos64.h>
#include <shell/listing.h>

_Static_assert(sizeof(copy_time) == sizeof(dos64_time), "copy_time is laid out as dos64_time");

#define PATH_BYTES 1024
#define BUFFER     (256 * 1024)

#define EXIT_OK        0
#define EXIT_NOT_FOUND 2
#define EXIT_PATH      3
#define EXIT_ACCESS    5
#define EXIT_MEMORY    8
#define EXIT_SYNTAX    11
#define EXIT_DRIVE     15

static bool add, prompt, read_only, subdirectories, update, wait, hidden, preview;

static char          source_directory[PATH_BYTES], source_pattern[PATH_BYTES];
static unsigned long done;
static char         *buffer;

typedef struct
{
    char            name[768];
    char            short_name[13 * 6];  ///< Its alias, in UTF-8.
    dos64_file_info info;
} source_file;

static source_file *sources;
static size_t       source_count;

/**
 * A path as REPLACE shows it: each name the code page does not spell by its alias, which can be typed back, and that of
 * a file about to be added by its source's.
 */
static const char *shown(const char *path, const char *alias)
{
    static char listed[PATH_BYTES];

    return shell_list_new_path(path, alias, listed, sizeof(listed));
}

/** Reads a key and shows it; true for Y. Keys other than Y and N are ignored. */
static bool confirm(const char *verb, const char *path, const char *alias)
{
    printf("%s %s? (Y/N) ", verb, shown(path, alias));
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

/** Ends REPLACE with @p code after the count of what it did. */
static _Noreturn void finish(int code)
{
    if(done)
        printf("%lu file(s) %s\n", done, add ? "added" : "replaced");
    else
        printf("No files %s\n", add ? "added" : "replaced");

    exit(code);
}

/** Copies @p source over @p target with its date, time and attributes; ends REPLACE when it cannot. */
static void copy_file(const char *source, const char *target, const dos64_file_info *info)
{
    int64_t input = dos64_open(source, DOS64_OPEN_READ, 0);

    if(input < 0)
    {
        printf("Access denied - %s\n", shown(source, NULL));
        finish(EXIT_ACCESS);
    }

    int64_t output = dos64_create(target, 0);

    if(output < 0)
    {
        dos64_close(input);
        printf("Access denied - %s\n", shown(target, NULL));
        finish(EXIT_ACCESS);
    }

    int64_t got, put = 0;
    bool    short_write = false;

    while((got = dos64_read(input, buffer, BUFFER)) > 0)
        if((put = dos64_write(output, buffer, (size_t)got)) != got)
        {
            short_write = true;
            break;
        }

    dos64_close(input);
    dos64_close(output);

    if(got < 0 || short_write)
    {
        dos64_delete(target);

        if(got >= 0 && (put >= 0 || put == -DOS64_E_DISK_FULL))
        {
            printf("Insufficient disk space\n");
            finish(39);
        }

        printf("%s fault - %s\n", got < 0 ? "Read" : "Write", shown(got < 0 ? source : target, NULL));
        finish(got < 0 ? 30 : 29);
    }

    dos64_set_times(target, NULL, &info->modified, NULL);
    dos64_set_attributes(target, (info->attributes & (DOS64_ATTR_READ_ONLY | DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM)) |
                                     DOS64_ATTR_ARCHIVE);
}

/** Replaces, or with /A adds, the source files in @p directory. */
static void replace_in(const char *directory)
{
    for(size_t i = 0; i < source_count; i++)
    {
        char            source[PATH_BYTES], target[PATH_BYTES];
        dos64_file_info existing;

        if(!copy_join(source_directory, sources[i].name, source, sizeof(source)) ||
           !copy_join(directory, sources[i].name, target, sizeof(target)))
            continue;

        bool exists = dos64_get_info(target, &existing) >= 0;

        if(add)
        {
            if(exists) continue;
        }
        else
        {
            if(!exists || (existing.attributes & (DOS64_ATTR_DIRECTORY | DOS64_ATTR_VOLUME))) continue;

            // Hidden and system files are left alone unless /H.
            if((existing.attributes & (DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM)) && !hidden) continue;

            // /U replaces only what is older than the source.
            if(update && copy_compare_times((const copy_time *)&existing.modified,
                                            (const copy_time *)&sources[i].info.modified) >= 0)
                continue;

            if(!dos64_stricmp(source, target))
            {
                printf("File cannot be copied onto itself - %s\n", shown(target, NULL));
                continue;
            }
        }

        if(prompt && !confirm(add ? "Add" : "Replace", target, sources[i].short_name)) continue;

        if(exists && (existing.attributes & DOS64_ATTR_READ_ONLY))
        {
            if(!read_only)
            {
                printf("Access denied - %s\n", shown(target, NULL));
                finish(EXIT_ACCESS);
            }

            if(!preview) dos64_set_attributes(target, existing.attributes & ~DOS64_ATTR_READ_ONLY);
        }

        printf("%s %s\n", add ? "Adding" : "Replacing", shown(target, sources[i].short_name));

        if(!preview) copy_file(source, target, &sources[i].info);

        done++;
    }

    if(!subdirectories) return;

    // The subdirectories are listed first, so that no search stays open while files are written.
    char            pattern[PATH_BYTES];
    dos64_find_data data;
    char (*names)[768] = NULL;
    size_t count       = 0;

    if(!copy_join(directory, "*", pattern, sizeof(pattern))) return;

    int64_t search = dos64_find_first(
        pattern, DOS64_ATTR_DIRECTORY | DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM | DOS64_ATTR_READ_ONLY, &data);

    for(int64_t status = search; status >= 0; status = dos64_find_next(search, &data))
    {
        if(!(data.info.attributes & DOS64_ATTR_DIRECTORY) || !strcmp(data.name, ".") || !strcmp(data.name, ".."))
            continue;

        char (*grown)[768] = realloc(names, (count + 1) * sizeof(*names));

        if(!grown) break;

        names = grown;
        snprintf(names[count++], sizeof(*names), "%s", data.name);
    }

    if(search >= 0) dos64_find_close(search);

    for(size_t i = 0; i < count; i++)
    {
        char below[PATH_BYTES];

        if(copy_join(directory, names[i], below, sizeof(below))) replace_in(below);
    }

    free(names);
}

/** Makes @p path absolute in @p out; ends REPLACE when its drive is not there. */
static void absolute(const char *path, char *out, size_t size)
{
    char cwd[PATH_BYTES];
    int  drive = path[0] && path[1] == ':' ? toupper((unsigned char)path[0]) - 'A' + 1 : 0;

    if(dos64_getcwd(drive, cwd, sizeof(cwd)) < 0)
    {
        printf("Invalid drive specification\n");
        exit(EXIT_DRIVE);
    }

    if(!copy_absolute(path, cwd, out, size))
    {
        printf("Path not found - %s\n", path);
        exit(EXIT_PATH);
    }
}

static bool is_directory(const char *path)
{
    int64_t attributes = dos64_get_attributes(path);

    return attributes >= 0 && (attributes & DOS64_ATTR_DIRECTORY);
}

static void usage(void)
{
    printf("Replaces files.\n\n"
           "REPLACE [drive1:][path1]filename [drive2:][path2] [/A] [/H] [/N] [/P] [/R] [/W]\n"
           "REPLACE [drive1:][path1]filename [drive2:][path2] [/H] [/N] [/P] [/R] [/S]\n"
           "        [/W] [/U]\n\n"
           "  [drive1:][path1]filename Specifies the source file or files.\n"
           "  [drive2:][path2]         Specifies the directory where files are to be\n"
           "                           replaced.\n"
           "  /A                       Adds new files to destination directory. Cannot\n"
           "                           use with /S or /U switches.\n"
           "  /H                       Adds or replaces hidden and system files as well.\n"
           "  /N                       Shows the files that would be added or replaced,\n"
           "                           without changing any.\n"
           "  /P                       Prompts for confirmation before replacing a file or\n"
           "                           adding a source file.\n"
           "  /R                       Replaces read-only files as well as unprotected\n"
           "                           files.\n"
           "  /S                       Replaces files in all subdirectories of the\n"
           "                           destination directory. Cannot use with the /A\n"
           "                           switch.\n"
           "  /W                       Waits for you to insert a disk before beginning.\n"
           "  /U                       Replaces (updates) only files that are older than\n"
           "                           source files. Cannot use with the /A switch.\n");
}

/** Reads one switch, with its slash; false when it is not one. */
static bool parse_switch(const char *text)
{
    if(!text[1] || text[2]) return false;

    switch(toupper((unsigned char)text[1]))
    {
        case 'A':
            add = true;
            break;
        case 'P':
            prompt = true;
            break;
        case 'R':
            read_only = true;
            break;
        case 'S':
            subdirectories = true;
            break;
        case 'U':
            update = true;
            break;
        case 'W':
            wait = true;
            break;
        case 'H':
            hidden = true;
            break;
        case 'N':
            preview = true;
            break;
        default:
            return false;
    }

    return true;
}

int main(int argc, char **argv)
{
    const char *names[2] = {NULL, NULL};
    int         count    = 0;

    for(int i = 1; i < argc; i++)
    {
        char argument[PATH_BYTES];

        snprintf(argument, sizeof(argument), "%s", argv[i]);

        if(!strcmp(argument, "/?"))
        {
            usage();
            return EXIT_OK;
        }

        // Switches may follow a name or each other without blanks: "A:*.*/S/U".
        char *slash = strchr(argument, '/');

        while(slash)
        {
            char *next = strchr(slash + 1, '/');
            char  one[PATH_BYTES];

            snprintf(one, sizeof(one), "%.*s", next ? (int)(next - slash) : (int)strlen(slash), slash);

            if(!parse_switch(one))
            {
                printf("Invalid switch - %s\n", one);
                return EXIT_SYNTAX;
            }

            *slash = '\0';
            slash  = next;
        }

        if(!argument[0]) continue;

        if(count == 2)
        {
            printf("Too many parameters - %s\n", argument);
            return EXIT_SYNTAX;
        }

        names[count++] = strdup(argument);
    }

    if(!count)
    {
        printf("Source path required\n");
        return EXIT_SYNTAX;
    }

    if(add && (subdirectories || update))
    {
        printf("Invalid parameter combination\n");
        return EXIT_SYNTAX;
    }

    buffer = malloc(BUFFER);

    if(!buffer)
    {
        printf("Insufficient memory\n");
        return EXIT_MEMORY;
    }

    // The source: a directory and the files in it that match.
    const char *pattern = copy_name_part(names[0]);
    char        directory[PATH_BYTES], destination[PATH_BYTES];

    // A directory as the source stands for all of its files.
    if(!strpbrk(names[0], "*?") && pattern[0] && is_directory(names[0])) pattern = names[0] + strlen(names[0]);

    snprintf(directory, sizeof(directory), "%.*s", (int)(pattern - names[0]), names[0]);
    snprintf(source_pattern, sizeof(source_pattern), "%s", pattern[0] ? pattern : "*.*");
    absolute(directory[0] ? directory : ".", source_directory, sizeof(source_directory));
    absolute(count == 2 ? names[1] : ".", destination, sizeof(destination));

    if(!is_directory(source_directory))
    {
        printf("Path not found - %s\n", names[0]);
        return EXIT_PATH;
    }

    if(!is_directory(destination))
    {
        printf("Path not found - %s\n", count == 2 ? names[1] : destination);
        return EXIT_PATH;
    }

    if(wait)
    {
        printf("Press any key to continue . . .");
        fflush(stdout);

        if(!(dos64_console_read(0) & 0xFF)) dos64_console_read(0);

        printf("\n");
    }

    char            search_path[PATH_BYTES];
    dos64_find_data data;
    unsigned        attributes = DOS64_ATTR_READ_ONLY | DOS64_ATTR_ARCHIVE;

    if(hidden) attributes |= DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM;

    if(!copy_join(source_directory, source_pattern, search_path, sizeof(search_path)))
    {
        printf("Path not found - %s\n", names[0]);
        return EXIT_PATH;
    }

    int64_t search = dos64_find_first(search_path, attributes, &data);

    for(int64_t status = search; status >= 0; status = dos64_find_next(search, &data))
    {
        if(data.info.attributes & (DOS64_ATTR_DIRECTORY | DOS64_ATTR_VOLUME)) continue;

        source_file *grown = realloc(sources, (source_count + 1) * sizeof(*sources));

        if(!grown)
        {
            printf("Insufficient memory\n");
            return EXIT_MEMORY;
        }

        sources = grown;
        snprintf(sources[source_count].name, sizeof(sources[source_count].name), "%s", data.name);
        snprintf(sources[source_count].short_name, sizeof(sources[source_count].short_name), "%s", data.short_name);
        sources[source_count].info = data.info;
        source_count++;
    }

    if(search >= 0) dos64_find_close(search);

    if(!source_count)
    {
        printf("No files found - %s\n", names[0]);
        return EXIT_NOT_FOUND;
    }

    replace_in(destination);
    finish(EXIT_OK);
}