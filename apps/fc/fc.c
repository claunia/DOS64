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
 * @file fc.c
 * @brief FC: compares two files, or two sets of files, and shows how they differ.
 *
 * MS-DOS FC's switches, output and resynchronisation (lib/text): text files line by line (/A, /C, /L, /LBn, /N, /T,
 * /W, /nnnn), binary files byte by byte (/B), which .EXE, .COM, .SYS, .OBJ, .LIB and .BIN files are by default.
 * DR-DOS FC adds /Gn, the same as /nnnn, /Mn, the most differences a binary comparison shows, and @list, a file
 * with the names of the files to compare. Wildcards in the first name compare each file it matches; in the second
 * they make the name from the first, as COPY does, and a directory takes the same name. Exit codes: 0 when the files
 * are the same, 1 when they differ, 2 after an error.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#include <shell/listing.h>
#include <shell/select.h>
#include <text/diff.h>

#define PATH_BYTES 1024
#define CHUNK      65536

#define EXIT_SAME      0
#define EXIT_DIFFERENT 1
#define EXIT_ERROR     2

static fc_options    options;
static bool          binary, text_mode;
static unsigned long max_mismatches;  // 0: no limit, as MS-DOS's.
static int           status = EXIT_SAME;

static long read_handle(void *context, void *buffer, size_t bytes)
{
    int64_t got = dos64_read(*(int64_t *)context, buffer, bytes);

    return got < 0 ? -1 : (long)got;
}

static void problem(const char *format, const char *argument)
{
    fflush(stdout);
    fputs("FC: ", stderr);
    fprintf(stderr, format, argument);
    fputc('\n', stderr);
    status = EXIT_ERROR;
}

/**
 * A file's name as FC shows it, in capitals, as MS-DOS's shows names; a name the code page does not spell by its alias,
 * which can be typed back.
 */
static void show_name(const char *path, char *out, size_t size)
{
    shell_list_path(path, out, size);

    for(char *p = out; *p; p++) *p = (char)toupper((unsigned char)*p);
}

static bool binary_by_extension(const char *path)
{
    static const char *const extensions[] = {"EXE", "COM", "SYS", "OBJ", "LIB", "BIN"};
    const char              *dot          = strrchr(path, '.');

    if(!dot || strpbrk(dot, "\\/:")) return false;

    for(size_t i = 0; i < sizeof(extensions) / sizeof(extensions[0]); i++)
    {
        size_t k = 0;

        while(k < 3 && toupper((unsigned char)dot[1 + k]) == extensions[i][k]) k++;

        if(k == 3 && !dot[4]) return true;
    }

    return false;
}

static void compare_binary(int64_t a, int64_t b, const char *name_a, const char *name_b)
{
    unsigned char *buffer_a = malloc(CHUNK), *buffer_b = malloc(CHUNK);
    uint64_t       offset     = 0;
    unsigned long  mismatches = 0;
    bool           stopped    = false;

    if(!buffer_a || !buffer_b)
    {
        free(buffer_a);
        free(buffer_b);
        problem("%s", "Insufficient memory");
        return;
    }

    for(;;)
    {
        int64_t got_a = dos64_read(a, buffer_a, CHUNK), got_b = dos64_read(b, buffer_b, CHUNK);

        if(got_a < 0 || got_b < 0)
        {
            problem("Error reading %s", got_a < 0 ? name_a : name_b);
            break;
        }

        int64_t common = got_a < got_b ? got_a : got_b;

        for(int64_t i = 0; i < common && !stopped; i++)
        {
            if(buffer_a[i] == buffer_b[i]) continue;

            char line[48];

            fc_binary_line(offset + (uint64_t)i, buffer_a[i], buffer_b[i], line, sizeof(line));
            fputs(line, stdout);

            if(++mismatches == max_mismatches) stopped = true;
        }

        if(stopped)
        {
            printf("FC: comparison stopped after %lu mismatches\n", mismatches);
            break;
        }

        offset += (uint64_t)common;

        // One file goes on after the other ends: it is the longer one.
        if(got_a != got_b)
        {
            printf("FC: %s longer than %s\n", got_a > got_b ? name_a : name_b, got_a > got_b ? name_b : name_a);
            mismatches++;
            break;
        }

        if(!got_a) break;
    }

    if(!mismatches && status != EXIT_ERROR) printf("FC: no differences encountered\n");

    putchar('\n');

    if(mismatches && status == EXIT_SAME) status = EXIT_DIFFERENT;

    free(buffer_a);
    free(buffer_b);
}

