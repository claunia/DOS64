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
 * @file textcmds.c
 * @brief COMMAND.COM's ATTRIB, HEAD, TAIL, TEE, Y, TOUCH and TREE.
 */

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <shell/attrib.h>
#include <shell/functions.h>
#include <shell/select.h>

#include "command.h"

#define MAX_NAMES 128

static void attribute_text(uint8_t attributes, char *out)
{
    out[0] = attributes & DOS64_ATTR_READ_ONLY ? 'R' : '_';
    out[1] = attributes & DOS64_ATTR_HIDDEN ? 'H' : '_';
    out[2] = attributes & DOS64_ATTR_SYSTEM ? 'S' : '_';
    out[3] = attributes & DOS64_ATTR_ARCHIVE ? 'A' : '_';
    out[4] = attributes & DOS64_ATTR_DIRECTORY ? 'D' : '_';
    out[5] = '\0';
}

/** A full name as listings show it: by its aliases where the code page cannot spell its long names. */
static const char *full_name(const char *path, char *out, size_t size) { return listed_path(path, out, size); }

// ----- ATTRIB

typedef struct
{
    switches               found;
    shell_attribute_change change;  ///< The attributes to set and clear; neither shows them.
    pager                  page;
    int                    result;
} attrib_state;

static bool attrib_file(void *context, const char *path, const dos64_find_data *data)
{
    attrib_state *state = context;
    uint8_t       now   = shell_attribute_apply(&state->change, data->info.attributes);
    char          text[8], full[PATH_BYTES];

    if((state->change.set || state->change.clear) && now != data->info.attributes &&
       system_result(dos64_set_attributes(file_passwords(path), now & ~DOS64_ATTR_DIRECTORY)) < 0)
    {
        if(!has_switch(&state->found, 'E') && !password_refused(path))
            err_print("Can't set the attributes of \"%s\"\n", full_name(path, full, sizeof(full)));

        state->result = 1;
        return true;
    }

    if(has_switch(&state->found, 'Q')) return true;

    attribute_text(now, text);
    out_print("%s  %s\n", text, full_name(path, full, sizeof(full)));

    return pager_line(&state->page);
}

static int cmd_attrib(const char *arguments)
{
    char           storage[LINE_MAX_BYTES];
    char          *argv[MAX_NAMES];
    attrib_state   state     = {0};
    file_selection selection = {0};
    bool           named = false, directories = false;

    // The switches apply to every file; +X and -X to the files after them.
    int argc = command_line(arguments, storage, sizeof(storage), argv, MAX_NAMES, &state.found);

    if(!selection_from_switches(&state.found, &selection)) return 1;

    directories       = has_switch(&state.found, 'D');
    selection.recurse = has_switch(&state.found, 'S');
    selection.hidden  = true;
    state.page        = (pager){has_switch(&state.found, 'P'), 0, 0};

    // Attribute changes apply to the files after them.
    for(int i = 0; i < argc; i++)
    {
        const char *a = argv[i];

        if(shell_attribute_is_change(a))
        {
            if(!shell_attribute_change_parse(a, &state.change))
            {
                err_print("Invalid attribute \"%s\"\n", a);
                return 1;
            }

            directories |= state.change.directories;
            continue;
        }

        named                 = true;
        selection.directories = directories;
        selection.contents    = !directories;

        if(!files_each(a, &selection, attrib_file, &state) && !has_switch(&state.found, 'E'))
        {
            file_not_found(a);
            state.result = 2;
        }
    }

    if(!named)
    {
        selection.directories = directories;
        files_each("*", &selection, attrib_file, &state);
    }

    return state.result;
}

// ----- HEAD and TAIL

typedef struct
{
    switches  found;
    long long lines, bytes;  ///< /N and /C; bytes 0 counts lines.
    bool      tail;
    bool      headers;
    pager     page;
} part_state;

static bool show(part_state *state, const char *text, size_t length)
{
    for(size_t i = 0; i < length; i++)
    {
        dos64_write(1, text + i, 1);

        if(text[i] == '\n' && !pager_line(&state->page)) return false;
    }

    return true;
}

