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
 * @file functions.c
 * @brief COMMAND.COM's variable functions: %@name[arguments].
 *
 * The functions that ask the system, about files, drives, memory, the screen and the shell, are here; lib/shell works
 * out the others. Each gets its arguments already expanded. A function that fails says why on standard error and
 * gives nothing. @SELECT comes with its command.
 */

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <ioctl.h>
#include <shell/functions.h>
#include <shell/select.h>

#include "command.h"

#define MAX_ARGUMENTS 16
#define MAX_FILES     16

typedef bool (*function_body)(char **argv, int argc, char *out, size_t size);

/** Splits @p text at commas outside quotes, in place. Blanks around each argument go. */
static int split_commas(char *text, char **argv, int max)
{
    int  argc  = 0;
    char quote = 0;

    argv[argc++] = text;

    for(char *p = text; *p; p++)
    {
        if(quote)
        {
            if(*p == quote) quote = 0;
        }
        else if(*p == '"' || *p == '`')
            quote = *p;
        else if(*p == ',' && argc < max)
        {
            *p           = '\0';
            argv[argc++] = p + 1;
        }
    }

    for(int i = 0; i < argc; i++)
    {
        while(*argv[i] == ' ' || *argv[i] == '\t') argv[i]++;

        size_t length = strlen(argv[i]);

        while(length && (argv[i][length - 1] == ' ' || argv[i][length - 1] == '\t')) argv[i][--length] = '\0';
    }

    return argc;
}

/** @p text without the double quotes around it, in place. */
static char *unquote(char *text)
{
    size_t length = strlen(text);

    if(length >= 2 && text[0] == '"' && text[length - 1] == '"')
    {
        text[length - 1] = '\0';
        return text + 1;
    }

    return text;
}

static bool put(char *out, size_t size, const char *format, ...) __attribute__((format(printf, 3, 4)));

static bool put(char *out, size_t size, const char *format, ...)
{
    va_list arguments;

    va_start(arguments, format);
    vsnprintf(out, size, format, arguments);
    va_end(arguments);

    return true;
}

/** Reads the attribute letters of @FILES and its like (nrhsad, - before one that must be clear). */
static bool attributes_of(const char *text, file_selection *selection)
{
    char   spec[32];
    size_t n      = 0;
    bool   normal = false, minus = false;

    for(const char *p = text; *p && n + 2 < sizeof(spec); p++)
    {
        if(tolower((unsigned char)*p) == 'n')
        {
            normal = !minus;
            minus  = false;
            continue;
        }

        minus     = *p == '-';
        spec[n++] = *p;
    }

    spec[n] = '\0';

    if(!shell_attribute_select(spec, &selection->attributes)) return false;

    // N: none of the attributes.
    if(normal)
        selection->attributes.clear |=
            SHELL_ATTR_READ_ONLY | SHELL_ATTR_HIDDEN | SHELL_ATTR_SYSTEM | SHELL_ATTR_DIRECTORY | SHELL_ATTR_ARCHIVE;

    selection->selected = true;

    return true;
}

/** b, k, K, m or M: bytes, kibibytes, thousands, mebibytes or millions. */
static unsigned long long in_units(unsigned long long bytes, const char *unit)
{
    switch(*unit)
    {
        case 'k':
            return bytes / 1024;
        case 'K':
            return bytes / 1000;
        case 'm':
            return bytes / (1024 * 1024);
        case 'M':
            return bytes / 1000000;
        default:
            return bytes;
    }
}

static const dos64_time *time_field(const dos64_file_info *info, const char *which)
{
    switch(tolower((unsigned char)*which))
    {
        case 'a':
            return &info->accessed;
        case 'c':
            return &info->created;
        default:
            return &info->modified;
    }
}

static void file_date(const dos64_time *t, int format, char *out, size_t size)
{
    switch(format)
    {
        case 2:
            snprintf(out, size, "%02u/%02u/%02u", t->day, t->month, t->year % 100);
            break;
        case 3:
            snprintf(out, size, "%02u/%02u/%02u", t->year % 100, t->month, t->day);
            break;
        case 4:
            snprintf(out, size, "%04u-%02u-%02u", t->year, t->month, t->day);
            break;
        case 1:
            snprintf(out, size, "%02u/%02u/%02u", t->month, t->day, t->year % 100);
            break;
        default:
            format_date(t->year, t->month, t->day, false, false, out, size);
            break;
    }
}

// ----- Files

typedef struct
{
    char             **names;
    size_t             count, capacity;
    unsigned long long bytes, allocated;
    uint32_t           cluster;
} gathered;

static bool gather(void *context, const char *path, const dos64_find_data *data)
{
    gathered *g = context;

    if(g->count == g->capacity)
    {
        size_t capacity = g->capacity ? g->capacity * 2 : 32;
        char **grown    = realloc(g->names, capacity * sizeof(*grown));

        if(!grown) return false;

        g->names    = grown;
        g->capacity = capacity;
    }

    if(!(g->names[g->count] = strdup(path))) return false;

    g->count++;
    g->bytes += data->info.size;
    g->allocated += g->cluster ? (data->info.size + g->cluster - 1) / g->cluster * g->cluster : data->info.size;

    return true;
}

static void gathered_free(gathered *g)
{
    for(size_t i = 0; i < g->count; i++) free(g->names[i]);

    free(g->names);
    *g = (gathered){0};
}