typedef struct
{
    const fc_text *a, *b;
    const char    *name_a, *name_b;
} hunk_context;

static void write_out(void *context, const char *text, size_t length)
{
    (void)context;
    fwrite(text, 1, length, stdout);
}

static void on_hunk(void *context, const fc_hunk *hunk)
{
    hunk_context *c = context;

    fc_write_hunk(hunk, c->a, c->b, c->name_a, c->name_b, &options, write_out, NULL);
}

static void compare_text(int64_t a, int64_t b, const char *name_a, const char *name_b)
{
    text_file file_a, file_b;
    fc_text   text_a, text_b;

    if(!text_file_read(&file_a, read_handle, &a, true))
    {
        problem("Cannot read %s, or there is not enough memory", name_a);
        return;
    }

    if(!text_file_read(&file_b, read_handle, &b, true))
    {
        text_file_free(&file_a);
        problem("Cannot read %s, or there is not enough memory", name_b);
        return;
    }

    if(!fc_prepare(&text_a, file_a.lines, file_a.count, &options))
        problem("%s", "Insufficient memory");
    else if(!fc_prepare(&text_b, file_b.lines, file_b.count, &options))
    {
        fc_text_free(&text_a);
        problem("%s", "Insufficient memory");
    }
    else
    {
        hunk_context context = {&text_a, &text_b, name_a, name_b};

        switch(fc_compare_text(&text_a, &text_b, &options, on_hunk, &context))
        {
            case FC_SAME:
                printf("FC: no differences encountered\n\n");
                break;
            case FC_RESYNC_FAILED:
                printf("Resync failed.  Files are too different.\n");
                // Fall through: they differ.
            case FC_DIFFERENT:
                if(status == EXIT_SAME) status = EXIT_DIFFERENT;
                break;
        }

        fc_text_free(&text_a);
        fc_text_free(&text_b);
    }

    text_file_free(&file_a);
    text_file_free(&file_b);
}

/** Compares the files @p path_a and @p path_b. */
static void compare(const char *path_a, const char *path_b)
{
    char    name_a[PATH_BYTES], name_b[PATH_BYTES];
    int64_t a = dos64_open(path_a, DOS64_OPEN_READ, 0);

    show_name(path_a, name_a, sizeof(name_a));
    show_name(path_b, name_b, sizeof(name_b));

    if(a < 0)
    {
        problem("cannot open %s - No such file or directory", name_a);
        return;
    }

    int64_t b = dos64_open(path_b, DOS64_OPEN_READ, 0);

    if(b < 0)
    {
        dos64_close(a);
        problem("cannot open %s - No such file or directory", name_b);
        return;
    }

    printf("Comparing files %s and %s\n", name_a, name_b);

    if(binary || (!text_mode && binary_by_extension(path_a)))
        compare_binary(a, b, name_a, name_b);
    else
        compare_text(a, b, name_a, name_b);

    dos64_close(a);
    dos64_close(b);
}

static bool has_wildcards(const char *name) { return strpbrk(name, "*?") != NULL; }

/** Where the directory part of @p path ends: after its last separator or its drive's colon. */
static size_t directory_length(const char *path)
{
    size_t end = 0;

    for(size_t i = 0; path[i]; i++)
        if(path[i] == '\\' || path[i] == '/' || path[i] == ':') end = i + 1;

    return end;
}

static bool is_directory(const char *path)
{
    size_t length = strlen(path);

    if(!length || path[length - 1] == '\\' || path[length - 1] == '/' || path[length - 1] == ':') return true;

    int64_t attributes = dos64_get_attributes(path);

    return attributes >= 0 && (attributes & DOS64_ATTR_DIRECTORY);
}

