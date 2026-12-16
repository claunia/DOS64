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
 * @file ffind.c
 * @brief COMMAND.COM's FFIND: finds files by name, or by the text or bytes in them.
 *
 * Without /T or /X, FFIND lists the full names of the files found. With them it shows each file's first line, or
 * last with /R, or every line with /V, holding the text, or the offsets of the bytes with /X. Lines end at CR or LF,
 * whichever the file uses, or after 511 characters.
 */

#include <ctype.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <dos64/dos64.h>
#include <shell/search.h>

#include "command.h"

#define MAX_NAMES 64
#define LINE_MAX  511

typedef struct
{
    char         on[32];  ///< The one-letter switches given.
    bool         text_search, hex_search, hex_display, literal;
    char         text[LINE_MAX_BYTES];
    size_t       text_length;
    unsigned     flags;  ///< SHELL_SEARCH_*.
    char         drives[27];
    bool         drive_switch;
    char         attributes[16];
    char         description[128];
    file_order   order;
    shell_ranges ranges;
    bool         has_ranges;

    file_selection     selection;
    pager              page;
    unsigned long long files, matches;
    bool               stop;
} ffind_state;

static bool on(const ffind_state *state, char letter) { return strchr(state->on, letter) != NULL; }

/** Prints a line, through the pager with /P; false when the user stopped. */
static bool line(ffind_state *state, const char *format, ...) __attribute__((format(printf, 2, 3)));

static bool line(ffind_state *state, const char *format, ...)
{
    char    text[LINE_MAX_BYTES + 64];
    va_list arguments;

    va_start(arguments, format);
    vsnprintf(text, sizeof(text), format, arguments);
    va_end(arguments);

    out_print("%s\n", text);

    if(!pager_line(&state->page) || shell.interrupted) state->stop = true;

    return !state->stop;
}

// ----- Reading the switches

/** Reads a quoted argument at @p p into @p out; the text after it. */
static const char *quoted(const char *p, char *out, size_t size, size_t *length)
{
    const char *start = p, *end;

    if(*p == '"')
    {
        start = p + 1;
        end   = strchr(start, '"');

        if(!end) end = start + strlen(start);

        p = *end ? end + 1 : end;
    }
    else
        p = end = p + strlen(p);

    *length = (size_t)(end - start) < size ? (size_t)(end - start) : size - 1;
    memcpy(out, start, *length);
    out[*length] = '\0';
    return p;
}

static bool add_drives(ffind_state *state, const char **at)
{
    const char *p = *at;

    while(isalpha((unsigned char)*p))
    {
        char first = (char)toupper((unsigned char)*p++), last = first;

        if(*p == '-' && isalpha((unsigned char)p[1]))
        {
            last = (char)toupper((unsigned char)p[1]);
            p += 2;
        }

        for(char d = first; d <= last; d++)
            if(!strchr(state->drives, d) && strlen(state->drives) + 1 < sizeof(state->drives))
                strncat(state->drives, &d, 1);
    }

    *at = p;
    return true;
}