/** What @p spec matches, with the attributes asked for or else neither hidden, system nor directories. */
static bool gather_files(const char *spec, const char *attributes, gathered *g)
{
    file_selection selection = {0};

    if(attributes && *attributes && !attributes_of(attributes, &selection)) return false;

    files_each(spec, &selection, gather, g);

    return true;
}

static bool fn_files(char **argv, int argc, char *out, size_t size)
{
    gathered g = {0};

    if(!gather_files(unquote(argv[0]), argc > 1 ? argv[1] : NULL, &g)) return false;

    put(out, size, "%zu", g.count);
    gathered_free(&g);

    return true;
}

static bool fn_filesize(char **argv, int argc, char *out, size_t size)
{
    gathered         g = {0};
    dos64_drive_info info;
    const char      *spec = unquote(argv[0]);
    int drive = isalpha((unsigned char)spec[0]) && spec[1] == ':' ? toupper((unsigned char)spec[0]) - 'A' + 1 : 0;

    if(argc > 2 && dos64_get_drive_info(drive, &info) >= 0) g.cluster = info.cluster_size;

    if(!gather_files(spec, NULL, &g)) return false;

    if(!g.count)
        put(out, size, "-1");
    else
        put(out, size, "%llu", in_units(argc > 2 ? g.allocated : g.bytes, argc > 1 ? argv[1] : "b"));

    gathered_free(&g);
    return true;
}

static bool fn_expand(char **argv, int argc, char *out, size_t size)
{
    gathered g    = {0};
    size_t   used = 0;

    if(!gather_files(unquote(argv[0]), argc > 1 ? argv[1] : NULL, &g)) return false;

    out[0] = '\0';

    for(size_t i = 0; i < g.count; i++)
    {
        const char *slash = strrchr(g.names[i], '\\');
        const char *name  = slash ? slash + 1 : g.names[i];
        int         n     = snprintf(out + used, size - used, "%s%s", i ? " " : "", name);

        if(n < 0 || used + (size_t)n >= size) break;

        used += (size_t)n;
    }

    gathered_free(&g);
    return true;
}

static gathered search;

static bool next_found(char *out, size_t size)
{
    if(!search.count)
    {
        out[0] = '\0';
        return true;
    }

    const char *slash = strrchr(search.names[0], '\\');

    put(out, size, "%s", slash ? slash + 1 : search.names[0]);
    free(search.names[0]);
    memmove(search.names, search.names + 1, sizeof(char *) * (search.count - 1));
    search.count--;

    return true;
}

static bool fn_findfirst(char **argv, int argc, char *out, size_t size)
{
    gathered_free(&search);

    return gather_files(unquote(argv[0]), argc > 1 ? argv[1] : NULL, &search) && next_found(out, size);
}

static bool fn_findnext(char **argv, int argc, char *out, size_t size)
{
    (void)argv;
    (void)argc;

    return next_found(out, size);
}

static bool fn_findclose(char **argv, int argc, char *out, size_t size)
{
    (void)argv;
    (void)argc;

    gathered_free(&search);
    return put(out, size, "0");
}

static bool fn_attrib(char **argv, int argc, char *out, size_t size)
{
    int64_t attributes = dos64_get_attributes(unquote(argv[0]));

    if(attributes < 0) return put(out, size, "0");

    if(argc < 2 || !argv[1][0])
        return put(out, size, "%c%c%c%c%c", attributes & DOS64_ATTR_READ_ONLY ? 'R' : '_',
                   attributes & DOS64_ATTR_HIDDEN ? 'H' : '_', attributes & DOS64_ATTR_SYSTEM ? 'S' : '_',
                   attributes & DOS64_ATTR_ARCHIVE ? 'A' : '_', attributes & DOS64_ATTR_DIRECTORY ? 'D' : '_');

    file_selection selection = {0};

    if(!attributes_of(argv[1], &selection)) return false;

    bool partial = argc > 2 && tolower((unsigned char)argv[2][0]) == 'p';
    bool match   = shell_attributes_match(&selection.attributes, (uint8_t)attributes);

    // Without p, the attributes must be exactly those named.
    if(match && !partial && (attributes & ~selection.attributes.set & 0x37)) match = false;

    if(partial && !match) match = (attributes & selection.attributes.set) && !(attributes & selection.attributes.clear);

    return put(out, size, "%d", match);
}

static bool fn_filedate(char **argv, int argc, char *out, size_t size)
{
    dos64_file_info info;

    if(dos64_get_info(unquote(argv[0]), &info) < 0) return put(out, size, "%s", "");

    file_date(time_field(&info, argc > 1 ? argv[1] : "w"), argc > 2 ? atoi(argv[2]) : 0, out, size);
    return true;
}

static bool fn_filetime(char **argv, int argc, char *out, size_t size)
{
    dos64_file_info   info;
    const dos64_time *t;

    if(dos64_get_info(unquote(argv[0]), &info) < 0) return put(out, size, "%s", "");

    t = time_field(&info, argc > 1 ? argv[1] : "w");

    if(argc > 2 && tolower((unsigned char)argv[2][0]) == 's')
        return put(out, size, "%02u:%02u:%02u", t->hour, t->minute, t->second);

    return put(out, size, "%02u:%02u", t->hour, t->minute);
}

