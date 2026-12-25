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
 * @file find.c
 * @brief FIND: shows the lines of files, or of its input, that have a string in them.
 *
 * MS-DOS FIND's switches (/V, /C, /N and /I) and output, with DR-DOS FIND's /F (only the names of the files) and /S
 * (subdirectories too); /U, DR-DOS's case-sensitive search, is FIND's default, and /B, DR-DOS's headings, is how FIND
 * always shows files. Unlike MS-DOS's, the names may have wildcards. Exit codes: 0 when a line was found, 1 when none
 * was, 2 after an error.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <shell/listing.h>

#include <text/find.h>

#define PATH_BYTES 1024

static find_options        options;
static const nls_codepage *codepage;
static bool                found_any, failed;

static long read_handle(void *context, void *buffer, size_t bytes)
{
    int64_t got = dos64_read(*(int64_t *)context, buffer, bytes);

    return got < 0 ? -1 : (long)got;
}

/** A file's name as FIND shows it: a name the code page does not spell by its alias, which can be typed back. */
static const char *shown(const char *name, char *out, size_t size) { return shell_list_path(name, out, size); }

static void error(const char *message, const char *name)
{
    char listed[PATH_BYTES];

    fflush(stdout);

    if(name)
        fprintf(stderr, "FIND: %s - %s\n", message, shown(name, listed, sizeof(listed)));
    else
        fprintf(stderr, "FIND: %s\n", message);

    failed = true;
}

/** Shows the heading of a file: its name in capitals, as MS-DOS's FIND shows it. */
static void heading(const char *name)
{
    fputs("\n---------- ", stdout);

    for(const char *p = name; *p; p++) putchar(toupper((unsigned char)*p));
}

/** Searches what @p handle reads; @p name is the file's, or NULL for standard input. */
static void search(int64_t handle, const char *name)
{
    text_reader   reader;
    text_line     line;
    unsigned long count = 0;
    bool          show  = !options.count && !options.names_only;
    char          listed[PATH_BYTES];

    // The name as it was given or found, a name the code page does not spell by its alias.
    if(name) name = shown(name, listed, sizeof(listed));

    if(name && show)
    {
        heading(name);
        putchar('\n');
    }

    text_reader_init(&reader, read_handle, &handle, true);

    while(text_reader_next(&reader, &line))
    {
        if(find_in_line(&line, options.string, options.length, options.ignore_case, codepage) == options.invert)
            continue;

        count++;

        if(!show) continue;

        if(options.numbers) printf("[%lu]", reader.number);

        fwrite(line.text, 1, line.length, stdout);
        putchar('\n');
    }

    if(reader.failed) error(name ? "Read error" : "Read error in standard input", name);

    text_reader_free(&reader);

    if(count) found_any = true;

    if(options.names_only)
    {
        if(count && name) printf("%s\n", name);
    }
    else if(options.count)
    {
        if(name)
        {
            heading(name);
            printf(": %lu\n", count);
        }
        else
            printf("%lu\n", count);
    }
}

static void search_file(const char *path)
{
    int64_t handle = dos64_open(path, DOS64_OPEN_READ, 0);

    if(handle < 0)
    {
        error(handle == -DOS64_E_ACCESS_DENIED ? "Access denied" : "File not found", path);
        return;
    }

    search(handle, path);
    dos64_close(handle);
}

static bool has_wildcards(const char *name) { return strpbrk(name, "*?") != NULL; }