static bool read_switch(ffind_state *state, const char *s)
{
    while(*s == '/')
    {
        s++;

        while(*s && *s != '/')
        {
            char   letter = (char)toupper((unsigned char)*s++);
            size_t length;

            switch(letter)
            {
                case 'A':
                {
                    if(*s == ':') s++;

                    size_t n = strspn(s, "-+rhsdaRHSDA");

                    snprintf(state->attributes, sizeof(state->attributes), "%.*s", (int)n, s);
                    s += n;

                    if(!n)
                    {
                        // /A alone: every file, hidden and system ones too.
                        state->selection.hidden      = true;
                        state->selection.directories = true;
                        break;
                    }

                    if(!shell_attribute_select(state->attributes, &state->selection.attributes))
                    {
                        err_print("Invalid attribute \"%s\"\n", state->attributes);
                        return false;
                    }

                    state->selection.selected = true;
                    break;
                }
                case 'O':
                    if(!(s = file_order_parse(s, &state->order))) return false;

                    break;
                case 'D':
                    state->drive_switch = true;
                    add_drives(state, &s);
                    break;
                case 'T':
                    s                  = quoted(s, state->text, sizeof(state->text), &state->text_length);
                    state->text_search = true;
                    break;
                case 'X':
                    state->hex_display = true;

                    if(*s == '"')
                    {
                        char hex[LINE_MAX_BYTES];
                        long count;

                        s     = quoted(s, hex, sizeof(hex), &length);
                        count = shell_search_hex(hex, (unsigned char *)state->text, sizeof(state->text));

                        if(count <= 0)
                        {
                            err_print("Invalid hexadecimal string \"%s\"\n", hex);
                            return false;
                        }

                        state->text_length = (size_t)count;
                        state->hex_search  = true;
                    }

                    break;
                case 'I':
                    if(*s == '"')
                    {
                        s = quoted(s, state->description, sizeof(state->description), &length);
                        state->selection.description = state->description;
                    }
                    else
                        state->literal = true;

                    break;
                default:
                    if(!strchr("BCEFKLMNPRSUVY", letter))
                    {
                        err_print("Invalid option: /%c\n", s[-1]);
                        return false;
                    }

                    if(!on(state, letter) && strlen(state->on) + 1 < sizeof(state->on)) strncat(state->on, &letter, 1);

                    break;
            }
        }
    }

    return true;
}

// ----- Searching a file

/** Whether the user wants to go on, after a match with /Y. */
static bool go_on(ffind_state *state)
{
    if(on(state, 'F'))
    {
        state->stop = true;
        return false;
    }

    if(on(state, 'Y') && prompt_choice("Continue search", "YN") != 'Y') state->stop = true;

    return !state->stop;
}

static char *read_file(const char *path, size_t *length)
{
    int fd = open(path, O_RDONLY);

    if(fd < 0) return NULL;

    size_t capacity = 4096, used = 0;
    char  *data = malloc(capacity);

    while(data)
    {
        if(used == capacity)
        {
            char *bigger = realloc(data, capacity * 2);

            if(!bigger)
            {
                free(data);
                data = NULL;
                break;
            }

            data = bigger;
            capacity *= 2;
        }

        ssize_t got = read(fd, data + used, capacity - used);

        if(got <= 0) break;

        used += (size_t)got;
    }

    close(fd);
    *length = used;
    return data;
}

typedef struct
{
    size_t start, length;
    long   number;  ///< From 1.
} text_line;

/** Splits @p data into lines, at LF when it has any, else at CR, and every 511 characters. */
static text_line *split_lines(const char *data, size_t length, size_t *count)
{
    char       end      = memchr(data, '\n', length) ? '\n' : '\r';
    size_t     capacity = 64, n = 0;
    text_line *lines = malloc(capacity * sizeof(*lines));

    for(size_t at = 0; lines && at < length;)
    {
        size_t stop = at;

        while(stop < length && data[stop] != end && stop - at < LINE_MAX) stop++;

        if(n == capacity)
        {
            text_line *bigger = realloc(lines, capacity * 2 * sizeof(*lines));

            if(!bigger) break;

            lines = bigger;
            capacity *= 2;
        }

        size_t shown = stop - at;

        // The CR of a CR LF is not part of the line.
        if(end == '\n' && shown && data[stop - 1] == '\r') shown--;

        lines[n] = (text_line){at, shown, (long)n + 1};
        n++;
        at = stop < length && data[stop] == end ? stop + 1 : stop;
    }

    *count = n;
    return lines;
}

static bool header(ffind_state *state, const char *full)
{ return on(state, 'K') || on(state, 'U') || line(state, "---- %s", full); }