static bool fn_fileage(char **argv, int argc, char *out, size_t size)
{
    dos64_file_info   info;
    const dos64_time *t;

    if(dos64_get_info(unquote(argv[0]), &info) < 0) return put(out, size, "-1");

    t = time_field(&info, argc > 1 ? argv[1] : "w");

    // The date and time packed as FAT keeps them, as @MAKEAGE gives them.
    return put(out, size, "%llu",
               (unsigned long long)(t->year - 1980) << 25 | (unsigned long long)t->month << 21 |
                   (unsigned long long)t->day << 16 | (unsigned long long)t->hour << 11 |
                   (unsigned long long)t->minute << 5 | (unsigned long long)(t->second / 2));
}

static bool fn_crc32(char **argv, int argc, char *out, size_t size)
{
    (void)argc;

    int fd = dos64_open(unquote(argv[0]), DOS64_OPEN_READ, 0);

    if(fd < 0) return put(out, size, "-1");

    uint32_t      crc = 0xFFFFFFFF;
    unsigned char buffer[4096];
    int64_t       got;

    while((got = dos64_read(fd, buffer, sizeof(buffer))) > 0)
        for(int64_t i = 0; i < got; i++)
        {
            crc ^= buffer[i];

            for(int bit = 0; bit < 8; bit++) crc = crc & 1 ? (crc >> 1) ^ 0xEDB88320 : crc >> 1;
        }

    dos64_close(fd);
    return put(out, size, "%08X", crc ^ 0xFFFFFFFF);
}

/** Line @p n of a file, from 0, or the number of the last line with @p count. */
static bool file_lines(const char *path, long n, bool count, char *out, size_t size)
{
    FILE *file = !dos64_stricmp(path, "CON") ? stdin : fopen(path, "r");
    char  line[LINE_MAX_BYTES];
    long  at = 0;

    if(!file) return put(out, size, count ? "-1" : "**EOF**");

    while(fgets(line, sizeof(line), file))
    {
        if(!count && at == n)
        {
            line[strcspn(line, "\r\n")] = '\0';
            line_to_utf8(line, sizeof(line));
            put(out, size, "%s", line);

            if(file != stdin) fclose(file);

            return true;
        }

        at++;
    }

    if(file != stdin) fclose(file);

    return count ? put(out, size, "%ld", at - 1) : put(out, size, "**EOF**");
}

static bool fn_line(char **argv, int argc, char *out, size_t size)
{
    if(argc < 2) return false;

    return file_lines(unquote(argv[0]), atol(argv[1]), false, out, size);
}

static bool fn_lines(char **argv, int argc, char *out, size_t size)
{
    (void)argc;

    return file_lines(unquote(argv[0]), 0, true, out, size);
}

static int compare_lines(const void *a, const void *b)
{ return dos64_stricmp(*(const char *const *)a, *(const char *const *)b); }

/** @SELECT[file,top,left,bottom,right,title[,1]]: the line picked in a window of the file's lines, sorted with 1. */
static bool fn_select(char **argv, int argc, char *out, size_t size)
{
    if(argc < 6) return false;

    const char *path = unquote(argv[0]);
    FILE       *file = !dos64_stricmp(path, "CON") ? stdin : fopen(path, "r");

    if(!file) return false;

    char   line[LINE_MAX_BYTES];
    char **lines = NULL;
    size_t count = 0, capacity = 0;

    while(fgets(line, sizeof(line), file))
    {
        line[strcspn(line, "\r\n")] = '\0';
        line_to_utf8(line, sizeof(line));

        if(count == capacity)
        {
            capacity      = capacity ? capacity * 2 : 64;
            char **bigger = realloc(lines, capacity * sizeof(*lines));

            if(!bigger) break;

            lines = bigger;
        }

        lines[count] = strdup(line);

        if(lines[count]) count++;
    }

    if(file != stdin) fclose(file);

    if(argc > 6 && atoi(argv[6]) == 1 && count) qsort(lines, count, sizeof(*lines), compare_lines);

    // The edges are the frame's, kept on the screen.
    unsigned columns, rows;
    long     top = atol(argv[1]), left = atol(argv[2]), bottom = atol(argv[3]), right = atol(argv[4]);

    screen_size(&columns, &rows);

    if(top < 0) top = 0;
    if(left < 0) left = 0;
    if(bottom >= (long)rows) bottom = (long)rows - 1;
    if(right >= (long)columns) right = (long)columns - 1;
    if(bottom < top + 2) bottom = top + 2;
    if(right < left + 3) right = left + 3;

    popup w;
    long  chosen = -1;

    out[0] = '\0';

    if(count && popup_open(&w, unquote(argv[5]), (unsigned)top + 1, (unsigned)left + 1, (unsigned)(bottom - top - 1),
                           (unsigned)(right - left - 1), 0x1F))
    {
        chosen = popup_choose(&w, (const char *const *)lines, count, 0);
        popup_close(&w);
    }

    if(chosen >= 0) put(out, size, "%s", lines[chosen]);

    for(size_t i = 0; i < count; i++) free(lines[i]);

    free(lines);
    return true;
}

static bool fn_truename(char **argv, int argc, char *out, size_t size)
{
    (void)argc;

    if(dos64_truename(unquote(argv[0]), out, size) < 0) out[0] = '\0';

    return true;
}

static bool fn_short(char **argv, int argc, char *out, size_t size)
{
    (void)argc;

    char *name = unquote(argv[0]);

    if(dos64_short_name(name, out, size) < 0) put(out, size, "%s", name);

    return true;
}

