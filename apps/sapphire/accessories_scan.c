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
 * @file accessories_scan.c
 * @brief Scans the Sapphire directory for .ACC files, as SAPPHIRE starts (D402).
 *
 * Needs dos64_find_*, so the host unit tests leave this file out and exercise accessories.c's pure
 * logic instead; the scan itself is verified in a booted VM. The attribute mask follows MAXVIEW's
 * fs_folder(): the read-only and archive classes, with the entries filtered manually.
 */

#include <stdio.h>

#include <dos64.h>

#include "accessories.h"

int accessories_scan(const char *dir, accessories_list *list)
{
    if(!list) return 0;

    accessories_clear(list);

    if(!dir || !*dir) return 0;

    char pattern[1024];
    snprintf(pattern, sizeof(pattern), "%s\\*.ACC", dir);

    dos64_find_data data;
    int64_t search = dos64_find_first(pattern, DOS64_ATTR_READ_ONLY | DOS64_ATTR_ARCHIVE, &data);

    /* No accessories, or a directory that cannot be read: none are offered, as MAXVIEW's folder
     * listing treats an empty folder. */
    if(search < 0) return 0;

    do
    {
        if(accessory_file_ok(data.name, data.info.attributes))
            accessories_add(list, data.name);
    } while(dos64_find_next(search, &data) >= 0);

    dos64_find_close(search);
    return list->count;
}