/** Searches the file at @p path: whether the text is in it, showing what was found as the switches say. */
static bool search_file(ffind_state *state, const char *path, const char *full)
{
    size_t length;
    char  *data = read_file(path, &length);

    if(!data) return false;

    bool     bare  = on(state, 'B') || on(state, 'N') || on(state, 'U');
    bool     every = on(state, 'V');
    bool     found = false;
    unsigned flags = state->hex_search ? SHELL_SEARCH_CASE | SHELL_SEARCH_LITERAL : state->flags;

    if(state->hex_display)
    {
        // Offsets in the whole file, from the end with /R.
        size_t from = 0, to = length, matched;

        for(;;)
        {
            long at = shell_search(state->text, state->text_length, data + from, to - from, flags, &matched);

            if(at < 0) break;

            unsigned long long offset = from + (size_t)at;

            if(!found && !bare && !header(state, full)) break;

            found = true;
            state->matches++;

            if(!bare && !line(state, "Offset: %llu  (%llXh)", offset, offset)) break;

            if(!every) break;

            if(flags & SHELL_SEARCH_LAST)
                to = (size_t)offset;
            else
                from = (size_t)offset + 1;
        }
    }
    else
    {
        size_t     count;
        text_line *lines = split_lines(data, length, &count);

        for(size_t i = 0; lines && i < count && !state->stop; i++)
        {
            const text_line *l = &lines[flags & SHELL_SEARCH_LAST ? count - 1 - i : i];

            if(shell_search(state->text, state->text_length, data + l->start, l->length,
                            flags & ~(unsigned)SHELL_SEARCH_LAST, NULL) < 0)
                continue;

            if(!found && !bare && !header(state, full)) break;

            found = true;
            state->matches++;

            if(!bare)
            {
                if(on(state, 'L'))
                    line(state, "[%ld] %.*s", l->number, (int)l->length, data + l->start);
                else
                    line(state, "%.*s", (int)l->length, data + l->start);
            }

            if(!every) break;
        }

        free(lines);
    }

    free(data);
    return found;
}

// ----- Finding files

typedef struct
{
    dos64_find_data data;
    char            path[PATH_BYTES];
    char           *description;
    size_t          directory;  ///< The directories in the order they were found, which the sort keeps.
    size_t          sequence;
} found_file;

typedef struct
{
    found_file *files;
    size_t      count, capacity, directories;
    char        last_directory[PATH_BYTES];
} found_list;

static const file_order *sorting;

static int compare_found(const void *left, const void *right)
{
    const found_file *a = left, *b = right;

    if(a->directory != b->directory) return a->directory < b->directory ? -1 : 1;

    int order = file_order_compare(sorting, &a->data, a->description, &b->data, b->description);

    return order ? order : a->sequence < b->sequence ? -1 : 1;
}

static bool collect(void *context, const char *path, const dos64_find_data *data)
{
    found_list *list = context;

    if(list->count == list->capacity)
    {
        size_t      capacity = list->capacity ? list->capacity * 2 : 64;
        found_file *bigger   = realloc(list->files, capacity * sizeof(*bigger));

        if(!bigger) return false;

        list->files    = bigger;
        list->capacity = capacity;
    }

    found_file *f      = &list->files[list->count];
    const char *slash  = strrchr(path, '\\');
    size_t      prefix = slash ? (size_t)(slash - path) : 0;

    if(strlen(list->last_directory) != prefix || strncmp(list->last_directory, path, prefix))
    {
        snprintf(list->last_directory, sizeof(list->last_directory), "%.*s", (int)prefix, path);
        list->directories++;
    }

    f->data        = *data;
    f->directory   = list->directories;
    f->sequence    = list->count++;
    f->description = NULL;
    snprintf(f->path, sizeof(f->path), "%s", path);

    char description[LINE_MAX_BYTES];

    if(strchr(sorting->keys, 'i') || strchr(sorting->keys, 'I'))
        if(description_get(path, description, sizeof(description))) f->description = strdup(description);

    return !shell.interrupted;
}

static void found_file_show(ffind_state *state, found_file *f)
{
    char full[PATH_BYTES];

    if(dos64_truename(f->path, full, sizeof(full)) < 0) snprintf(full, sizeof(full), "%s", f->path);

    if(on(state, 'E') || shell.upper_case)
        for(char *c = full; *c; c++) *c = (char)toupper((unsigned char)*c);

    if(!state->text_search && !state->hex_search)
    {
        state->files++;

        if(!on(state, 'U')) line(state, "%s", full);

        go_on(state);
        return;
    }

    if(f->data.info.attributes & DOS64_ATTR_DIRECTORY) return;

    unsigned long long matches = state->matches;
    bool               found   = search_file(state, f->path, full);

    // /N: the files without the text, which has no lines to count.
    if(on(state, 'N')) state->matches = matches;

    if(found == on(state, 'N')) return;

    state->files++;

    if((on(state, 'B') || on(state, 'N')) && !on(state, 'U')) line(state, "%s", full);

    go_on(state);
}