static bool fn_search(char **argv, int argc, char *out, size_t size)
{
    char  path[PATH_BYTES], full[PATH_BYTES];
    char *name = unquote(argv[0]);

    out[0] = '\0';

    if(argc > 1)
    {
        // Along the path given, not PATH.
        char list[LINE_MAX_BYTES];

        snprintf(list, sizeof(list), "%s", argv[1]);

        for(char *directory = strtok(list, ";"); directory; directory = strtok(NULL, ";"))
        {
            size_t length = strlen(directory);

            snprintf(path, sizeof(path), "%s%s%s", directory, length && directory[length - 1] != '\\' ? "\\" : "",
                     name);

            if(dos64_get_attributes(path) >= 0 && dos64_truename(path, full, sizeof(full)) >= 0)
                return put(out, size, "%s", full);
        }

        return true;
    }

    if(find_program(name, path, sizeof(path)) && dos64_truename(path, full, sizeof(full)) >= 0)
        put(out, size, "%s", full);

    return true;
}

static bool fn_unique(char **argv, int argc, char *out, size_t size)
{
    char  *directory = argc && argv[0][0] ? unquote(argv[0]) : ".";
    size_t length    = strlen(directory);

    for(int tries = 0; tries < 1000; tries++)
    {
        char     path[PATH_BYTES];
        unsigned value = (unsigned)dos64_ticks() * 2654435761u + (unsigned)tries * 40503u;

        snprintf(path, sizeof(path), "%s%s%08X.%03X", directory, length && directory[length - 1] != '\\' ? "\\" : "",
                 value, (value >> 7) & 0xFFF);

        if(dos64_get_attributes(path) >= 0) continue;

        int fd = dos64_open(path, DOS64_OPEN_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_EXCLUSIVE, 0);

        if(fd < 0) continue;

        dos64_close(fd);

        if(dos64_truename(path, out, size) < 0) put(out, size, "%s", path);

        return true;
    }

    return put(out, size, "%s", "");
}

// ----- File names

static bool fn_name_part(char **argv, char *out, size_t size, char part)
{
    const char *name  = unquote(argv[0]);
    const char *slash = strrchr(name, '\\');
    const char *base  = slash ? slash + 1 : (isalpha((unsigned char)name[0]) && name[1] == ':' ? name + 2 : name);
    const char *dot   = strrchr(base, '.');

    switch(part)
    {
        case 'e':
            return put(out, size, "%s", dot ? dot + 1 : "");
        case 'f':
            return put(out, size, "%s", base);
        case 'n':
            return put(out, size, "%.*s", (int)(dot ? dot - base : (long)strlen(base)), base);
        default:
            return put(out, size, "%.*s", (int)(base - name), name);
    }
}

static bool fn_ext(char **argv, int argc, char *out, size_t size)
{
    (void)argc;
    return fn_name_part(argv, out, size, 'e');
}

static bool fn_filename(char **argv, int argc, char *out, size_t size)
{
    (void)argc;
    return fn_name_part(argv, out, size, 'f');
}

static bool fn_name(char **argv, int argc, char *out, size_t size)
{
    (void)argc;
    return fn_name_part(argv, out, size, 'n');
}

static bool fn_path(char **argv, int argc, char *out, size_t size)
{
    (void)argc;
    return fn_name_part(argv, out, size, 'p');
}

// ----- Files by handle

static int handles[MAX_FILES];
static int handle_count;

static bool known_handle(int handle)
{
    for(int i = 0; i < handle_count; i++)
        if(handles[i] == handle) return true;

    return false;
}

static bool fn_fileopen(char **argv, int argc, char *out, size_t size)
{
    const char *mode  = argc > 1 ? argv[1] : "r";
    unsigned    flags = DOS64_OPEN_READ;

    if(strchr(mode, 'w'))
        flags =
            (strchr(mode, '+') ? DOS64_OPEN_READ_WRITE : DOS64_OPEN_WRITE) | DOS64_OPEN_CREATE | DOS64_OPEN_TRUNCATE;
    else if(strchr(mode, 'a'))
        flags = (strchr(mode, '+') ? DOS64_OPEN_READ_WRITE : DOS64_OPEN_WRITE) | DOS64_OPEN_CREATE | DOS64_OPEN_APPEND;
    else if(strchr(mode, '+'))
        flags = DOS64_OPEN_READ_WRITE;

    // Any error is -1, as 4DOS gives it.
    int64_t fd = handle_count < MAX_FILES ? dos64_open(unquote(argv[0]), flags, 0) : -1;

    if(fd < 0) return put(out, size, "-1");

    handles[handle_count++] = (int)fd;
    return put(out, size, "%d", (int)fd);
}

static bool fn_fileclose(char **argv, int argc, char *out, size_t size)
{
    (void)argc;

    int fd = atoi(argv[0]);

    for(int i = 0; i < handle_count; i++)
        if(handles[i] == fd)
        {
            handles[i] = handles[--handle_count];
            return put(out, size, "%d", dos64_close(fd) == 0 ? 0 : -1);
        }

    return put(out, size, "-1");
}