static bool part_file(void *context, const char *path, const dos64_find_data *data)
{
    part_state *state = context;
    char        full[PATH_BYTES];

    if(data->info.attributes & DOS64_ATTR_DIRECTORY) return true;

    int fd = dos64_open(path, DOS64_OPEN_READ, 0);

    if(fd < 0)
    {
        char shown[LISTED_BYTES];

        err_print("Can't open \"%s\"\n", listed_made_path(path, shown, sizeof(shown)));
        return true;
    }

    if(state->headers) out_print("---- %s\n", full_name(path, full, sizeof(full)));

    long long size = dos64_seek(fd, 0, DOS64_SEEK_END);
    long long from = 0, to = size;

    if(state->bytes)
    {
        if(state->tail)
            from = size > state->bytes ? size - state->bytes : 0;
        else
            to = size < state->bytes ? size : state->bytes;
    }
    else if(state->tail)
    {
        // Back from the end to the start of the last lines.
        long long found = 0;
        char      c;

        for(long long at = size - 1; at >= 0; at--)
        {
            dos64_seek(fd, at, DOS64_SEEK_SET);

            if(dos64_read(fd, &c, 1) != 1) break;

            if(c == '\n' && at != size - 1 && ++found == state->lines)
            {
                from = at + 1;
                break;
            }
        }
    }

    char      buffer[4096];
    long long lines = 0;
    bool      go_on = true;

    dos64_seek(fd, from, DOS64_SEEK_SET);

    for(long long at = from; at < to && go_on && !shell.interrupted;)
    {
        int64_t got =
            dos64_read(fd, buffer, (size_t)(to - at < (long long)sizeof(buffer) ? to - at : (long long)sizeof(buffer)));

        if(got <= 0) break;

        size_t length = (size_t)got;

        // HEAD by lines stops after the last one.
        if(!state->tail && !state->bytes)
            for(size_t i = 0; i < length; i++)
                if(buffer[i] == '\n' && ++lines == state->lines)
                {
                    length = i + 1;
                    to     = at;
                    break;
                }

        go_on = show(state, buffer, length);
        at += got;
    }

    dos64_close(fd);

    return go_on;
}

static int head_or_tail(const char *arguments, bool tail)
{
    char           storage[LINE_MAX_BYTES];
    char          *argv[MAX_NAMES];
    part_state     state     = {.lines = 10, .tail = tail};
    file_selection selection = {0};
    int            count = 0, result = 0;
    char          *names[MAX_NAMES];
    int            argc    = split_arguments(arguments, storage, sizeof(storage), argv, MAX_NAMES, true);
    bool           verbose = false, quiet = false;

    for(int i = 0; i < argc; i++)
    {
        const char *a = argv[i];

        if(a[0] != '/')
        {
            names[count++] = argv[i];
            continue;
        }

        switch(toupper((unsigned char)a[1]))
        {
            case 'N':
            case 'C':
            {
                // The number may follow, or come as the next argument.
                const char *n = a[2] ? a + 2 : (i + 1 < argc ? argv[++i] : "");
                char       *end;
                long long   value = strtoll(n, &end, 10);

                switch(tolower((unsigned char)*end))
                {
                    case 'k':
                        value *= 1024;
                        break;
                    case 'm':
                        value *= 1024 * 1024;
                        break;
                    default:
                        break;
                }

                if(toupper((unsigned char)a[1]) == 'N')
                    state.lines = value;
                else
                    state.bytes = value;
                break;
            }
            case 'P':
                state.page.enabled = true;
                break;
            case 'Q':
                quiet = true;
                break;
            case 'V':
                verbose = true;
                break;
            case 'A':
            case 'I':
            {
                switches found = {0};

                if(toupper((unsigned char)a[1]) == 'A')
                {
                    found.has_attributes = true;
                    snprintf(found.attributes, sizeof(found.attributes), "%s", a + 2 + (a[2] == ':'));
                }
                else
                {
                    found.has_description = true;
                    snprintf(state.found.description, sizeof(state.found.description), "%s", a + 2);
                    selection.description = state.found.description;
                }

                if(found.has_attributes && !selection_from_switches(&found, &selection)) return 1;
                break;
            }
            default:
                err_print("Invalid parameter \"%s\"\n", a);
                return 1;
        }
    }

    if(!count)
    {
        err_print("Required parameter missing\n");
        return 1;
    }

    // Headers when there are several files, unless /Q; always with /V.
    state.headers = verbose || (!quiet && count > 1);

    for(int i = 0; i < count; i++)
        if(!files_each(names[i], &selection, part_file, &state))
        {
            file_not_found(names[i]);
            result = 2;
        }

    return result;
}

