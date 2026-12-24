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
 * @file srcpos.c
 * @brief Where an address is in the program's source, for DEBUG's stepping and stops: its line, its function and the
 * calls inlined there, when a step by line stops, and the line's text.
 */

#include <stdlib.h>
#include <string.h>

#include "srcpos.h"

#define TEXT_SIZE 512

// ----- Positions

void src_position_of(const src_session *session, uint64_t address, src_position *out)
{
    memset(out, 0, sizeof(*out));
    out->image = src_image_at(session, address);

    if(!out->image || !out->image->info.has_dwarf) return;

    uint64_t linked = address - out->image->bias;

    out->function = dbg_function_at(&out->image->info, linked);
    out->has_line = dbg_line_at(&out->image->info, linked, &out->line);
}

static bool same_file(const char *a, const char *b) { return a == b || (a && b && !strcmp(a, b)); }

bool src_stops_at(const src_position *from, uint64_t address, const src_position *to)
{
    if(!to->has_line || !to->image) return false;
    if(to->line.address != address - to->image->bias || !(to->line.flags & DBG_ROW_STMT)) return false;

    return !from->has_line || to->line.line != from->line.line || !same_file(to->line.file, from->line.file);
}

bool src_inlined_into(const dbg_info *info, const dbg_function *function, const dbg_function *outer)
{
    if(!function || !outer || function == outer) return false;

    for(const dbg_function *f = function; f->inlined && f->parent != DBG_NONE;)
    {
        f = &info->functions[f->parent];

        if(f == outer) return true;
    }

    return false;
}

// ----- Showing the source

/** Opens the source file @p path: as it is, else its name beside the program, else in the current directory. */
static FILE *open_source(const src_session *session, const char *path)
{
    FILE *file = fopen(path, "r");

    if(file) return file;

    const char *name = path;

    for(const char *c = path; *c; c++)
        if(*c == '/' || *c == '\\') name = c + 1;

    if(session->count)
    {
        const char *program = session->images[0].path;
        const char *slash   = NULL;
        char        beside[SRC_PATH_SIZE * 2];

        for(const char *c = program; *c; c++)
            if(*c == '/' || *c == '\\') slash = c;

        if(slash)
        {
            snprintf(beside, sizeof(beside), "%.*s%s", (int)(slash - program + 1), program, name);
            file = fopen(beside, "r");

            if(file) return file;
        }
    }

    return fopen(name, "r");
}

static void show_text(const src_session *session, const char *path, uint32_t line, FILE *out)
{
    FILE *file = path ? open_source(session, path) : NULL;

    if(!file) return;

    char     text[TEXT_SIZE];
    uint32_t number = 1;

    while(fgets(text, sizeof(text), file))
    {
        size_t length = strlen(text);
        bool   whole  = length && text[length - 1] == '\n';

        if(number == line)
        {
            text[strcspn(text, "\r\n")] = '\0';
            fprintf(out, "%5u  %s\n", (unsigned)line, text);
            break;
        }

        // A line longer than the buffer is read in pieces.
        if(whole) number++;
    }

    fclose(file);
}

void src_show(const src_session *session, uint64_t address, FILE *out)
{
    src_position at;
    char         name[TEXT_SIZE];

    src_position_of(session, address, &at);
    fprintf(out, "%016llX", (unsigned long long)address);

    if(src_symbolize(session, address, name, sizeof(name))) fprintf(out, "  %s", name);

    if(!at.has_line)
    {
        fprintf(out, "  no source line\n");
        return;
    }

    fprintf(out, "  %s:%u\n", at.line.file ? at.line.file : "?", (unsigned)at.line.line);

    // The calls inlined there, innermost first.
    const dbg_info *info = &at.image->info;

    for(const dbg_function *f = at.function; f && f->inlined;)
    {
        const dbg_function *outer = f->parent != DBG_NONE ? &info->functions[f->parent] : NULL;

        fprintf(out, "                  in %s, inlined into %s\n", f->display_name ? f->display_name : "?",
                outer && outer->display_name ? outer->display_name : "?");
        f = outer;
    }

    show_text(session, at.line.file, at.line.line, out);
}