static bool fn_fileread(char **argv, int argc, char *out, size_t size)
{
    int fd = atoi(argv[0]);

    if(!known_handle(fd)) return put(out, size, "**EOF**");

    // A length reads that many bytes; without one, a line.
    if(argc > 1)
    {
        long    length = atol(argv[1]);
        int64_t got    = dos64_read(fd, out, (size_t)(length < (long)size ? length : (long)size - 1));

        if(got <= 0) return put(out, size, "**EOF**");

        out[got] = '\0';
        return true;
    }

    size_t n = 0;
    char   c;
    bool   any = false;

    while(dos64_read(fd, &c, 1) == 1)
    {
        any = true;

        if(c == '\n') break;
        if(c != '\r' && n + 1 < size) out[n++] = c;
    }

    if(!any) return put(out, size, "**EOF**");

    out[n] = '\0';
    return true;
}

static bool fn_filewrite(char **argv, int argc, char *out, size_t size)
{
    int fd = atoi(argv[0]);

    if(!known_handle(fd) || argc < 2) return put(out, size, "-1");

    int64_t written = dos64_write(fd, argv[1], strlen(argv[1]));

    if(written >= 0 && dos64_write(fd, "\r\n", 2) == 2) written += 2;

    return put(out, size, "%lld", written >= 0 ? (long long)written : -1LL);
}

static bool fn_filewriteb(char **argv, int argc, char *out, size_t size)
{
    int fd = atoi(argv[0]);

    if(!known_handle(fd) || argc < 3) return put(out, size, "-1");

    size_t length = (size_t)atol(argv[1]);

    if(length > strlen(argv[2])) length = strlen(argv[2]);

    const int64_t written = dos64_write(fd, argv[2], length);

    return put(out, size, "%lld", written >= 0 ? (long long)written : -1LL);
}

static bool fn_fileseek(char **argv, int argc, char *out, size_t size)
{
    int fd = atoi(argv[0]);

    if(!known_handle(fd) || argc < 2) return put(out, size, "-1");

    int whence = argc > 2 ? atoi(argv[2]) : 0;

    const int     origin   = whence == 1 ? DOS64_SEEK_CURRENT : whence == 2 ? DOS64_SEEK_END : DOS64_SEEK_SET;
    const int64_t position = dos64_seek(fd, atol(argv[1]), origin);

    return put(out, size, "%lld", position >= 0 ? (long long)position : -1LL);
}

static bool fn_fileseekl(char **argv, int argc, char *out, size_t size)
{
    int fd = atoi(argv[0]);

    if(!known_handle(fd) || argc < 2) return put(out, size, "-1");

    long line = atol(argv[1]), at = 0;
    char c;

    dos64_seek(fd, 0, DOS64_SEEK_SET);

    while(at < line && dos64_read(fd, &c, 1) == 1)
        if(c == '\n') at++;

    return put(out, size, "%ld", at == line ? (long)dos64_seek(fd, 0, DOS64_SEEK_CURRENT) : -1L);
}

// ----- Drives

static int drive_of(const char *text)
{
    text = unquote((char *)text);

    if(!*text) return (int)dos64_get_drive() + 1;

    return isalpha((unsigned char)text[0]) ? toupper((unsigned char)text[0]) - 'A' + 1 : 0;
}

/**
 * What DOS64 says of a drive. A drive that is not ready, as a CD drive without a disc, gives no critical error's
 * question: the functions that ask about drives, as @READY and @LABEL, say what they find, as 4DOS's do.
 */
static bool drive_info(const char *text, dos64_drive_info *info)
{
    bool quiet = shell.critical_quiet;

    shell.critical_quiet = true;

    bool found = dos64_get_drive_info(drive_of(text), info) >= 0;

    shell.critical_quiet = quiet;
    return found;
}

static bool fn_disk(char **argv, int argc, char *out, size_t size, char which)
{
    dos64_drive_info info;

    if(!drive_info(argv[0], &info)) return put(out, size, "-1");

    unsigned long long total = info.clusters * info.cluster_size, free_bytes = info.free_clusters * info.cluster_size;
    unsigned long long value = which == 'f' ? free_bytes : which == 't' ? total : total - free_bytes;

    return put(out, size, "%llu", in_units(value, argc > 1 ? argv[1] : "b"));
}

static bool fn_diskfree(char **argv, int argc, char *out, size_t size) { return fn_disk(argv, argc, out, size, 'f'); }

static bool fn_disktotal(char **argv, int argc, char *out, size_t size) { return fn_disk(argv, argc, out, size, 't'); }

static bool fn_diskused(char **argv, int argc, char *out, size_t size) { return fn_disk(argv, argc, out, size, 'u'); }

static bool fn_label(char **argv, int argc, char *out, size_t size)
{
    (void)argc;

    dos64_drive_info info;

    return put(out, size, "%s", drive_info(argv[0], &info) ? info.label : "");
}

static bool fn_ready(char **argv, int argc, char *out, size_t size)
{
    (void)argc;

    dos64_drive_info info;

    return put(out, size, "%d", drive_info(argv[0], &info));
}

static bool fn_removable(char **argv, int argc, char *out, size_t size)
{
    (void)argc;

    dos64_drive_info info;

    return put(out, size, "%d", drive_info(argv[0], &info) && info.kind == DOS64_DRIVE_FLOPPY);
}

static bool fn_cdrom(char **argv, int argc, char *out, size_t size)
{
    (void)argc;

    dos64_drive_info info;

    return put(out, size, "%d", drive_info(argv[0], &info) && info.kind == DOS64_DRIVE_CDROM);
}

