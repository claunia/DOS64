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
 * @file dir.c
 * @brief COMMAND.COM's DIR.
 *
 * DIR reads each directory itself, as it shows . and .., and sorts before it shows. The default display is 4DOS's
 * for long file name volumes: date, time, size and name; /Z gives the traditional short name layout, with the
 * descriptions. Names sort directories first and with digits compared as numbers, as 4DOS does. COLORDIR, or
 * ColorDir, colours entries by extension or kind on the console, unless /D. Compression ratios (/C) are not there,
 * as DOS64 has no compressed drives; /C, /J and /R are accepted.
 */

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <shell/descript.h>
#include <shell/edit.h>
#include <shell/select.h>

#include "command.h"

/** The cells a UTF-8 name takes on the screen: one a character, two for wide ones in double-byte code pages. */
static size_t cells_of(const char *text) { return shell_text_cells(text, strlen(text)); }

/** The width to give printf so that @p text, padded with blanks, takes @p cells cells. */
static int padded(const char *text, size_t cells) { return (int)(cells + strlen(text) - cells_of(text)); }

/** Cuts a UTF-8 name to its first @p cells characters, the last one then shown as @p mark unless it is 0. */
static void cut_cells(char *text, size_t cells, char mark)
{
    size_t length = strlen(text), at = 0;

    if(cells_of(text) <= cells) return;

    // The characters that fit in one cell fewer, then the mark or one more character that still fits.
    while(at < length && shell_text_cells(text, shell_text_next(text, length, at)) + 1 <= cells)
        at = shell_text_next(text, length, at);

    if(mark)
    {
        text[at]     = mark;
        text[at + 1] = '\0';
    }
    else
    {
        size_t next = shell_text_next(text, length, at);

        text[shell_text_cells(text, next) <= cells ? next : at] = '\0';
    }
}

#define MAX_NAMES 64
#define MAX_KEYS  12

typedef struct
{
    int              columns;  ///< 1, 2 or 4; 0 for /W.
    bool             bare, full, hide_dots, no_header, no_footer, lower, upper, attributes, pause, recurse;
    bool             vertical, short_names, fat, allocated;
    bool             checksums;  ///< /Y: XDIR's checksum of each file.
    int              summary;    ///< /U: 0 none, 3 plain /U, 1 or 2.
    char             time;       ///< 'w', 'c' or 'a'.
    bool             selected;
    shell_attributes select;
    char             order[MAX_KEYS];  ///< Sort keys; upper case reverses one.
    bool             reverse_all;
    bool             ordered;  ///< /O was given.
    bool             by_description;
    bool             no_colours;  ///< /D.
    bool             has_ranges;
    shell_ranges     ranges;
    char             description[128];  ///< /I: the wildcards descriptions must match.
} dir_options;

typedef struct
{
    dos64_find_data data;
    char           *description;  ///< From malloc, or NULL.
} dir_entry;

typedef struct
{
    unsigned long long files, directories, bytes, allocated;
} dir_totals;

typedef struct
{
    dir_options options;
    dir_colours colours;
    pager       page;
    bool        stop;
    uint32_t    cluster;
    dir_totals  grand;
    bool        any;     ///< Something was listed.
    uint16_t    master;  ///< /Y: the sum of the files' checksums.
} dir_state;

// ----- Output

static void line(dir_state *state, const char *format, ...) __attribute__((format(printf, 2, 3)));

static void line(dir_state *state, const char *format, ...)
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

static const dos64_time *chosen_time(const dir_options *options, const dos64_find_data *data)
{
    return options->time == 'c'   ? &data->info.created
           : options->time == 'a' ? &data->info.accessed
                                  : &data->info.modified;
}

/** The name to show: long or short, in the case asked for; the short one where the code page cannot spell the long. */
static void shown_name(const dir_options *options, const dos64_find_data *data, bool use_short, char *out, size_t size)
{
    snprintf(out, size, "%s", use_short && data->short_name[0] ? data->short_name : listed_name(data));

    for(char *p = out; *p; p++)
        if(options->lower)
            *p = (char)tolower((unsigned char)*p);
        else if(options->upper)
            *p = (char)toupper((unsigned char)*p);
}

