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
 * Parses the PE header, finds the .icon section, walks its directory and extracts
 * the first SVG icon's data. The SVG is then rendered by the host through
 * sap_draw_svg().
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

bool pe_icon_load(const char *path, pe_icon *icon)
{
    if(!path || !icon) return false;

    memset(icon, 0, sizeof(*icon));

    int64_t fd = dos64_open(path, DOS64_OPEN_READ, 0);
    if(fd < 0) return false;

    bool ok = false;

    /* Read the DOS header. */
    dos_header_t dos;
    if(dos64_read(fd, &dos, sizeof(dos)) != sizeof(dos)) goto done;
    if(dos.magic[0] != 'M' || dos.magic[1] != 'Z') goto done;

    /* Read the PE header. */
    if(dos64_seek(fd, dos.pe_offset, DOS64_SEEK_SET) < 0) goto done;

    pe_header_t pe;
    if(dos64_read(fd, &pe, sizeof(pe)) != sizeof(pe)) goto done;
    if(memcmp(pe.signature, "PE\0\0", 4) != 0) goto done;

    /* Skip the optional header. */
    if(dos64_seek(fd, pe.optional_header_size, DOS64_SEEK_CURRENT) < 0) goto done;

    /* Walk the section headers looking for .icon. */
    for(int i = 0; i < pe.num_sections; i++)
    {
        section_header_t sh;
        if(dos64_read(fd, &sh, sizeof(sh)) != sizeof(sh)) goto done;

        if(memcmp(sh.name, ".icon", 5) != 0) continue;

        /* Found the .icon section; read it. */
        if(sh.raw_size < sizeof(icon_header_t)) goto done;
        if(sh.raw_size > 65536) goto done;  /* Sanity limit. */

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

        /* Parse the icon header. */
        icon_header_t *ih = (icon_header_t *)section;
        if(memcmp(ih->signature, "ICON", 4) != 0 || ih->version != 1)
        {
            free(section);
            goto done;
        }

        /* Walk the entries looking for the first SVG (kind 1). */
        size_t entries_available = (sh.raw_size - sizeof(icon_header_t)) / sizeof(icon_entry_t);
        size_t count = ih->count < entries_available ? ih->count : entries_available;

        icon_entry_t *entries = (icon_entry_t *)(section + sizeof(icon_header_t));

        for(size_t j = 0; j < count; j++)
        {
            if(entries[j].kind != 1) continue;  /* Only SVG for now. */
            if(entries[j].offset + entries[j].size > sh.raw_size) continue;

            /* Found an SVG icon; copy its data. */
            icon->svg_data = malloc(entries[j].size + 1);
            if(!icon->svg_data)
            {
                free(section);
                goto done;
            }

            memcpy(icon->svg_data, section + entries[j].offset, entries[j].size);
            icon->svg_data[entries[j].size] = '\0';
            icon->svg_size = entries[j].size;
            icon->width  = entries[j].width;
            icon->height = entries[j].height;

            ok = true;
            free(section);
            goto done;
        }

        free(section);
        goto done;
    }

done:
    dos64_close(fd);
    return ok;
}

void pe_icon_free(pe_icon *icon)
{
    if(!icon) return;
    free(icon->svg_data);
    icon->svg_data = NULL;
    icon->svg_size = 0;
}