/** Searches the files @p pattern matches in @p directory, then with /S its subdirectories; returns how many. */
static unsigned long search_matches(const char *directory, const char *pattern, int depth)
{
    char            path[PATH_BYTES];
    dos64_find_data data;
    unsigned long   count = 0;

    snprintf(path, sizeof(path), "%s%s", directory, pattern);

    int64_t search_handle = dos64_find_first(path, 0, &data);

    if(search_handle >= 0)
    {
        do
        {
            if(data.info.attributes & (DOS64_ATTR_DIRECTORY | DOS64_ATTR_VOLUME)) continue;

            snprintf(path, sizeof(path), "%s%s", directory, data.name);
            search_file(path);
            count++;
        } while(dos64_find_next(search_handle, &data) >= 0);

        dos64_find_close(search_handle);
    }

    if(!options.subdirs || depth >= 64) return count;

    // The subdirectories' names are gathered first, as searching them would disturb this search.
    char **names = NULL;
    size_t total = 0;

    snprintf(path, sizeof(path), "%s*", directory);
    search_handle = dos64_find_first(path, DOS64_ATTR_DIRECTORY, &data);

    if(search_handle >= 0)
    {
        do
        {
            if(!(data.info.attributes & DOS64_ATTR_DIRECTORY) || !strcmp(data.name, ".") || !strcmp(data.name, ".."))
                continue;

            char **more = realloc(names, (total + 1) * sizeof(char *));

            if(!more) break;

            names          = more;
            names[total++] = strdup(data.name);
        } while(dos64_find_next(search_handle, &data) >= 0);

        dos64_find_close(search_handle);
    }

    for(size_t i = 0; i < total; i++)
    {
        if(names[i])
        {
            snprintf(path, sizeof(path), "%s%s\\", directory, names[i]);
            count += search_matches(path, pattern, depth + 1);
        }

        free(names[i]);
    }

    free(names);

    return count;
}

/** Searches the files a name on the command line gives. */
static void search_name(const char *name)
{
    if(!has_wildcards(name) && !options.subdirs)
    {
        search_file(name);
        return;
    }

    // The directory part, up to the last separator or the drive's colon, is kept for each match.
    const char *end = name;

    for(const char *p = name; *p; p++)
        if(*p == '\\' || *p == '/' || *p == ':') end = p + 1;

    char directory[PATH_BYTES];

    snprintf(directory, sizeof(directory), "%.*s", (int)(end - name), name);

    if(!search_matches(directory, end, 0)) error("File not found", name);
}

static void help(void)
{
    printf("Shows the lines of files, or of its input, that have a string, how many there\n"
           "are, or the names of the files that have it.\n\n"
           "FIND [/V] [/C] [/N] [/I] [/F] [/S] \"string\" [[drive:][path]filename[ ...]]\n\n"
           "  /V        Shows the lines that do not have the string.\n"
           "  /C        Shows only how many lines have the string.\n"
           "  /N        Shows the number of each line before it.\n"
           "  /I        Ignores the case of letters.\n"
           "  /U        Tells capital and small letters apart, as FIND does by default.\n"
           "  /F        Shows only the names of the files that have the string.\n"
           "  /S        Searches the matching files of the subdirectories too.\n"
           "  \"string\"  The text to find, in double quotes; a quotation mark in it is\n"
           "            written twice.\n"
           "  filename  A file or files to search; wildcards are allowed.\n\n"
           "Without a file name, FIND searches what is typed or piped to it.\n");
}

int main(void)
{
    dos64_pib *pib = dos64_get_pib();

    switch(find_parse(pib && pib->command_line ? pib->command_line : "", &options))
    {
        case FIND_INVALID_SWITCH:
            error("Invalid switch", options.bad_switch);
            return 2;
        case FIND_FORMAT:
            error("Parameter format not correct", NULL);
            return 2;
        case FIND_MISSING:
            error("Required parameter missing", NULL);
            return 2;
        case FIND_NO_MEMORY:
            error("Insufficient memory", NULL);
            return 2;
    }

    if(options.help)
    {
        help();
        return 0;
    }

    // Text that is not UTF-8 is in the active code page, which CHCP may have changed since CONFIG.SYS.
    int64_t active = dos64_syscall(DOS64_SYS_NLS_GET_CODEPAGE, 0, 0, 0, 0, 0, 0);

    codepage = nls_codepage_find(active > 0 ? (uint16_t)active : 437);

    if(!options.file_count)
        search(0, NULL);
    else
        for(size_t i = 0; i < options.file_count; i++) search_name(options.files[i]);

    fflush(stdout);
    find_options_free(&options);

    return failed ? 2 : found_any ? 0 : 1;
}