static void attribute_text(uint8_t attributes, char *out)
{
    out[0] = attributes & DOS64_ATTR_READ_ONLY ? 'R' : '_';
    out[1] = attributes & DOS64_ATTR_HIDDEN ? 'H' : '_';
    out[2] = attributes & DOS64_ATTR_SYSTEM ? 'S' : '_';
    out[3] = attributes & DOS64_ATTR_DIRECTORY ? 'D' : '_';
    out[4] = attributes & DOS64_ATTR_ARCHIVE ? 'A' : '_';
    out[5] = '\0';
}

static unsigned long long size_of(const dir_state *state, const dos64_find_data *data)
{
    unsigned long long size = data->info.size;

    if(state->options.allocated && state->cluster) size = (size + state->cluster - 1) / state->cluster * state->cluster;

    return size;
}

static bool is_directory(const dos64_find_data *data) { return data->info.attributes & DOS64_ATTR_DIRECTORY; }

/**
 * /Y: DR-DOS 6's XDIR /C checksum of a file, as four hex digits, or "????" when it cannot be read: each byte is added
 * to a 16-bit sum, which is then rotated left a bit. Blank for a directory. The master checksum adds them up.
 */
static void checksum_text(dir_state *state, const char *directory, const dos64_find_data *data, char *out, size_t size)
{
    static uint8_t buffer[65536];
    char           path[PATH_BYTES];
    uint16_t       sum = 0;
    int64_t        n   = -1;

    if(is_directory(data))
    {
        snprintf(out, size, "    ");
        return;
    }

    snprintf(path, sizeof(path), "%s%s", directory, data->name);

    int64_t handle = dos64_open(path, DOS64_OPEN_READ, 0);

    if(handle >= 0)
    {
        while((n = dos64_read(handle, buffer, sizeof(buffer))) > 0)
            for(int64_t i = 0; i < n; i++)
            {
                sum = (uint16_t)(sum + buffer[i]);
                sum = (uint16_t)(sum << 1 | sum >> 15);
            }

        dos64_close(handle);
    }

    if(n != 0)
    {
        snprintf(out, size, "????");
        return;
    }

    state->master = (uint16_t)(state->master + sum);
    snprintf(out, size, "%04X", sum);
}

/** One entry in one column. */
static void show_entry(dir_state *state, const char *directory, const dos64_find_data *data, const char *description)
{
    const dir_options *o = &state->options;
    const dos64_time  *t = chosen_time(o, data);
    char               name[PATH_BYTES], number[32], attributes[8], date[16], time[8];

    if(o->bare || o->full)
    {
        shown_name(o, data, o->short_names, name, sizeof(name));

        // /F, and /B with /S, give the full path.
        if(o->full || o->recurse)
        {
            char path[PATH_BYTES], full[PATH_BYTES];

            snprintf(path, sizeof(path), "%s%s", directory, data->name);
            line(state, "%s", listed_path(path, full, sizeof(full)));
        }
        else
            line(state, "%s", name);

        return;
    }

    attribute_text(data->info.attributes, attributes);
    format_time(t->hour, t->minute, -1, true, time, sizeof(time));

    char sum[8] = "";

    if(o->checksums)
    {
        checksum_text(state, directory, data, sum, sizeof(sum));
        snprintf(sum + 4, sizeof(sum) - 4, "  ");
    }

    const char *size = is_directory(data) ? "<DIR>" : grouped_number(size_of(state, data), number, sizeof(number));

    if(o->fat)
    {
        // The traditional layout: the name, truncated to 12 characters, first.
        shown_name(o, data, o->short_names, name, sizeof(name));

        cut_cells(name, 12, '>');

        format_date(t->year, t->month, t->day, false, true, date, sizeof(date));
        // /T shows the attributes where the description would be.
        line(state, "%-*s %13s  %s  %s%s%s%s", padded(name, 12), name, size, date, time,
             o->attributes || description || o->checksums ? "  " : "", sum,
             o->attributes ? attributes
             : description ? description
                           : "");
        return;
    }

    format_date(t->year, t->month, t->day, true, true, date, sizeof(date));
    shown_name(o, data, false, name, sizeof(name));

    if(o->short_names)
    {
        char short_name[sizeof(data->short_name)] = "";

        if(data->short_name[0] && strcmp(data->short_name, listed_name(data)))
            shown_name(o, data, true, short_name, sizeof(short_name));

        line(state, "%s  %s  %13s  %s%s%s%-*s  %s", date, time, size, sum, o->attributes ? attributes : "",
             o->attributes ? "  " : "", padded(short_name, 12), short_name, name);
        return;
    }

    line(state, "%s  %s  %13s  %s%s%s%s", date, time, size, sum, o->attributes ? attributes : "",
         o->attributes ? "  " : "", name);
}