static int cmd_head(const char *arguments) { return head_or_tail(arguments, false); }

static int cmd_tail(const char *arguments) { return head_or_tail(arguments, true); }

// ----- TEE and Y

static int cmd_tee(const char *arguments)
{
    char  storage[LINE_MAX_BYTES];
    char *argv[MAX_NAMES];
    int   argc = split_arguments(arguments, storage, sizeof(storage), argv, MAX_NAMES, true);
    int   files[MAX_NAMES], count = 0;
    bool  append = false;

    for(int i = 0; i < argc; i++)
        if(!dos64_stricmp(argv[i], "/A")) append = true;

    for(int i = 0; i < argc; i++)
    {
        if(argv[i][0] == '/') continue;

        int fd = dos64_open(
            argv[i], DOS64_OPEN_WRITE | DOS64_OPEN_CREATE | (append ? DOS64_OPEN_APPEND : DOS64_OPEN_TRUNCATE), 0);

        char shown[LISTED_BYTES];

        if(fd < 0)
            err_print("Can't create \"%s\"\n", listed_given_path(argv[i], shown, sizeof(shown)));
        else
            files[count++] = fd;
    }

    char    buffer[4096];
    int64_t got;

    // Standard input to standard output and each file, up to a Ctrl-Z.
    while(!shell.interrupted && (got = dos64_read(0, buffer, sizeof(buffer))) > 0)
    {
        char *end = memchr(buffer, 0x1A, (size_t)got);

        if(end) got = end - buffer;

        dos64_write(1, buffer, (size_t)got);

        for(int i = 0; i < count; i++) dos64_write(files[i], buffer, (size_t)got);

        if(end) break;
    }

    for(int i = 0; i < count; i++) dos64_close(files[i]);

    return 0;
}

static bool y_file(void *context, const char *path, const dos64_find_data *data)
{
    (void)context;

    if(data->info.attributes & DOS64_ATTR_DIRECTORY) return true;

    int     fd = dos64_open(path, DOS64_OPEN_READ, 0);
    char    buffer[4096];
    int64_t got;

    if(fd < 0)
    {
        char shown[LISTED_BYTES];

        err_print("Can't open \"%s\"\n", listed_made_path(path, shown, sizeof(shown)));
        return true;
    }

    while(!shell.interrupted && (got = dos64_read(fd, buffer, sizeof(buffer))) > 0) dos64_write(1, buffer, (size_t)got);

    dos64_close(fd);
    return true;
}

static int cmd_y(const char *arguments)
{
    char           storage[LINE_MAX_BYTES];
    char          *argv[MAX_NAMES];
    int            argc = split_arguments(arguments, storage, sizeof(storage), argv, MAX_NAMES, true), result = 0;
    char           buffer[4096];
    int64_t        got;
    file_selection selection = {0};

    // Standard input first, up to a Ctrl-Z, then the files.
    while(!shell.interrupted && (got = dos64_read(0, buffer, sizeof(buffer))) > 0)
    {
        char *end = memchr(buffer, 0x1A, (size_t)got);

        if(end) got = end - buffer;

        dos64_write(1, buffer, (size_t)got);

        if(end) break;
    }

    for(int i = 0; i < argc; i++)
        if(!files_each(argv[i], &selection, y_file, NULL))
        {
            file_not_found(argv[i]);
            result = 2;
        }

    return result;
}

// ----- TOUCH

typedef struct
{
    switches   found;
    char       which;  ///< 'a', 'c' or 'w': the stamp set.
    bool       has_date, has_time, keep_date, keep_time;
    dos64_time date, time;
    int        result;
} touch_state;

