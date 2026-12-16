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
 * @file dict.c
 * @brief Reading the input methods' dictionaries.
 */

#include <ime/dict.h>

static uint32_t read32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

bool ime_dict_open(ime_dict *dict, const void *data, size_t size)
{
    static const char magic[] = IME_DICT_MAGIC;
    const uint8_t    *bytes   = data;

    if(!data || size < IME_DICT_HEADER_SIZE + 2) return false;

    for(int i = 0; i < 8; i++)
        if(bytes[i] != (uint8_t)magic[i]) return false;

    uint32_t count = read32(bytes + 12), index = read32(bytes + 16);

    if((bytes[8] | bytes[9] << 8) != IME_DICT_VERSION || read32(bytes + 20) != size) return false;

    // The entries are found through the index, and every string ends before the two NULs at the end of the file.
    if(index < IME_DICT_HEADER_SIZE || index > size || count > (size - index) / 4 || bytes[size - 1] || bytes[size - 2])
        return false;

    for(uint32_t i = 0; i < count; i++)
        if(read32(bytes + index + i * 4) >= size - 2) return false;

    dict->data     = bytes;
    dict->size     = size;
    dict->count    = count;
    dict->index    = index;
    dict->language = (uint16_t)(bytes[10] | bytes[11] << 8);

    return true;
}

/** Compares the reading of entry @p entry with @p length bytes at @p reading, as their bytes. */
static int compare(const ime_dict *dict, uint32_t entry, const char *reading, size_t length)
{
    const uint8_t *at = dict->data + read32(dict->data + dict->index + entry * 4);

    for(size_t i = 0; i < length; i++, at++)
    {
        uint8_t wanted = (uint8_t)reading[i];

        if(*at != wanted) return *at < wanted ? -1 : 1;
    }

    return *at ? 1 : 0;
}

const char *ime_dict_find(const ime_dict *dict, const char *reading, size_t length)
{
    if(!dict || !dict->data || !length) return NULL;

    uint32_t low = 0, high = dict->count;

    while(low < high)
    {
        uint32_t middle = low + (high - low) / 2;
        int      order  = compare(dict, middle, reading, length);

        if(!order)
        {
            const char *at = (const char *)dict->data + read32(dict->data + dict->index + middle * 4) + length + 1;

            return *at ? at : NULL;
        }

        if(order < 0)
            low = middle + 1;
        else
            high = middle;
    }

    return NULL;
}

const char *ime_dict_next(const char *candidate)
{
    while(*candidate) candidate++;

    candidate++;

    return *candidate ? candidate : NULL;
}