/** Several entries a row: /2, /4 and /W. */
static void show_columns(dir_state *state, dir_entry *entries, size_t count)
{
    const dir_options *o     = &state->options;
    unsigned           width = 80, longest = 0;
    char               name[PATH_BYTES], cell[PATH_BYTES + 32], number[32];
    dos64_video_mode   mode;

    if(dos64_video_get_mode(&mode) >= 0 && mode.columns) width = mode.columns;

    for(size_t i = 0; i < count; i++)
    {
        shown_name(o, &entries[i].data, o->short_names, name, sizeof(name));

        unsigned length = (unsigned)cells_of(name) + (is_directory(&entries[i].data) ? 2 : 0);

        if(length > longest) longest = length;
    }

    unsigned cell_width;

    if(o->fat || o->short_names)
        cell_width = o->columns == 2 ? width / 2 : o->columns == 4 ? width / 4 : 16;
    else
        cell_width = longest + 2;

    unsigned columns = cell_width ? width / cell_width : 1;

    if(o->columns && columns > (unsigned)o->columns) columns = (unsigned)o->columns;
    if(!columns) columns = 1;

    size_t rows = (count + columns - 1) / columns;

    for(size_t r = 0; r < rows && !state->stop; r++)
    {
        char   row[LINE_MAX_BYTES] = "";
        size_t starts[64];
        int    colours[64], cells = 0;

        for(unsigned c = 0; c < columns; c++)
        {
            size_t i = o->vertical ? c * rows + r : r * columns + c;

            if(i >= count) break;

            const dos64_find_data *data = &entries[i].data;
            const dos64_time      *t    = chosen_time(o, data);

            shown_name(o, data, o->short_names, name, sizeof(name));

            if((o->fat || o->short_names) && o->columns == 2)
            {
                cut_cells(name, 12, 0);

                char date[16], time[8];

                format_date(t->year, t->month, t->day, false, true, date, sizeof(date));
                format_time(t->hour, t->minute, -1, true, time, sizeof(time));
                snprintf(cell, sizeof(cell), "%-*s %9s %s %s", padded(name, 12), name,
                         is_directory(data) ? "<DIR>" : grouped_number(size_of(state, data), number, sizeof(number)),
                         date, time);
            }
            else if((o->fat || o->short_names) && o->columns == 4)
            {
                unsigned long long size = size_of(state, data);

                cut_cells(name, 12, 0);

                if(is_directory(data))
                    snprintf(number, sizeof(number), "<D>");
                else if(size < 1024 * 1024)
                    snprintf(number, sizeof(number), "%lluK", (size + 1023) / 1024);
                else if(size < 10ULL * 1024 * 1024)
                    snprintf(number, sizeof(number), "%llu.%lluM", size / (1024 * 1024),
                             size % (1024 * 1024) * 10 / (1024 * 1024));
                else
                    snprintf(number, sizeof(number), "%lluM", size / (1024 * 1024));

                snprintf(cell, sizeof(cell), "%-*s %5s", padded(name, 12), name, number);
            }
            else if(is_directory(data))
                snprintf(cell, sizeof(cell), "[%s]", name);
            else
                snprintf(cell, sizeof(cell), "%s", name);

            size_t used = strlen(row);

            if(cells < 64)
            {
                starts[cells]    = used;
                colours[cells++] = dir_colour_of(&state->colours, data);
            }

            snprintf(row + used, sizeof(row) - used, "%-*s", c + 1 < columns ? padded(cell, cell_width) : 0, cell);
        }

        // No blanks at the end of a row.
        size_t length = strlen(row);

        while(length && row[length - 1] == ' ') row[--length] = '\0';

        if(state->colours.normal < 0)
        {
            line(state, "%s", row);
            continue;
        }

        // Each cell in its colour, then the end of the row.
        for(int k = 0; k < cells && !state->stop; k++)
        {
            size_t from = starts[k], to = k + 1 < cells ? starts[k + 1] : length;

            if(from >= length) break;
            if(to > length) to = length;

            dos64_console_attribute(colours[k] >= 0 ? colours[k] : state->colours.normal);
            out_write(row + from, to - from);
            dos64_console_attribute(state->colours.normal);
        }

        line(state, "%s", "");
    }
}