static bool touch_file(void *context, const char *path, const dos64_find_data *data)
{
    touch_state    *state = context;
    dos64_time      stamp, now;
    dos64_file_info info = data->info;
    char            full[PATH_BYTES];

    if(info.attributes & DOS64_ATTR_DIRECTORY) return true;

    dos64_get_time(&now);

    const dos64_time *old = state->which == 'a' ? &info.accessed : state->which == 'c' ? &info.created : &info.modified;

    // The date and the time given, or kept with an empty /D or /T, or now.
    stamp = now;

    if(state->keep_date || state->has_date)
    {
        const dos64_time *d = state->has_date ? &state->date : old;

        stamp.year  = d->year;
        stamp.month = d->month;
        stamp.day   = d->day;
    }

    if(state->keep_time || state->has_time)
    {
        const dos64_time *t = state->has_time ? &state->time : old;

        stamp.hour       = t->hour;
        stamp.minute     = t->minute;
        stamp.second     = t->second;
        stamp.hundredths = 0;
    }

    if((info.attributes & DOS64_ATTR_READ_ONLY) && !has_switch(&state->found, 'F'))
    {
        char shown[LISTED_BYTES];

        if(!has_switch(&state->found, 'E'))
            err_print("Access denied \"%s\"\n", listed_made_path(path, shown, sizeof(shown)));

        state->result = 1;
        return true;
    }

    if(!has_switch(&state->found, 'N'))
    {
        const char *named = file_passwords(path);

        if(info.attributes & DOS64_ATTR_READ_ONLY) dos64_set_attributes(named, info.attributes & ~DOS64_ATTR_READ_ONLY);

        int64_t status =
            system_result(dos64_set_times(named, state->which == 'c' ? &stamp : NULL,
                                          state->which == 'w' ? &stamp : NULL, state->which == 'a' ? &stamp : NULL));

        if(info.attributes & DOS64_ATTR_READ_ONLY) dos64_set_attributes(named, info.attributes);

        if(status < 0)
        {
            char shown[LISTED_BYTES];

            if(!has_switch(&state->found, 'E') && !password_refused(path))
                err_print("Can't set the time of \"%s\"\n", listed_made_path(path, shown, sizeof(shown)));

            state->result = 1;
            return true;
        }
    }

    if(!has_switch(&state->found, 'Q'))
        out_print("%2u-%02u-%02u %2u:%02u:%02u  %s\n", stamp.month, stamp.day, stamp.year % 100, stamp.hour,
                  stamp.minute, stamp.second, full_name(path, full, sizeof(full)));

    return true;
}

static int cmd_touch(const char *arguments)
{
    char           storage[LINE_MAX_BYTES];
    char          *argv[MAX_NAMES], *names[MAX_NAMES];
    touch_state    state     = {.which = 'w'};
    file_selection selection = {0};
    int            argc = split_arguments(arguments, storage, sizeof(storage), argv, MAX_NAMES, true), count = 0;
    const char    *reference = NULL;

    for(int i = 0; i < argc; i++)
    {
        char *a = argv[i];

        if(a[0] != '/')
        {
            names[count++] = a;
            continue;
        }

        char  option = (char)toupper((unsigned char)a[1]);
        char *value  = a + 2;

        // /D, /T and /R may name the stamp: a, c or w.
        if((option == 'D' || option == 'T' || option == 'R') && *value == ':') value++;

        if((option == 'D' || option == 'T' || option == 'R') && strchr("acwACW", *value) && *value)
            state.which = (char)tolower((unsigned char)*value++);

        switch(option)
        {
            case 'D':
            {
                int year, month, day;

                if(!*value)
                    state.keep_date = true;
                else if(shell_parse_date(value, &year, &month, &day))
                {
                    state.has_date   = true;
                    state.date.year  = (uint16_t)year;
                    state.date.month = (uint8_t)month;
                    state.date.day   = (uint8_t)day;
                }
                else
                {
                    err_print("Invalid date \"%s\"\n", value);
                    return 1;
                }
                break;
            }
            case 'T':
            {
                unsigned hour = 0, minute = 0, second = 0;

                if(!*value)
                    state.keep_time = true;
                else if(sscanf(value, "%u:%u:%u", &hour, &minute, &second) >= 1 && hour < 24 && minute < 60 &&
                        second < 60)
                {
                    state.has_time    = true;
                    state.time.hour   = (uint8_t)hour;
                    state.time.minute = (uint8_t)minute;
                    state.time.second = (uint8_t)second;
                }
                else
                {
                    err_print("Invalid time \"%s\"\n", value);
                    return 1;
                }
                break;
            }
            case 'R':
                // The stamps of another file.
                reference = i + 1 < argc ? argv[++i] : NULL;
                break;
            case 'A':
                state.found.has_attributes = true;
                snprintf(state.found.attributes, sizeof(state.found.attributes), "%s", a + 2 + (a[2] == ':'));
                break;
            case 'I':
                state.found.has_description = true;
                snprintf(state.found.description, sizeof(state.found.description), "%s", a + 2);
                break;
            default:
            {
                size_t n = strlen(state.found.letters);

                for(const char *p = a + 1; *p && n + 1 < sizeof(state.found.letters); p++)
                    if(*p != '/') state.found.letters[n++] = (char)toupper((unsigned char)*p);

                state.found.letters[n] = '\0';
                break;
            }
        }
    }

    if(reference)
    {
        dos64_file_info info;

        if(dos64_get_info(reference, &info) < 0)
        {
            char shown[LISTED_BYTES];

            err_print("File not found \"%s\"\n", listed_given_path(reference, shown, sizeof(shown)));
            return 2;
        }

        state.date = state.time = state.which == 'a'   ? info.accessed
                                  : state.which == 'c' ? info.created
                                                       : info.modified;
        state.has_date = state.has_time = true;
    }

    if(!count)
    {
        err_print("Required parameter missing\n");
        return 1;
    }

    if(!selection_from_switches(&state.found, &selection)) return 1;

    selection.recurse = has_switch(&state.found, 'S');

    for(int i = 0; i < count; i++)
    {
        // /C makes files that are not there.
        if(has_switch(&state.found, 'C') && !shell_has_wildcards(names[i]) && dos64_get_attributes(names[i]) < 0 &&
           !has_switch(&state.found, 'N'))
        {
            int fd = dos64_open(names[i], DOS64_OPEN_WRITE | DOS64_OPEN_CREATE, 0);

            if(fd >= 0) dos64_close(fd);
        }

        if(!files_each(names[i], &selection, touch_file, &state))
        {
            if(!has_switch(&state.found, 'E')) file_not_found(names[i]);

            state.result = 2;
        }
    }

    return state.result;
}