static bool fn_device(char **argv, int argc, char *out, size_t size)
{
    (void)argc;

    int fd = dos64_open(unquote(argv[0]), DOS64_OPEN_READ, 0);

    if(fd < 0) return put(out, size, "0");

    int64_t bits = dos64_ioctl(fd, DOS64_IOCTL_GET_INFO, 0);

    dos64_close(fd);

    return put(out, size, "%d", bits >= 0 && (bits & DOS64_DEVICE_CHAR));
}

static bool fn_zero(char **argv, int argc, char *out, size_t size)
{
    (void)argv;
    (void)argc;

    return put(out, size, "0");
}

// ----- Memory and the screen

static bool fn_memory(char **argv, int argc, char *out, size_t size)
{
    int64_t largest = dos64_query(NULL);

    return put(out, size, "%llu",
               in_units(largest > 0 ? (unsigned long long)largest : 0, argc && argv[0][0] ? argv[0] : "b"));
}

static bool fn_readscr(char **argv, int argc, char *out, size_t size)
{
    if(argc < 3) return false;

    long     length = atol(argv[2]);
    uint16_t cells[256];

    if(length < 0 || length > 256 || (size_t)length >= size) return false;

    if(dos64_video_read_cells((unsigned)atol(argv[0]), (unsigned)atol(argv[1]), cells, (size_t)length) < 0) length = 0;

    for(long i = 0; i < length; i++) out[i] = (char)(cells[i] & 0xFF);

    out[length] = '\0';
    return true;
}

// ----- The shell

static bool fn_if(char **argv, int argc, char *out, size_t size)
{
    bool   result;
    size_t used;

    if(argc != 3) return false;

    if(!conditional_evaluate(argv[0], &result, &used)) return false;

    return put(out, size, "%s", result ? argv[1] : argv[2]);
}

static bool fn_descript(char **argv, int argc, char *out, size_t size)
{
    (void)argc;

    description_get(unquote(argv[0]), out, size);
    return true;
}

static bool fn_function(char **argv, int argc, char *out, size_t size)
{
    (void)argc;

    const char *value = user_function_find(argv[0], strlen(argv[0]));

    return put(out, size, "%s", value ? value : "");
}

static bool fn_timer(char **argv, int argc, char *out, size_t size)
{
    (void)argc;

    return timer_split(atoi(argv[0]), out, size);
}

static bool fn_alias(char **argv, int argc, char *out, size_t size)
{
    (void)argc;

    const char *value = alias_find(argv[0], strlen(argv[0]));

    return put(out, size, "%s", value ? value : "");
}

static bool fn_master(char **argv, int argc, char *out, size_t size)
{
    (void)argc;

    const char *value = env_get(argv[0], strlen(argv[0]));

    return put(out, size, "%s", value ? value : "");
}

static bool fn_exec(char **argv, int argc, char *out, size_t size)
{
    (void)argc;

    // With an @ before the command, its exit code is not given back.
    bool quiet = argv[0][0] == '@';
    int  code  = run_line(argv[0] + quiet);

    return quiet ? put(out, size, "%s", "") : put(out, size, "%d", code);
}

static bool fn_execstr(char **argv, int argc, char *out, size_t size)
{
    (void)argc;

    // The command's output goes to a file, and its first line comes back.
    char        path[PATH_BYTES];
    const char *directory = env_get("TEMP", 4);

    snprintf(path, sizeof(path), "%s%sEXEC%04X.TMP", directory ? directory : "\\",
             directory && directory[strlen(directory) - 1] != '\\' ? "\\" : "", (unsigned)dos64_ticks() & 0xFFFF);

    int file = dos64_open(path, DOS64_OPEN_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_TRUNCATE, 0);

    if(file < 0) return put(out, size, "%s", "");

    int saved = dos64_duplicate(1);

    dos64_redirect(file, 1);
    dos64_close(file);
    run_line(argv[0]);
    dos64_redirect(saved, 1);
    dos64_close(saved);

    file_lines(path, 0, false, out, size);
    dos64_delete(path);

    if(!strcmp(out, "**EOF**")) out[0] = '\0';

    return true;
}

const char *error_text(int code)
{
    static const struct
    {
        int         code;
        const char *text;
    } errors[] = {
        {  1,                    "Invalid function"},
        {  2,                      "File not found"},
        {  3,                      "Path not found"},
        {  4,                 "Too many open files"},
        {  5,                       "Access denied"},
        {  6,                      "Invalid handle"},
        {  7,     "Memory control blocks destroyed"},
        {  8,                 "Insufficient memory"},
        {  9,        "Invalid memory block address"},
        { 10,                 "Invalid environment"},
        { 11,                      "Invalid format"},
        { 12,                 "Invalid access code"},
        { 13,                        "Invalid data"},
        { 15,         "Invalid drive specification"},
        { 16, "Attempt to remove current directory"},
        { 17,                     "Not same device"},
        { 18,                       "No more files"},
        { 19,                 "Write protect error"},
        { 21,                     "Drive not ready"},
        { 25,                          "Seek error"},
        { 29,                         "Write fault"},
        { 30,                          "Read fault"},
        { 31,                     "General failure"},
        { 32,                   "Sharing violation"},
        { 33,                      "Lock violation"},
        { 36,             "Sharing buffer exceeded"},
        { 39,                           "Disk full"},
        { 50,                       "Not supported"},
        { 53,              "Network path not found"},
        { 65,               "Network access denied"},
        { 67,              "Network name not found"},
        { 80,                         "File exists"},
        { 82,         "Cannot make directory entry"},
        { 83,                      "Fail on INT 24"},
        { 85,                    "Already assigned"},
        { 86,                    "Invalid password"},
        { 87,                   "Invalid parameter"},
        {123,                        "Invalid name"},
        {126,                   "Library not found"},
        {127,          "Library function not found"},
        {145,                 "Directory not empty"},
        {258,   "Virtual DOS Machine not installed"},
        {259,               "Library did not start"},
    };

    for(size_t i = 0; i < sizeof(errors) / sizeof(errors[0]); i++)
        if(errors[i].code == code) return errors[i].text;

    return NULL;
}

