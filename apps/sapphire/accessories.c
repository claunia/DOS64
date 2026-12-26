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
 * @file accessories.c
 * @brief The accessories SAPPHIRE finds at start-up: the pure list and name logic (D402).
 *
 * No syscalls here, so the host unit tests link this file; the directory scan that needs
 * dos64_find_* is accessories_scan.c.
 */

#include <stdio.h>
#include <string.h>

#include <dos64/syscalls.h>

#include "accessories.h"

/* The accessories SAPPHIRE found as it started. */
accessories_list host_accessories;

void accessories_clear(accessories_list *list)
{
    if(!list) return;

    memset(list, 0, sizeof(*list));
}

bool accessories_add(accessories_list *list, const char *name)
{
    if(!list || !name) return false;
    if(list->count >= ACCESSORIES_MAX) return false;
    if(strlen(name) >= ACCESSORY_NAME_MAX) return false;

    snprintf(list->names[list->count], ACCESSORY_NAME_MAX, "%s", name);
    list->count++;
    return true;
}

bool accessory_name_is(const char *name)
{
    if(!name) return false;

    size_t len = strlen(name);

    /* ".ACC" itself, or a name too short to hold a character before the dot, is not an accessory. */
    if(len < 5) return false;

    const char *ext = name + len - 4;

    return (ext[0] == '.') && (ext[1] == 'A' || ext[1] == 'a') && (ext[2] == 'C' || ext[2] == 'c') &&
           (ext[3] == 'C' || ext[3] == 'c');
}

bool accessory_file_ok(const char *name, unsigned attributes)
{
    if(!name || !accessory_name_is(name)) return false;

    /* "." and ".." never end in .ACC, but a directory named alike must not be offered. */
    if(attributes & (DOS64_ATTR_DIRECTORY | DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM | DOS64_ATTR_VOLUME))
        return false;

    return true;
}