// ----- Sorting

static const dir_options *sorting;

static const char *extension(const char *name)
{
    const char *dot = strrchr(name, '.');

    return dot && dot != name ? dot + 1 : "";
}

static int compare_times(const dos64_time *a, const dos64_time *b)
{
    long long x =
        (((((long long)a->year * 13 + a->month) * 32 + a->day) * 24 + a->hour) * 60 + a->minute) * 60 + a->second;
    long long y =
        (((((long long)b->year * 13 + b->month) * 32 + b->day) * 24 + b->hour) * 60 + b->minute) * 60 + b->second;

    return x < y ? -1 : x > y;
}

static int compare_entries(const void *left, const void *right)
{
    const dir_entry       *x = left, *y = right;
    const dos64_find_data *a = &x->data, *b = &y->data;
    bool                   ascii = strchr(sorting->order, 'a') || strchr(sorting->order, 'A');

    for(const char *key = sorting->order; *key; key++)
    {
        int order = 0;

        switch(tolower((unsigned char)*key))
        {
            case 'g':
                order = (int)is_directory(b) - (int)is_directory(a);
                break;
            case 'n':
                order = compare_file_names(a->name, b->name, ascii);
                break;
            case 'i':
                order = dos64_stricmp(x->description ? x->description : "", y->description ? y->description : "");
                break;
            case 'e':
                order = compare_file_names(extension(a->name), extension(b->name), ascii);
                break;
            case 's':
                order = a->info.size < b->info.size ? -1 : a->info.size > b->info.size;
                break;
            case 'd':
                order = compare_times(chosen_time(sorting, a), chosen_time(sorting, b));
                break;
            default:
                break;
        }

        if(isupper((unsigned char)*key)) order = -order;
        if(sorting->reverse_all) order = -order;
        if(order) return order;
    }

    return 0;
}

// ----- Directories

typedef struct
{
    dir_entry *items;
    size_t     count, capacity;
} entry_list;

static bool add_entry(entry_list *list, const dos64_find_data *data)
{
    if(list->count == list->capacity)
    {
        size_t     capacity = list->capacity ? list->capacity * 2 : 64;
        dir_entry *grown    = realloc(list->items, capacity * sizeof(*grown));

        if(!grown) return false;

        list->items    = grown;
        list->capacity = capacity;
    }

    list->items[list->count].data          = *data;
    list->items[list->count++].description = NULL;

    return true;
}

static bool matches_any(char **patterns, int count, const dos64_find_data *data)
{
    for(int i = 0; i < count; i++)
        if(shell_wildcard(patterns[i], data->name) ||
           (data->short_name[0] && shell_wildcard(patterns[i], data->short_name)))
            return true;

    return false;
}

static bool wanted(const dir_options *options, const dos64_find_data *data)
{
    bool dots = !strcmp(data->name, ".") || !strcmp(data->name, "..");

    // They are directories: a selection of attributes may leave them out, as XDIR's and MS-DOS's do.
    if(dots)
        return !options->hide_dots && !options->bare && !options->full &&
               (!options->selected || shell_attributes_match(&options->select, data->info.attributes));

    if(options->has_ranges && !ranges_match(&options->ranges, data)) return false;

    if(options->selected) return shell_attributes_match(&options->select, data->info.attributes);

    return !(data->info.attributes & (DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM));
}

static void show_header(dir_state *state, const char *directory, const char *patterns)
{
    if(state->options.bare || state->options.full || state->options.no_header) return;

    char full[PATH_BYTES];

    listed_path(directory, full, sizeof(full));

    size_t length = strlen(full);

    line(state, " Directory of  %s%s%s", full, length && full[length - 1] != '\\' ? "\\" : "", patterns);

    if(!state->options.summary) line(state, "%s", "");
}