static bool fn_errtext(char **argv, int argc, char *out, size_t size)
{
    (void)argc;

    const char *text = error_text(atoi(argv[0]));

    return put(out, size, "%s", text ? text : "");
}

// ----- .INI files

/** Finds key in section of an .INI file; the value, or false. */
static bool ini_read(const char *path, const char *section, const char *key, char *out, size_t size)
{
    FILE *file = fopen(path, "r");
    char  line[LINE_MAX_BYTES];
    bool  in = false;

    if(!file) return false;

    while(fgets(line, sizeof(line), file))
    {
        char *text = line;

        line[strcspn(line, "\r\n")] = '\0';
        line_to_utf8(line, sizeof(line));

        while(*text == ' ' || *text == '\t') text++;

        if(*text == '[')
        {
            char *close = strchr(text, ']');

            in = close && (size_t)(close - text - 1) == strlen(section) &&
                 !dos64_strnicmp(text + 1, section, strlen(section));
            continue;
        }

        char *equals = strchr(text, '=');

        if(!in || !equals) continue;

        size_t length = (size_t)(equals - text);

        while(length && (text[length - 1] == ' ' || text[length - 1] == '\t')) length--;

        if(length == strlen(key) && !dos64_strnicmp(text, key, length))
        {
            char *value = equals + 1;

            while(*value == ' ' || *value == '\t') value++;

            put(out, size, "%s", value);
            fclose(file);
            return true;
        }
    }

    fclose(file);
    return false;
}

static bool fn_iniread(char **argv, int argc, char *out, size_t size)
{
    if(argc < 3) return false;

    if(!ini_read(unquote(argv[0]), argv[1], argv[2], out, size)) out[0] = '\0';

    return true;
}

typedef struct
{
    char **lines;
    size_t count, capacity;
} line_list;

static bool line_insert(line_list *list, size_t at, const char *text)
{
    if(list->count == list->capacity)
    {
        size_t capacity = list->capacity ? list->capacity * 2 : 64;
        char **grown    = realloc(list->lines, capacity * sizeof(*grown));

        if(!grown) return false;

        list->lines    = grown;
        list->capacity = capacity;
    }

    char *copy = strdup(text);

    if(!copy) return false;

    memmove(list->lines + at + 1, list->lines + at, sizeof(char *) * (list->count - at));
    list->lines[at] = copy;
    list->count++;

    return true;
}

/** Whether @p line, blanks around it aside, is [section]. */
static bool is_section(const char *line, const char *section)
{
    while(*line == ' ' || *line == '\t') line++;

    size_t length = strlen(section);

    return line[0] == '[' && !dos64_strnicmp(line + 1, section, length) && line[1 + length] == ']';
}

/** Whether @p line sets @p key. */
static bool is_key(const char *line, const char *key)
{
    while(*line == ' ' || *line == '\t') line++;

    const char *equals = strchr(line, '=');
    size_t      length = equals ? (size_t)(equals - line) : 0;

    while(length && (line[length - 1] == ' ' || line[length - 1] == '\t')) length--;

    return equals && length == strlen(key) && !dos64_strnicmp(line, key, length);
}

static bool fn_iniwrite(char **argv, int argc, char *out, size_t size)
{
    if(argc < 4) return false;

    // The file's lines, with the key set in its section, or added to it, or the section added at the end.
    const char *path = unquote(argv[0]), *section = argv[1], *key = argv[2];
    line_list   list = {0};
    char        line[LINE_MAX_BYTES], entry[LINE_MAX_BYTES];
    FILE       *file = fopen(path, "r");

    snprintf(entry, sizeof(entry), "%s=%s", key, argv[3]);

    while(file && fgets(line, sizeof(line), file))
    {
        line[strcspn(line, "\r\n")] = '\0';
        line_insert(&list, list.count, line);
    }

    if(file) fclose(file);

    size_t at    = 0;
    bool   found = false, done = false;

    for(; at < list.count && !found; at++) found = is_section(list.lines[at], section);

    if(found)
    {
        size_t last = at;

        for(;
            at < list.count && !is_section(list.lines[at], "") && list.lines[at][strspn(list.lines[at], " \t")] != '[';
            at++)
        {
            if(is_key(list.lines[at], key))
            {
                free(list.lines[at]);
                list.lines[at] = strdup(entry);
                done           = true;
                break;
            }

            if(list.lines[at][strspn(list.lines[at], " \t")]) last = at + 1;
        }

        if(!done) line_insert(&list, last, entry);
    }
    else
    {
        snprintf(line, sizeof(line), "[%s]", section);
        line_insert(&list, list.count, line);
        line_insert(&list, list.count, entry);
    }

    file = fopen(path, "w");

    for(size_t i = 0; i < list.count; i++)
    {
        if(file && list.lines[i]) fprintf(file, "%s\r\n", list.lines[i]);

        free(list.lines[i]);
    }

    free(list.lines);

    if(!file) return put(out, size, "-1");

    fclose(file);
    return put(out, size, "0");
}