// ----- TREE

typedef struct
{
    bool  ascii, bare, files, hidden, sizes, times;
    char  time;  ///< 'a', 'c' or 'w'.
    pager page;
    bool  stop;
} tree_state;

static void tree_line(tree_state *state, const char *format, ...) __attribute__((format(printf, 2, 3)));

static void tree_line(tree_state *state, const char *format, ...)
{
    char    text[LINE_MAX_BYTES];
    va_list arguments;

    if(state->stop) return;

    va_start(arguments, format);
    vsnprintf(text, sizeof(text), format, arguments);
    va_end(arguments);

    out_print("%s\n", text);

    if(!pager_line(&state->page) || shell.interrupted) state->stop = true;
}

typedef struct
{
    dos64_find_data *items;
    size_t           count, capacity;
} tree_list;

static int by_name(const void *a, const void *b)
{ return dos64_stricmp(((const dos64_find_data *)a)->name, ((const dos64_find_data *)b)->name); }

/** The details /S and /T add before a name. */
static void details(const tree_state *state, const dos64_find_data *data, char *out, size_t size)
{
    char              number[32];
    const dos64_time *t = state->time == 'a'   ? &data->info.accessed
                          : state->time == 'c' ? &data->info.created
                                               : &data->info.modified;
    size_t            n = 0;

    out[0] = '\0';

    if(state->sizes && !(data->info.attributes & DOS64_ATTR_DIRECTORY))
        n += (size_t)snprintf(out + n, size - n, "%13s  ", grouped_number(data->info.size, number, sizeof(number)));
    else if(state->sizes)
        n += (size_t)snprintf(out + n, size - n, "%13s  ", "");

    if(state->times)
        snprintf(out + n, size - n, "%2u-%02u-%02u %2u:%02u  ", t->month, t->day, t->year % 100, t->hour, t->minute);
}