/** Compares the file @p path_a, named @p name in its directory, with what the second name makes of it. */
static void compare_with(const char *path_a, const char *name, const char *second)
{
    char path_b[PATH_BYTES];

    if(is_directory(second))
    {
        size_t length = strlen(second);
        bool   ends   = !length || strchr("\\/:", second[length - 1]);

        snprintf(path_b, sizeof(path_b), "%s%s%s", second, ends ? "" : "\\", name);
    }
    else if(has_wildcards(second + directory_length(second)))
    {
        size_t directory = directory_length(second);
        char   target[PATH_BYTES];

        if(!shell_wildcard_target(second + directory, name, target, sizeof(target)))
        {
            problem("Name too long - %s", name);
            return;
        }

        snprintf(path_b, sizeof(path_b), "%.*s%s", (int)directory, second, target);
    }
    else
        snprintf(path_b, sizeof(path_b), "%s", second);

    compare(path_a, path_b);
}

/** Compares each file @p first stands for (wildcards, or a directory's files) with the second name's. */
static void compare_names(const char *first, const char *second)
{
    char pattern[PATH_BYTES];

    if(!has_wildcards(first) && !is_directory(first))
    {
        compare_with(first, first + directory_length(first), second);
        return;
    }

    // A directory stands for all its files.
    if(is_directory(first) && !has_wildcards(first))
    {
        size_t length = strlen(first);
        bool   ends   = !length || strchr("\\/:", first[length - 1]);

        snprintf(pattern, sizeof(pattern), "%s%s*.*", first, ends ? "" : "\\");
    }
    else
        snprintf(pattern, sizeof(pattern), "%s", first);

    size_t          directory = directory_length(pattern);
    dos64_find_data data;
    int64_t         search = dos64_find_first(pattern, 0, &data);
    char          **names  = NULL;
    size_t          count  = 0;

    if(search >= 0)
    {
        do
        {
            if(data.info.attributes & (DOS64_ATTR_DIRECTORY | DOS64_ATTR_VOLUME)) continue;

            char **more = realloc(names, (count + 1) * sizeof(char *));

            if(!more) break;

            names          = more;
            names[count++] = strdup(data.name);
        } while(dos64_find_next(search, &data) >= 0);

        dos64_find_close(search);
    }

    if(!count) problem("cannot open %s - No such file or directory", first);

    for(size_t i = 0; i < count; i++)
    {
        if(names[i])
        {
            char path_a[PATH_BYTES];

            snprintf(path_a, sizeof(path_a), "%.*s%s", (int)directory, pattern, names[i]);
            compare_with(path_a, names[i], second);
        }

        free(names[i]);
    }

    free(names);
}

/** DR-DOS's @list: compares each file named in the list with the second name's. */
static void compare_list(const char *list, const char *second)
{
    int64_t handle = dos64_open(list, DOS64_OPEN_READ, 0);

    if(handle < 0)
    {
        problem("cannot open %s - No such file or directory", list);
        return;
    }

    text_reader reader;
    text_line   line;

    text_reader_init(&reader, read_handle, &handle, true);

    while(text_reader_next(&reader, &line))
    {
        char name[PATH_BYTES];

        while(line.length && (*line.text == ' ' || *line.text == '\t'))
        {
            line.text++;
            line.length--;
        }

        while(line.length && (line.text[line.length - 1] == ' ' || line.text[line.length - 1] == '\t')) line.length--;

        if(!line.length || line.length >= sizeof(name)) continue;

        memcpy(name, line.text, line.length);
        name[line.length] = '\0';
        compare_names(name, second);
    }

    text_reader_free(&reader);
    dos64_close(handle);
}