static void find_spec(ffind_state *state, const char *spec)
{
    found_list list = {0};

    sorting = &state->order;
    files_each(spec, &state->selection, collect, &list);

    if(list.count) qsort(list.files, list.count, sizeof(found_file), compare_found);

    for(size_t i = 0; i < list.count && !state->stop && !shell.interrupted; i++) found_file_show(state, &list.files[i]);

    for(size_t i = 0; i < list.count; i++) free(list.files[i].description);

    free(list.files);
}

static int cmd_ffind(const char *arguments)
{
    ffind_state state = {0};
    char        text[LINE_MAX_BYTES], storage[LINE_MAX_BYTES];
    char       *argv[MAX_NAMES];

    file_order_default(&state.order);

    if(!ranges_strip(arguments, text, sizeof(text), &state.ranges, &state.has_ranges)) return 1;

    if(state.has_ranges) state.selection.ranges = &state.ranges;

    int argc = split_arguments(text, storage, sizeof(storage), argv, MAX_NAMES, false), names = 0;

    for(int i = 0; i < argc; i++)
        if(argv[i][0] == '/')
        {
            if(!read_switch(&state, argv[i])) return 1;
        }
        else
            argv[names++] = argv[i];

    if(!names || (state.text_search && state.hex_search))
    {
        err_print("Usage: FFIND [/A:-rhsda /O:-adegins /D[a-z] /BCEFIKLMNPRSUVY] [/T\"text\" | /X\"hex\"] file...\n");
        return 1;
    }

    if(state.hex_display && !state.hex_search && !state.text_search)
    {
        err_print("/X without a search string needs /T\n");
        return 1;
    }

    state.flags              = (on(&state, 'C') ? SHELL_SEARCH_CASE : 0) | (state.literal ? SHELL_SEARCH_LITERAL : 0) |
                               (on(&state, 'R') ? SHELL_SEARCH_LAST : 0);
    state.selection.recurse  = on(&state, 'S') || state.drive_switch;
    state.selection.contents = true;
    state.page.enabled       = on(&state, 'P');

    for(int i = 0; i < names && !state.stop && !shell.interrupted; i++)
    {
        // Quotes keep blanks in a name; they are not part of it.
        char  name[PATH_BYTES];
        char *out = name;

        for(const char *p = argv[i]; *p && out + 1 < name + sizeof(name); p++)
            if(*p != '"') *out++ = *p;

        *out = '\0';

        if(!state.drive_switch)
        {
            find_spec(&state, name);
            continue;
        }

        // /D: the whole drive, from its root; the drives listed, unless the name has one of its own.
        const char *base = strrchr(name, '\\');

        base = base ? base + 1 : name[0] && name[1] == ':' ? name + 2 : name;

        char drives[27];

        if(name[0] && name[1] == ':')
            snprintf(drives, sizeof(drives), "%c", toupper((unsigned char)name[0]));
        else if(state.drives[0])
            snprintf(drives, sizeof(drives), "%s", state.drives);
        else
            snprintf(drives, sizeof(drives), "%c", 'A' + (int)dos64_get_drive());

        for(const char *d = drives; *d && !state.stop; d++)
        {
            char spec[PATH_BYTES];

            snprintf(spec, sizeof(spec), "%c:\\%s", *d, base);
            find_spec(&state, spec);
        }
    }

    if(!on(&state, 'M'))
    {
        char count[64];

        snprintf(count, sizeof(count), " %6llu %s", state.files, state.files == 1 ? "file" : "files");

        if(state.text_search || state.hex_search)
            out_print("\n  %llu %s in%s\n", state.matches, state.matches == 1 ? "line" : "lines", count);
        else
            out_print("\n%s\n", count);
    }

    return state.files ? 0 : 1;
}

const builtin ffind_builtins[] = {
    {"FFIND", cmd_ffind},
    {   NULL,      NULL},
};