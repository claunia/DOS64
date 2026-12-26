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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file peicon.c
 * @brief Reads the .icon section of a PE file, to show a program's icon in the file manager (D344).
 *
 * Parses the PE header, finds the .icon section, walks its directory and loads
 * every icon entry (SVG and PNG). The best icon for a requested size is chosen
 * by pe_icon_select(): a PNG of the exact size, then an SVG, then the nearest
 * PNG scaled.
 */

#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#include "peicon.h"

/* PE structures, packed. */
#pragma pack(push, 1)

typedef struct
{
    uint8_t  magic[2];       /* "MZ" */
    uint8_t  pad[58];
    uint32_t pe_offset;      /* Offset of the PE header. */
} dos_header_t;

typedef struct
{
    uint8_t  signature[4];   /* "PE\0\0" */
    uint16_t machine;
    uint16_t num_sections;
    uint32_t timestamp;
    uint32_t symbol_table_offset;
    uint32_t num_symbols;
    uint16_t optional_header_size;
    uint16_t characteristics;
} pe_header_t;

typedef struct
{
    uint8_t name[8];
    uint32_t virtual_size;
    uint32_t virtual_address;
    uint32_t raw_size;
    uint32_t raw_offset;
    uint8_t  pad[16];
} section_header_t;

typedef struct
{
    uint8_t  signature[4];   /* "ICON" */
    uint16_t version;
    uint16_t count;
} icon_header_t;

typedef struct
{
    uint16_t number;
    uint16_t kind;           /* 1 = SVG, 2 = PNG. */
    uint16_t width;
    uint16_t height;
    uint32_t offset;
    uint32_t size;
} icon_entry_t;

#pragma pack(pop)

bool pe_icon_load(const char *path, pe_icon_set *set)
{
    if(!path || !set) return false;

    memset(set, 0, sizeof(*set));

    int64_t fd = dos64_open(path, DOS64_OPEN_READ, 0);
    if(fd < 0) return false;

    bool ok = false;

    dos_header_t dos;
    if(dos64_read(fd, &dos, sizeof(dos)) != sizeof(dos)) goto done;
    if(dos.magic[0] != 'M' || dos.magic[1] != 'Z') goto done;

    if(dos64_seek(fd, dos.pe_offset, DOS64_SEEK_SET) < 0) goto done;

    pe_header_t pe;
    if(dos64_read(fd, &pe, sizeof(pe)) != sizeof(pe)) goto done;
    if(memcmp(pe.signature, "PE\0\0", 4) != 0) goto done;

    if(dos64_seek(fd, pe.optional_header_size, DOS64_SEEK_CURRENT) < 0) goto done;

    for(int i = 0; i < pe.num_sections; i++)
    {
        section_header_t sh;
        if(dos64_read(fd, &sh, sizeof(sh)) != sizeof(sh)) goto done;

        if(memcmp(sh.name, ".icon", 5) != 0) continue;

        if(sh.raw_size < sizeof(icon_header_t)) goto done;
        if(sh.raw_size > 256 * 1024) goto done;  /* Sanity limit. */

        uint8_t *section = malloc(sh.raw_size);
        if(!section) goto done;

        if(dos64_seek(fd, sh.raw_offset, DOS64_SEEK_SET) < 0)
        {
            free(section);
            goto done;
        }

        if(dos64_read(fd, section, sh.raw_size) != sh.raw_size)
        {
            free(section);
            goto done;
        }

        icon_header_t *ih = (icon_header_t *)section;
        if(memcmp(ih->signature, "ICON", 4) != 0 || ih->version != 1)
        {
            free(section);
            goto done;
        }

        size_t entries_available = (sh.raw_size - sizeof(icon_header_t)) / sizeof(icon_entry_t);
        size_t count = ih->count < entries_available ? ih->count : entries_available;

        icon_entry_t *entries = (icon_entry_t *)(section + sizeof(icon_header_t));

        for(size_t j = 0; j < count && set->count < 8; j++)
        {
            if(entries[j].kind != PE_ICON_KIND_SVG && entries[j].kind != PE_ICON_KIND_PNG) continue;
            if(entries[j].offset + entries[j].size > sh.raw_size) continue;
            if(entries[j].size == 0 || entries[j].size > 256 * 1024) continue;

            pe_icon_entry *e = &set->entries[set->count];
            e->kind   = entries[j].kind;
            e->width  = entries[j].width;
            e->height = entries[j].height;
            e->size   = (int)entries[j].size;
            e->data   = malloc(entries[j].size);

            if(!e->data) continue;

            memcpy(e->data, section + entries[j].offset, entries[j].size);
            set->count++;
            ok = true;
        }

        free(section);
        goto done;
    }

done:
    dos64_close(fd);
    return ok;
}

void pe_icon_set_free(pe_icon_set *set)
{
    if(!set) return;

    for(int i = 0; i < set->count; i++)
    {
        free(set->entries[i].data);
        set->entries[i].data = NULL;
    }
    set->count = 0;
}

const pe_icon_entry *pe_icon_select(const pe_icon_set *set, int width, int height)
{
    if(!set || set->count == 0) return NULL;

    /* 1. A PNG of the exact size asked for. */
    for(int i = 0; i < set->count; i++)
        if(set->entries[i].kind == PE_ICON_KIND_PNG &&
           set->entries[i].width == width && set->entries[i].height == height)
            return &set->entries[i];

    /* 2. An SVG, which is drawn at any size. */
    for(int i = 0; i < set->count; i++)
        if(set->entries[i].kind == PE_ICON_KIND_SVG)
            return &set->entries[i];

    /* 3. The nearest PNG, to be scaled. Nearest by area difference. */
    const pe_icon_entry *best = NULL;
    int64_t best_diff = 0;

    for(int i = 0; i < set->count; i++)
    {
        if(set->entries[i].kind != PE_ICON_KIND_PNG) continue;

        int64_t area = (int64_t)set->entries[i].width * set->entries[i].height;
        int64_t target = (int64_t)width * height;
        int64_t diff = area > target ? area - target : target - area;

        if(!best || diff < best_diff)
        {
            best = &set->entries[i];
            best_diff = diff;
        }
    }

    return best;
}
