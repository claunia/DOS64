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
 * @file selector_scan.c
 * @brief Scans a directory for the host's file selector (D402).
 *
 * Needs dos64_find_*, so the host unit tests leave this file out and exercise selector.c's pure
 * logic instead; the scan itself is verified in a booted VM. The attribute mask follows MAXVIEW's
 * fs_folder(): the directory, read-only and archive classes, with the entries filtered manually.
 */

#include <stdio.h>
#include <string.h>

#include <dos64.h>

#include "selector.h"

int selector_scan(const char *dir, const char *pattern, selector_entry *entries, int max)
{
    if(!dir || !*dir || !entries || max <= 0) return 0;

    char pattern_path[1024];
    snprintf(pattern_path, sizeof(pattern_path), "%s\\*", dir);

    dos64_find_data data;
    int64_t search = dos64_find_first(pattern_path,
                                       DOS64_ATTR_DIRECTORY | DOS64_ATTR_READ_ONLY | DOS64_ATTR_ARCHIVE, &data);

    /* An empty directory, or one that cannot be read: no entries, as MAXVIEW's folder listing. */
    if(search < 0) return 0;

    int count = 0;

    do
    {
        unsigned attributes = data.info.attributes;

        if(!strcmp(data.name, ".") || !strcmp(data.name, "..")) continue;
        if(attributes & (DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM | DOS64_ATTR_VOLUME)) continue;

        bool is_dir = (attributes & DOS64_ATTR_DIRECTORY) != 0;

        /* The wildcard picks the files; every directory is shown, to navigate into. */
        if(!is_dir && !selector_name_matches(pattern, data.name)) continue;

        if(count >= max) break;

        snprintf(entries[count].name, SELECTOR_NAME_MAX, "%s", data.name);
        entries[count].is_dir = is_dir;
        count++;
    } while(dos64_find_next(search, &data) >= 0);

    dos64_find_close(search);
    return count;
}