static void show_totals(dir_state *state, const dir_totals *totals)
{
    char bytes[32], allocated[32];

    line(state, "%15s bytes in %llu %s and %llu %s    %s bytes allocated",
         grouped_number(totals->bytes, bytes, sizeof(bytes)), totals->files, totals->files == 1 ? "file" : "files",
         totals->directories, totals->directories == 1 ? "dir" : "dirs",
         grouped_number(totals->allocated, allocated, sizeof(allocated)));
}

/** Why the search of the first directory DIR lists failed, or 0. */
static int64_t first_failure;

/** Lists what @p patterns match in @p directory (ending with \ or :, or empty), then its subdirectories with /S. */
static void list_directory(dir_state *state, const char *directory, char **patterns, int count, const char *shown,
                           int depth)
{
    char            search[PATH_BYTES + 4];
    dos64_find_data data;
    entry_list      entries = {0}, subdirectories = {0};
    unsigned        all = DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM | DOS64_ATTR_DIRECTORY | DOS64_ATTR_READ_ONLY;

    snprintf(search, sizeof(search), "%s*", directory);

    // The directory's descriptions, when they are shown, selected by or sorted on.
    size_t descriptions_length = 0;
    char  *descriptions = shell.descriptions && (state->options.fat || state->options.by_description ||
                                                 strchr(state->options.order, 'i') || strchr(state->options.order, 'I'))
                              ? descriptions_load(directory, &descriptions_length)
                              : NULL;

    int64_t handle = dos64_find_first(file_passwords(search), all, &data);

    if(handle < 0 && !depth) first_failure = system_result(handle);

    if(handle >= 0)
    {
        do
        {
            bool dots                        = !strcmp(data.name, ".") || !strcmp(data.name, "..");
            char description[LINE_MAX_BYTES] = "";

            if(descriptions)
                shell_description_find(descriptions, descriptions_length, data.name, description, sizeof(description));

            if(state->options.by_description && !shell_wildcard(state->options.description, description)) continue;

            if(matches_any(patterns, count, &data) && wanted(&state->options, &data) && add_entry(&entries, &data) &&
               description[0])
                entries.items[entries.count - 1].description = strdup(description);

            if(state->options.recurse && !dots && is_directory(&data) &&
               (state->options.selected || !(data.info.attributes & DOS64_ATTR_HIDDEN)))
                add_entry(&subdirectories, &data);
        } while(dos64_find_next(handle, &data) >= 0);

        dos64_find_close(handle);
    }

    if(entries.count)
    {
        dir_totals totals = {0};

        sorting = &state->options;

        if(!strchr(state->options.order, 'u') && !strchr(state->options.order, 'U'))
            qsort(entries.items, entries.count, sizeof(dir_entry), compare_entries);

        // /U2 shows the grand total alone.
        bool headed = state->options.summary != 2;

        if(headed && state->any && !state->options.bare && !state->options.full && !state->options.no_header)
            line(state, "%s", "");

        state->any = true;

        if(headed) show_header(state, directory, shown);

        for(size_t i = 0; i < entries.count; i++)
        {
            const dos64_find_data *entry = &entries.items[i].data;

            if(is_directory(entry))
            {
                if(strcmp(entry->name, ".") && strcmp(entry->name, "..")) totals.directories++;
            }
            else
            {
                totals.files++;
                totals.bytes += entry->info.size;
                totals.allocated += state->cluster
                                        ? (entry->info.size + state->cluster - 1) / state->cluster * state->cluster
                                        : entry->info.size;
            }
        }

        if(!state->options.summary)
        {
            if(state->options.columns != 1 && !state->options.bare && !state->options.full)
                show_columns(state, entries.items, entries.count);
            else
                for(size_t i = 0; i < entries.count && !state->stop; i++)
                {
                    int colour = dir_colour_of(&state->colours, &entries.items[i].data);

                    if(colour >= 0) dos64_console_attribute(colour);

                    show_entry(state, directory, &entries.items[i].data, entries.items[i].description);

                    if(colour >= 0) dos64_console_attribute(state->colours.normal);
                }
        }

        if(!state->options.bare && !state->options.full && !state->options.no_footer && state->options.summary != 2)
            show_totals(state, &totals);

        state->grand.files += totals.files;
        state->grand.directories += totals.directories;
        state->grand.bytes += totals.bytes;
        state->grand.allocated += totals.allocated;
    }

    if(subdirectories.count)
    {
        sorting = &state->options;
        qsort(subdirectories.items, subdirectories.count, sizeof(dir_entry), compare_entries);
    }

    for(size_t i = 0; i < subdirectories.count && !state->stop && depth < 64; i++)
    {
        char below[PATH_BYTES];

        snprintf(below, sizeof(below), "%s%s\\", directory, subdirectories.items[i].data.name);
        list_directory(state, below, patterns, count, shown, depth + 1);
    }

    for(size_t i = 0; i < entries.count; i++) free(entries.items[i].description);

    free(descriptions);
    free(entries.items);
    free(subdirectories.items);
}