static void help(void)
{
    printf("Shows where two files, or two sets of files, differ: text files line by line,\n"
           "other files byte by byte.\n\n"
           "FC [/A] [/C] [/L] [/LBn] [/N] [/T] [/W] [/nnnn] [drive1:][path1]filename1\n"
           "   [drive2:][path2]filename2\n"
           "FC /B [/Mn] [drive1:][path1]filename1 [drive2:][path2]filename2\n\n"
           "  /A     Shows only the first and last line of each set of differences.\n"
           "  /B     Compares the files byte by byte.\n"
           "  /C     Ignores the case of letters.\n"
           "  /L     Compares the files as text.\n"
           "  /LBn   The most lines a set of differences may have (100 by default).\n"
           "  /N     Shows line numbers in a text comparison.\n"
           "  /T     Does not expand tabs to blanks.\n"
           "  /W     Compares runs of blanks and tabs as one blank.\n"
           "  /nnnn  How many lines must match again after a difference (2 by default).\n"
           "  /Gn    The same as /nnnn.\n"
           "  /Mn    Stops a binary comparison after n differences; /M0 shows them all.\n\n"
           "Wildcards compare sets of files; @list in place of filename1 compares the files\n"
           "named in a list.\n");
}

/** Reads a switch; false when it is not one. */
static bool parse_switch(const char *a)
{
    const char   *rest   = a + 1;
    char          letter = (char)toupper((unsigned char)*rest);
    char         *end;
    unsigned long n;

    if(isdigit((unsigned char)*rest))
    {
        n = strtoul(rest, &end, 10);

        if(*end || !n) return false;

        options.resync = (unsigned)n;
        return true;
    }

    if(letter == 'L' && toupper((unsigned char)rest[1]) == 'B')
    {
        n = strtoul(rest + 2, &end, 10);

        if(!isdigit((unsigned char)rest[2]) || *end || !n) return false;

        options.buffer = (unsigned)n;
        return true;
    }

    if(letter == 'G' || letter == 'M')
    {
        const char *digits = rest[1] == ':' ? rest + 2 : rest + 1;

        // /M alone is /M0, as with FreeDOS's.
        n = *digits ? strtoul(digits, &end, 10) : 0;

        if(*digits && (!isdigit((unsigned char)*digits) || *end)) return false;

        if(letter == 'G')
        {
            if(!n) return false;

            options.resync = (unsigned)n;
        }
        else
            max_mismatches = n;

        return true;
    }

    if(rest[1]) return false;

    switch(letter)
    {
        case 'A':
            options.abbreviate = true;
            return true;
        case 'B':
            binary = true;
            return true;
        case 'C':
            options.ignore_case = true;
            return true;
        case 'L':
            text_mode = true;
            return true;
        case 'N':
            options.numbers = true;
            return true;
        case 'T':
            options.keep_tabs = true;
            return true;
        case 'W':
            options.white = true;
            return true;
        default:
            return false;
    }
}

int main(int argc, char **argv)
{
    const char *names[2];
    int         count = 0;

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(!strcmp(a, "/?") || !strcmp(a, "/H") || !strcmp(a, "/h"))
        {
            help();
            return EXIT_SAME;
        }

        if(a[0] == '/')
        {
            if(!parse_switch(a))
            {
                problem("Invalid switch - %s", a);
                return EXIT_ERROR;
            }

            continue;
        }

        if(count == 2)
        {
            problem("Too many file specifications - %s", a);
            return EXIT_ERROR;
        }

        names[count++] = a;
    }

    if(count < 2)
    {
        problem("%s", "Insufficient number of file specifications");
        return EXIT_ERROR;
    }

    if(binary && text_mode)
    {
        problem("%s", "Incompatible switches");
        return EXIT_ERROR;
    }

    // Text that is not UTF-8 is in the active code page, which CHCP may have changed since CONFIG.SYS.
    int64_t active = dos64_syscall(DOS64_SYS_NLS_GET_CODEPAGE, 0, 0, 0, 0, 0, 0);

    options.codepage = nls_codepage_find(active > 0 ? (uint16_t)active : 437);

    if(names[0][0] == '@')
        compare_list(names[0] + 1, names[1]);
    else
        compare_names(names[0], names[1]);

    fflush(stdout);

    return status;
}