static void tree(tree_state *state, const char *directory, const char *prefix, int depth)
{
    char            search[PATH_BYTES + 4];
    dos64_find_data data;
    tree_list       list = {0};
    unsigned        attributes =
        DOS64_ATTR_DIRECTORY | DOS64_ATTR_READ_ONLY | (state->hidden ? DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM : 0);

    snprintf(search, sizeof(search), "%s*", directory);

    int64_t handle = dos64_find_first(search, attributes, &data);

    if(handle >= 0)
    {
        do
        {
            bool is_directory = data.info.attributes & DOS64_ATTR_DIRECTORY;

            if(!strcmp(data.name, ".") || !strcmp(data.name, "..")) continue;
            if(!is_directory && !state->files) continue;
            if(!state->hidden && (data.info.attributes & (DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM))) continue;

            if(list.count == list.capacity)
            {
                size_t           capacity = list.capacity ? list.capacity * 2 : 32;
                dos64_find_data *grown    = realloc(list.items, capacity * sizeof(*grown));

                if(!grown) break;

                list.items    = grown;
                list.capacity = capacity;
            }

            list.items[list.count++] = data;
        } while(dos64_find_next(handle, &data) >= 0);

        dos64_find_close(handle);
    }

    qsort(list.items, list.count, sizeof(dos64_find_data), by_name);

    for(size_t i = 0; i < list.count && !state->stop; i++)
    {
        const dos64_find_data *entry = &list.items[i];
        bool                   last  = i + 1 == list.count;
        char                   path[PATH_BYTES], below[LINE_MAX_BYTES], extra[64];

        snprintf(path, sizeof(path), "%s%s", directory, entry->name);
        details(state, entry, extra, sizeof(extra));

        if(state->bare)
        {
            char full[PATH_BYTES];

            tree_line(state, "%s%s", extra, full_name(path, full, sizeof(full)));
        }
        else if(state->ascii)
            tree_line(state, "%s%s%s%s", extra, prefix, last ? "\\---" : "+---", listed_name(entry));
        else
            tree_line(state, "%s%s%s%s", extra, prefix, last ? "\xC0\xC4\xC4\xC4" : "\xC3\xC4\xC4\xC4",
                      listed_name(entry));

        if((entry->info.attributes & DOS64_ATTR_DIRECTORY) && depth < 64)
        {
            char next[PATH_BYTES];

            snprintf(next, sizeof(next), "%s\\", path);
            snprintf(below, sizeof(below), "%s%s", prefix, last ? "    " : state->ascii ? "|   " : "\xB3   ");
            tree(state, next, below, depth + 1);
        }
    }

    free(list.items);
}

static int cmd_tree(const char *arguments)
{
    char       storage[LINE_MAX_BYTES];
    char      *argv[MAX_NAMES];
    int        argc = split_arguments(arguments, storage, sizeof(storage), argv, MAX_NAMES, true), count = 0;
    tree_state state = {.time = 'w'};
    char      *names[MAX_NAMES];

    for(int i = 0; i < argc; i++)
    {
        const char *a = argv[i];

        if(a[0] != '/')
        {
            names[count++] = argv[i];
            continue;
        }

        for(const char *p = a + 1; *p; p++) switch(toupper((unsigned char)*p))
            {
                case 'A':
                    state.ascii = true;
                    break;
                case 'B':
                    state.bare = true;
                    break;
                case 'F':
                    state.files = true;
                    break;
                case 'H':
                    state.hidden = true;
                    break;
                case 'P':
                    state.page.enabled = true;
                    break;
                case 'S':
                    state.sizes = true;
                    break;
                case 'T':
                    state.times = true;

                    if(p[1] == ':' && p[2])
                    {
                        state.time = (char)tolower((unsigned char)p[2]);
                        p += 2;
                    }
                    break;
                case '/':
                    break;
                default:
                    err_print("Invalid parameter \"%s\"\n", a);
                    return 1;
            }
    }

    if(!count) names[count++] = ".";

    for(int i = 0; i < count && !state.stop; i++)
    {
        char   directory[PATH_BYTES], full[PATH_BYTES];
        size_t length = strlen(names[i]);

        if(dos64_truename(names[i], full, sizeof(full)) < 0)
        {
            err_print("Invalid path \"%s\"\n", names[i]);
            return 1;
        }

        snprintf(directory, sizeof(directory), "%s%s", names[i],
                 length && names[i][length - 1] != '\\' && names[i][length - 1] != ':' ? "\\" : "");

        if(!state.bare) tree_line(&state, "%s", full_name(names[i], full, sizeof(full)));

        tree(&state, directory, "", 0);
    }

    return 0;
}

const builtin text_builtins[] = {
    {"ATTRIB", cmd_attrib},
    {  "HEAD",   cmd_head},
    {  "TAIL",   cmd_tail},
    {   "TEE",    cmd_tee},
    { "TOUCH",  cmd_touch},
    {  "TREE",   cmd_tree},
    {     "Y",      cmd_y},
    {    NULL,       NULL},
};