/** Lists one name, which may be an include list, a directory or a drive. */
static void list_name(dir_state *state, const char *name)
{
    char  directory[PATH_BYTES], whole[PATH_BYTES], list[LINE_MAX_BYTES];
    char *patterns[MAX_NAMES];
    int   count = 0;

    // An include list's parts, and DR-DOS's passwords after names, which the searches put back (D239).
    const char *at   = name;
    char       *part = list;

    list[0] = '\0';

    while(count < MAX_NAMES && (size_t)(part - list) < sizeof(list) &&
          file_part(&at, part, sizeof(list) - (size_t)(part - list)))
        if(*part)
        {
            patterns[count++] = part;
            part += strlen(part) + 1;
        }

    char       *first = count ? patterns[0] : list;
    const char *slash = strrchr(first, '\\');

    // The directory comes from the first name of an include list.
    size_t prefix = slash ? (size_t)(slash - first + 1) : (isalpha((unsigned char)first[0]) && first[1] == ':' ? 2 : 0);

    snprintf(directory, sizeof(directory), "%.*s", (int)prefix, first);

    if(!count) count = 1;

    patterns[0] = first + prefix;

    // A directory named alone means all of it.
    snprintf(whole, sizeof(whole), "%s%s", directory, patterns[0]);

    int64_t attributes =
        count == 1 && *patterns[0] && !shell_has_wildcards(whole) ? dos64_get_attributes(file_passwords(whole)) : -1;

    if((attributes >= 0 && (attributes & DOS64_ATTR_DIRECTORY)) || !strcmp(patterns[0], ".") ||
       !strcmp(patterns[0], ".."))
    {
        snprintf(directory, sizeof(directory), "%s\\", whole);
        patterns[0] = "*";
    }
    else if(!*patterns[0])
        patterns[0] = "*";

    // The volume, once for each name.
    int drive = isalpha((unsigned char)directory[0]) && directory[1] == ':' ? toupper((unsigned char)directory[0]) - 'A'
                                                                            : (int)dos64_get_drive();
    dos64_drive_info info;
    bool unc = (directory[0] == '\\' || directory[0] == '/') && (directory[1] == '\\' || directory[1] == '/');

    // A share named without a drive is no drive's: no drive's volume nor free space is told for it.
    bool known = !unc && dos64_get_drive_info(drive + 1, &info) >= 0;

    state->cluster = known ? info.cluster_size : 0;

    if(!state->options.bare && !state->options.full && !state->options.no_header)
    {
        if(state->any) line(state, "%s", "");

        if(known)
            line(state, " Volume in drive %c is %-12s   Serial number is %04X:%04X", 'A' + drive,
                 info.label[0] ? info.label : "unlabeled", (unsigned)(info.serial >> 16),
                 (unsigned)(info.serial & 0xFFFF));

        state->any = false;
    }

    char shown[LINE_MAX_BYTES] = "";

    for(int i = 0; i < count; i++)
    {
        size_t used = strlen(shown);

        snprintf(shown + used, sizeof(shown) - used, "%s%s", i ? ";" : "", patterns[i]);
    }

    dir_totals before = state->grand;

    state->grand  = (dir_totals){0};
    first_failure = 0;
    list_directory(state, directory, patterns, count, shown, 0);

    file_passwords_end();

    if(!state->any && !state->stop)
    {
        // A drive that is not there, or no longer after "Not ready reading drive" was failed, has no files to find.
        int drive = name[0] && name[1] == ':' ? toupper((unsigned char)name[0]) - 'A' : (int)dos64_get_drive();

        // A search that failed for another reason than finding nothing says why, as "Fail on INT 24" after a
        // critical error was failed, as DOS's DIR did.
        int         failure = (int)-first_failure;
        const char *text    = failure != DOS64_E_FILE_NOT_FOUND && failure != DOS64_E_PATH_NOT_FOUND &&
                                      failure != DOS64_E_NO_MORE_FILES && failure != DOS64_E_INVALID_PASSWORD
                                  ? error_text(failure)
                                  : NULL;

        char shown[LISTED_BYTES];

        listed_given_path(name, shown, sizeof(shown));

        if(!drive_there(drive))
            err_print("Invalid drive specification \"%c:\"\n", 'A' + drive);
        else if(text)
            err_print("%s \"%s\"\n", text, shown);
        else if(first_failure != -DOS64_E_INVALID_PASSWORD || !password_refused(name))
            err_print("File not found \"%s\"\n", shown);

        state->grand = before;
        return;
    }

    if(!state->options.bare && !state->options.full && !state->options.no_footer)
    {
        if(state->options.recurse && state->options.summary != 1)
        {
            char full[PATH_BYTES];

            if(!directory[0])
                listed_path(".", full, sizeof(full));
            else
                listed_path(directory, full, sizeof(full));

            line(state, "%s", "");
            line(state, "    Total for:  %s%s%s", full, full[strlen(full) - 1] == '\\' ? "" : "\\", shown);
            show_totals(state, &state->grand);
        }

        if(known)
        {
            char bytes[32];

            line(state, "%15s bytes free",
                 grouped_number(info.free_clusters * info.cluster_size, bytes, sizeof(bytes)));
        }
    }

    state->grand.files += before.files;
    state->grand.directories += before.directories;
    state->grand.bytes += before.bytes;
    state->grand.allocated += before.allocated;
}