static long long random_number(void *context, long long low, long long high)
{
    static unsigned long long state;

    (void)context;

    // Seeded from the clock the first time, as 4DOS does.
    if(!state) state = (unsigned long long)dos64_ticks() * 6364136223846793005ULL + 1442695040888963407ULL;

    state = state * 6364136223846793005ULL + 1442695040888963407ULL;

    return low + (long long)((state >> 33) % (unsigned long long)(high - low + 1));
}

static const struct
{
    const char   *name;
    function_body body;
} functions[] = {
    {     "ALIAS",      fn_alias},
    {   "ALTNAME",      fn_short},
    {    "ATTRIB",     fn_attrib},
    {     "CDROM",      fn_cdrom},
    {     "CRC32",      fn_crc32},
    {  "DESCRIPT",   fn_descript},
    {    "DEVICE",     fn_device},
    {  "DISKFREE",   fn_diskfree},
    { "DISKTOTAL",  fn_disktotal},
    {  "DISKUSED",   fn_diskused},
    {    "DOSMEM",     fn_memory},
    {       "EMS",       fn_zero},
    {   "ERRTEXT",    fn_errtext},
    {      "EXEC",       fn_exec},
    {   "EXECSTR",    fn_execstr},
    {    "EXPAND",     fn_expand},
    {       "EXT",        fn_ext},
    {  "EXTENDED",     fn_memory},
    {   "FILEAGE",    fn_fileage},
    { "FILECLOSE",  fn_fileclose},
    {  "FILEDATE",   fn_filedate},
    {  "FILENAME",   fn_filename},
    {  "FILEOPEN",   fn_fileopen},
    {  "FILEREAD",   fn_fileread},
    {     "FILES",      fn_files},
    {  "FILESEEK",   fn_fileseek},
    { "FILESEEKL",  fn_fileseekl},
    {  "FILESIZE",   fn_filesize},
    {  "FILETIME",   fn_filetime},
    { "FILEWRITE",  fn_filewrite},
    {"FILEWRITEB", fn_filewriteb},
    { "FINDCLOSE",  fn_findclose},
    { "FINDFIRST",  fn_findfirst},
    {  "FINDNEXT",   fn_findnext},
    {      "FULL",   fn_truename},
    {  "FUNCTION",   fn_function},
    {        "IF",         fn_if},
    {   "INIREAD",    fn_iniread},
    {  "INIWRITE",   fn_iniwrite},
    {     "LABEL",      fn_label},
    {       "LFN",   fn_truename},
    {      "LINE",       fn_line},
    {     "LINES",      fn_lines},
    {       "LPT",       fn_zero},
    {    "MASTER",     fn_master},
    {      "NAME",       fn_name},
    {      "PATH",       fn_path},
    {   "READSCR",    fn_readscr},
    {     "READY",      fn_ready},
    {    "REMOTE",       fn_zero},
    { "REMOVABLE",  fn_removable},
    {    "SEARCH",     fn_search},
    {    "SELECT",     fn_select},
    {       "SFN",      fn_short},
    {     "TIMER",      fn_timer},
    {  "TRUENAME",   fn_truename},
    {    "UNIQUE",     fn_unique},
    {       "XMS",     fn_memory},
};

bool function_call(const char *name, size_t length, const char *arguments, char *out, size_t size)
{
    // User-defined functions come first, as they may stand in for others.
    if(user_function_call(name, length, arguments, out, size)) return true;

    for(size_t i = 0; i < sizeof(functions) / sizeof(functions[0]); i++)
        if(strlen(functions[i].name) == length && !dos64_strnicmp(functions[i].name, name, length))
        {
            char  text[LINE_MAX_BYTES];
            char *argv[MAX_ARGUMENTS];

            snprintf(text, sizeof(text), "%s", arguments);

            if(functions[i].body(argv, split_commas(text, argv, MAX_ARGUMENTS), out, size)) return true;

            err_print("Syntax error \"@%.*s[%s]\"\n", (int)length, name, arguments);
            out[0] = '\0';
            return false;
        }

    shell_function_options options = {shell.eval_min, shell.eval_max, NULL, random_number};
    shell_function_status  status  = shell_function(name, length, arguments, &options, out, size);

    switch(status)
    {
        case SHELL_FUNCTION_OK:
            return true;
        case SHELL_FUNCTION_UNKNOWN:
            err_print("Unknown function \"@%.*s\"\n", (int)length, name);
            break;
        case SHELL_FUNCTION_DIVIDE:
            err_print("Divide by zero \"%s\"\n", arguments);
            break;
        case SHELL_FUNCTION_OVERFLOW:
            err_print("Overflow \"%s\"\n", arguments);
            break;
        case SHELL_FUNCTION_TOO_LONG:
            err_print("Command line too long\n");
            break;
        default:
            err_print("Syntax error \"@%.*s[%s]\"\n", (int)length, name, arguments);
            break;
    }

    out[0] = '\0';
    return false;
}