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
 * @file fdnpkg.c
 * @brief FreeDOS's FDNPKG.CFG: the repositories its REPO lines name.
 *
 * FDNPKG.CFG, as FreeDOS's repositories publish it, holds settings one to a line, "keyword value", with # beginning a
 * comment; each "REPO location" line names a repository, one group of packages, as
 * http://www.ibiblio.org/pub/micro/pc-stuff/freedos/files/repositories/1.3/base.
 */

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "fdnpkg.h"

static bool blank(char c) { return c == ' ' || c == '\t'; }

static char upper(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }

int fdnpkg_repositories(const char *text, char *locations, size_t size, int most)
{
    int count = 0;

    for(const char *at = text; *at && count < most;)
    {
        const char *end  = strpbrk(at, "\r\n");
        const char *stop = end ? end : at + strlen(at);
        const char *p    = at;

        at = *stop ? stop + 1 : stop;

        while(p < stop && blank(*p)) p++;

        // The keyword, then at least one blank.
        if(stop - p < 5 || upper(p[0]) != 'R' || upper(p[1]) != 'E' || upper(p[2]) != 'P' || upper(p[3]) != 'O' ||
           !blank(p[4]))
            continue;

        p += 4;

        while(p < stop && blank(*p)) p++;

        const char *last = p;

        // The location ends at a blank or a comment, and without its separator.
        while(last < stop && !blank(*last) && *last != '#') last++;

        while(last > p && (last[-1] == '/' || last[-1] == '\\')) last--;

        size_t length = (size_t)(last - p);

        if(!length || length >= size) continue;

        char *out = locations + (size_t)count * size;

        memcpy(out, p, length);
        out[length] = '\0';
        count++;
    }

    return count;
}

void fdnpkg_repository_name(const char *prefix, const char *location, char *name, size_t size)
{
    const char *last = location;

    for(const char *p = location; *p; p++)
        if((*p == '/' || *p == '\\') && p[1]) last = p + 1;

    int n = snprintf(name, size, "%s-%s", prefix, last);

    for(int i = 0; i < n && (size_t)i < size; i++) name[i] = upper(name[i]);
}