// ----- Switches

static void defaults(dir_options *options)
{
    *options         = (dir_options){0};
    options->columns = 1;
    options->time    = 'w';
    snprintf(options->order, sizeof(options->order), "gn");
}

/** Reads one argument of switches, such as /2/p or /o:-d; false after saying why it is not valid. */
static bool read_switches(dir_options *o, const char *text)
{
    while(*text == '/')
    {
        text++;

        // /-X turns a switch off.
        bool off = *text == '-';

        if(off) text++;

        for(char c; (c = (char)toupper((unsigned char)*text)) && *text != '/'; text++) switch(c)
            {
                case '1':
                    o->columns = 1;
                    break;
                case '2':
                    o->columns = off ? 1 : 2;
                    break;
                case '4':
                    o->columns = off ? 1 : 4;
                    break;
                case 'W':
                    o->columns = off ? 1 : 0;
                    break;
                case 'A':
                {
                    const char *start = text + 1 + (text[1] == ':');
                    size_t      n     = strcspn(start, "/");
                    char        spec[16];

                    snprintf(spec, sizeof(spec), "%.*s", (int)n, start);

                    if(!shell_attribute_select(spec, &o->select))
                    {
                        err_print("Invalid attribute \"%s\"\n", spec);
                        return false;
                    }

                    o->selected = !off;
                    text        = start + n - 1;
                    break;
                }
                case 'O':
                {
                    const char *start = text + 1 + (text[1] == ':');
                    size_t      n     = strcspn(start, "/");
                    size_t      k     = 0;
                    bool        minus = false;

                    o->ordered     = true;
                    o->reverse_all = false;

                    for(size_t i = 0; i < n; i++)
                    {
                        char key = (char)tolower((unsigned char)start[i]);

                        if(key == '-')
                            minus = true;
                        else if(key == 'r')
                            o->reverse_all = true;
                        else if(strchr("acdeginsu", key) && k + 1 < sizeof(o->order))
                        {
                            o->order[k++] = minus ? (char)toupper((unsigned char)key) : key;
                            minus         = false;
                        }
                        else
                        {
                            err_print("Invalid sort order \"%.*s\"\n", (int)n, start);
                            return false;
                        }
                    }

                    // Names are the last key, unless sorting is turned off.
                    if(k + 1 < sizeof(o->order) && !strchr(o->order, 'u')) o->order[k++] = 'n';

                    o->order[k] = '\0';
                    text        = start + n - 1;
                    break;
                }
                case 'T':
                    if(text[1] == ':' && strchr("aAcCwW", text[2]) && text[2])
                    {
                        o->time = (char)tolower((unsigned char)text[2]);
                        text += 2;
                    }
                    else
                        o->attributes = !off;
                    break;
                case 'U':
                    o->summary = off ? 0 : text[1] == '1' || text[1] == '2' ? text[1] - '0' : 3;

                    if(text[1] == '1' || text[1] == '2') text++;
                    break;
                case 'C':
                    while(text[1] == 'h' || text[1] == 'H' || text[1] == 'p' || text[1] == 'P') text++;
                    break;
                case 'B':
                    o->bare = !off;
                    break;
                case 'E':
                    o->upper = !off;
                    break;
                case 'F':
                    o->full = !off;
                    break;
                case 'G':
                    o->allocated = !off;
                    break;
                case 'H':
                    o->hide_dots = !off;
                    break;
                case 'K':
                    o->no_header = !off;
                    break;
                case 'L':
                    o->lower = !off;
                    break;
                case 'M':
                    o->no_footer = !off;
                    break;
                case 'N':
                    defaults(o);
                    break;
                case 'P':
                    o->pause = !off;
                    break;
                case 'S':
                    o->recurse = !off;
                    break;
                case 'V':
                    o->vertical = !off;
                    break;
                case 'X':
                    o->short_names = !off;
                    break;
                case 'Y':
                    o->checksums = !off;
                    break;
                case 'Z':
                    o->fat = !off;
                    break;
                case 'D':
                    o->no_colours = !off;
                    break;
                case 'J':
                case 'R':
                    break;
                case 'I':
                    o->by_description = !off;
                    snprintf(o->description, sizeof(o->description), "%s", text + 1);
                    text += strlen(text) - 1;
                    break;
                default:
                    err_print("Invalid parameter \"/%c\"\n", *text);
                    return false;
            }
    }

    return true;
}

