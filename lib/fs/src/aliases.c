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
 * @file aliases.c
 * @brief Short names for the entries of filesystems that have none on disk.
 */

#include <base/string.h>

#include "aliases.h"

static bool taken(void *context, const uint8_t name[FS_SHORT_NAME])
{
    const fs_alias_list *list = context;

    for(uint32_t i = 0; i < list->count; i++)
        if(!base_memcmp(list->names + (size_t)i * FS_SHORT_NAME, name, FS_SHORT_NAME)) return true;

    return false;
}

fs_status fs_alias_give(fs_alias_list *list, const fs_device *device, fs_entry *entry, const char *candidate)
{
    uint8_t name[FS_SHORT_NAME];

    if(entry->name[0] == '.' && (!entry->name[1] || (entry->name[1] == '.' && !entry->name[2]))) return FS_OK;

    if((!fs_short_name_parse(candidate, device->codepage, name) || taken(list, name)) &&
       !fs_alias_make(entry->name, device->codepage, taken, list, name))
        return FS_OK;

    if(list->count == list->capacity)
    {
        uint32_t capacity = list->capacity ? list->capacity * 2 : 32;
        uint8_t *names    = device->allocate((size_t)capacity * FS_SHORT_NAME);

        if(!names) return FS_NO_MEMORY;

        if(list->names)
        {
            base_memcpy(names, list->names, (size_t)list->count * FS_SHORT_NAME);
            device->free(list->names);
        }

        list->names    = names;
        list->capacity = capacity;
    }

    base_memcpy(list->names + (size_t)list->count++ * FS_SHORT_NAME, name, FS_SHORT_NAME);
    fs_short_name_format(name, device->codepage, entry->short_name, sizeof(entry->short_name));

    return FS_OK;
}

void fs_alias_list_free(fs_alias_list *list, const fs_device *device)
{
    if(list->names) device->free(list->names);

    list->names    = NULL;
    list->count    = 0;
    list->capacity = 0;
}