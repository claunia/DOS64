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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file sapphire.c
 * @brief CONFIGURE's Sapphire subject: the display scale kept in SAPPHIRE.INI (D269, D409).
 *
 * The Control Panel owns Sapphire's theme and resolution. CONFIGURE keeps only the scale, read and written with
 * SAPPHIRE.EXE's exact key recognition: Scale= and scale= after leading blanks, in 512-byte fgets() chunks. Every
 * recognized duplicate is removed when a new choice is written; every other line is kept.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "configure.h"

#define SCALE_CHUNK 511 /* fgets() reads at most 511 bytes into SAPPHIRE's 512-byte line buffer. */

/** Whether one reader chunk starts a Scale key, copying its trimmed value to @p value. */
static bool scale_key(const char *line, size_t length, char *value, size_t size)
{
    size_t start = 0, end = length;

    while(start < end && (line[start] == ' ' || line[start] == '\t')) start++;

    while(end > start &&
          (line[end - 1] == '\r' || line[end - 1] == '\n' || line[end - 1] == ' ' || line[end - 1] == '\t'))
        end--;

    if(start == end || line[start] == ';' || line[start] == '#' || end - start < 6 ||
       (strncmp(line + start, "Scale=", 6) && strncmp(line + start, "scale=", 6)) || !size)
        return false;

    size_t at = start + 6;

    while(at < end && (line[at] == ' ' || line[at] == '\t')) at++;

    size_t used = end - at;

    if(used >= size) used = size - 1;

    memcpy(value, line + at, used);
    value[used] = 0;
    return true;
}

/**
 * Whether a physical line has a Scale key in any of the chunks SAPPHIRE's fgets() would read from it. When @p scale
 * is given, every nonempty value updates it, so the last one wins; an empty value leaves the preceding setting.
 */
static bool scale_line(const char *line, int *scale)
{
    size_t length = strlen(line);
    bool   found  = false;

    for(size_t at = 0; at < length; at += SCALE_CHUNK)
    {
        size_t chunk = length - at;
        char   value[512];

        if(chunk > SCALE_CHUNK) chunk = SCALE_CHUNK;

        if(scale_key(line + at, chunk, value, sizeof(value)))
        {
            found = true;

            if(scale && *value) *scale = atoi(value);
        }
    }

    return found;
}

int configure_scale_read(const config_text *text)
{
    int scale = 0;

    for(size_t i = 0; i < text->count; i++) scale_line(text->lines[i], &scale);

    return scale;
}

void configure_scale_write(config_text *text, int scale)
{
    for(size_t i = text->count; i-- > 0;)
        if(scale_line(text->lines[i], NULL)) config_text_remove(text, i, i + 1);

    char line[64];

    snprintf(line, sizeof(line), "Scale=%d", scale);
    config_text_append(text, line);
}

static struct
{
    int      current;
    unsigned selected, was;
    char     custom[32];
} c;

static void read(void)
{
    c.current  = configure_scale_read(configure_original(FILE_SAPPHIRE));
    c.selected = c.current > 4 ? 5 : c.current > 0 ? (unsigned)c.current : 0;
    c.was      = c.selected;

    if(c.current > 4) snprintf(c.custom, sizeof(c.custom), "Current value (%d)", c.current);
}

static int scale_page(bool first)
{
    static const char *const standard[] = {
        "&Automatic (0)", "&1 display pixel", "&2 display pixels", "&3 display pixels", "&4 display pixels",
    };
    const char *choices[6];
    unsigned    count = c.current > 4 ? 6 : 5;

    for(unsigned i = 0; i < 5; i++) choices[i] = standard[i];

    if(count == 6) choices[5] = c.custom;

    char explanation[512];

    snprintf(explanation, sizeof(explanation),
             "Sapphire's display scale, kept as Scale= in SAPPHIRE.INI. Automatic (0) chooses it from the display's "
             "size and EDID; 1 to 4 set the display pixels per Sapphire pixel. The change takes effect when "
             "SAPPHIRE starts again.");

    return configure_choice_page("Scale", explanation, "Display pixels per Sapphire pixel:", choices, count,
                                 &c.selected, first);
}

static void apply(void)
{
    if(c.selected == c.was) return;

    configure_scale_write(configure_text(FILE_SAPPHIRE), c.selected < 5 ? (int)c.selected : c.current);
}

static const configure_page pages[] = {
    {"Scale", scale_page, NULL},
};

const configure_subject configure_sapphire = {"Sapphire", read, apply, pages, sizeof(pages) / sizeof(pages[0])};