static int cmd_dir(const char *arguments)
{
    char      storage[LINE_MAX_BYTES], text[LINE_MAX_BYTES];
    char     *argv[MAX_NAMES];
    dir_state state = {0};
    int       names = 0;

    defaults(&state.options);
    follow_console_cells();

    if(!ranges_strip(arguments, text, sizeof(text), &state.options.ranges, &state.options.has_ranges)) return 1;

    state.colours.normal = -1;

    int argc = split_arguments(text, storage, sizeof(storage), argv, MAX_NAMES, true);

    // As in 4DOS, the switches apply to every name, wherever they are on the line, in the order written.
    for(int i = 0; i < argc; i++)
        if(argv[i][0] == '/' && !read_switches(&state.options, argv[i])) return 1;

    // DR-DOS's XDIR selections, +HR -S, are not names: they add to /A's.
    bool signs[MAX_NAMES] = {false};

    for(int i = 0; i < argc; i++)
        if(argv[i][0] != '/' && shell_attribute_signs(argv[i], &state.options.select))
            signs[i] = state.options.selected = true;

    for(int i = 0; i < argc && !state.stop; i++)
    {
        if(argv[i][0] == '/' || signs[i]) continue;

        state.page = (pager){state.options.pause, 0, 0};
        dir_colours_read(&state.colours, state.options.no_colours);
        list_name(&state, argv[i]);
        names++;
    }

    if(!names)
    {
        state.page = (pager){state.options.pause, 0, 0};
        dir_colours_read(&state.colours, state.options.no_colours);
        list_name(&state, "*");
    }

    if(state.options.checksums && !state.options.bare && !state.options.full && !state.options.no_footer)
        line(&state, "    Master checksum: %04X", state.master);

    return state.any ? 0 : 2;
}

const builtin dir_builtins[] = {
    {"DIR", cmd_dir},
    { NULL,    NULL},
};