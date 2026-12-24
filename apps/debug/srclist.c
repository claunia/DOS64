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
 * @file srclist.c
 * @brief DEBUG's .SRC (D379): the source lines around where the program stopped, or around a place, with their
 * numbers, the line of the frame chosen and the breakpoints marked; repeated, it lists the lines after, as U does.
 *
 * Each line is written as "MB nnnnn  text": M is > on the line of the frame chosen, B * on a line with an enabled
 * breakpoint and - on one whose breakpoints are all disabled. The file is found as a stop's line is, by srcpos.c.
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "srclist.h"
#include "srcpos.h"

#define TEXT_SIZE 512

static const char *skip(const char *p)
{
    while(*p == ' ' || *p == '\t') p++;

    return p;
}

static bool same_path(const char *a, const char *b)
{
    if(!a || !b) return false;

    for(; *a && *b; a++, b++)
    {
        bool slashes = (*a == '/' || *a == '\\') && (*b == '/' || *b == '\\');

        if(!slashes && toupper((unsigned char)*a) != toupper((unsigned char)*b)) return false;
    }

    return !*a && !*b;
}

/** The breakpoints' mark of line @p line of @p path: '*' for an enabled one, '-' when all there are disabled. */
static char break_mark(const src_session *session, const bp_table *table, const char *path, uint32_t line)
{
    char mark = ' ';

    for(unsigned i = 0; table && i < BP_MAX; i++)
    {
        const breakpoint *b = &table->list[i];

        if(!b->number) continue;

        for(size_t a = 0; a < b->address_count; a++)
        {
            src_position at;

            src_position_of(session, b->addresses[a], &at);

            if(!at.has_line || at.line.line != line || !same_path(at.line.file, path)) continue;
            if(b->enabled) return '*';

            mark = '-';
        }
    }

    return mark;
}

/** Lists from line @p first of @p path; false when the file has no such line. */
static bool list(src_listing *listing, const src_session *session, const bp_table *table, const src_here *here,
                 const char *path, uint32_t first, FILE *out)
{
    FILE *file = src_open_source(session, path);

    if(!file)
    {
        fprintf(out, "Source file not found: %s\n", path);
        return false;
    }

    char     text[TEXT_SIZE];
    uint32_t number = 1, last = first + SRC_LIST_LINES - 1, shown = 0;
    bool     start = true;  ///< The buffer holds the start of a line.

    while(number <= last && fgets(text, sizeof(text), file))
    {
        size_t length = strlen(text);
        bool   whole  = length && text[length - 1] == '\n';

        // A line longer than the buffer is read in pieces, and shown by its first.
        if(start && number >= first)
        {
            text[strcspn(text, "\r\n")] = '\0';
            fprintf(out, "%c%c%5u  %s\n", here && number == here->line && same_path(here->file, path) ? '>' : ' ',
                    break_mark(session, table, path, number), (unsigned)number, text);
            shown++;
        }

        start = whole;

        if(whole) number++;
    }

    fclose(file);

    if(!shown)
    {
        fprintf(out, "No more lines\n");
        return false;
    }

    if(path != listing->path) snprintf(listing->path, sizeof(listing->path), "%s", path);
    listing->next = first + shown;
    return true;
}

/** The first line to list around @p line: it, after the lines before it. */
static uint32_t around(uint32_t line) { return line > SRC_LIST_LINES / 2 ? line - SRC_LIST_LINES / 2 : 1; }

/** file:line, with the file's name in @p file and the line in @p line. */
static bool file_line(const char *text, size_t length, char *file, size_t size, uint32_t *line)
{
    size_t colon = length;

    while(colon && text[colon - 1] != ':') colon--;

    if(!colon || colon == length || colon - 1 >= size || colon == 1) return false;

    for(size_t i = colon; i < length; i++)
        if(!isdigit((unsigned char)text[i])) return false;

    memcpy(file, text, colon - 1);
    file[colon - 1] = '\0';
    *line           = (uint32_t)strtoul(text + colon, NULL, 10);
    return *line != 0;
}

/** The full path of the source file @p name in the images' debugging information, else @p name itself. */
static const char *source_path(const src_session *session, const char *name)
{
    for(size_t i = 0; i < session->count; i++)
    {
        const char *path = dbg_file_named(&session->images[i].info, name);

        if(path) return path;
    }

    return name;
}

bool src_list_command(src_listing *listing, const src_session *session, const bp_table *table, const src_here *here,
                      const char *args, FILE *out)
{
    args = skip(args);

    size_t length = strlen(args);

    while(length && (args[length - 1] == ' ' || args[length - 1] == '\t')) length--;

    if(!length)
    {
        // Again: the lines after, while the program is where they were listed for.
        if(listing->next && listing->at == here->address)
        {
            list(listing, session, table, here, listing->path, listing->next, out);
            return true;
        }

        if(!here->address)
            fprintf(out, "No program loaded\n");
        else if(!here->file)
            fprintf(out, "No source line there\n");
        else if(list(listing, session, table, here, here->file, around(here->line), out))
            listing->at = here->address;

        return true;
    }

    char     text[TEXT_SIZE], file[TEXT_SIZE];
    uint32_t line;

    if(length >= sizeof(text)) return false;

    memcpy(text, args, length);
    text[length] = '\0';

    if(file_line(text, length, file, sizeof(file), &line))
    {
        if(list(listing, session, table, here, source_path(session, file), around(line), out))
            listing->at = here->address;

        return true;
    }

    // An address, as C writes numbers, or a function's or variable's name: the line it starts at.
    uint64_t address;

    if(isdigit((unsigned char)text[0]))
    {
        char *end;

        address = strtoull(text, &end, 0);

        if(*end) return false;
    }
    else if(!src_resolve_entry(session, text, length, &address))
    {
        fprintf(out, "No symbol of that name\n");
        return true;
    }

    src_position at;

    src_position_of(session, address, &at);

    if(!at.has_line || !at.line.file)
        fprintf(out, "No source line there\n");
    else if(list(listing, session, table, here, at.line.file, around(at.line.line), out))
        listing->at = here->address;

    return true;
}