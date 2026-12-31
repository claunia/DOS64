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
 * @file fonts_scan.c
 * @brief Lists the TrueType and OpenType fonts in Sapphire's FONTS directory for sap_font_enumerate() (D525).
 *
 * Needs dos64_find_*, so the host unit tests leave this file out and exercise fonts.c's pure logic instead; the
 * scan itself is verified in a booted VM. The attribute mask is the one accessories_scan.c and selector_scan.c use.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#include "fonts.h"

#define FONTS_SUBDIR "FONTS"

int host_fonts_scan(const char *sapphire_dir, host_font_info *out, int max)
{
    if(!sapphire_dir || !*sapphire_dir) return 0;

    char dir[1024], pattern[1100];

    if(snprintf(dir, sizeof(dir), "%s%s" FONTS_SUBDIR, sapphire_dir,
                sapphire_dir[strlen(sapphire_dir) - 1] == '\\' ? "" : "\\") >= (int)sizeof(dir))
        return 0;

    snprintf(pattern, sizeof(pattern), "%s\\*", dir);

    dos64_find_data data;
    int64_t         search = dos64_find_first(pattern, DOS64_ATTR_READ_ONLY | DOS64_ATTR_ARCHIVE, &data);

    /* A directory that cannot be read has no fonts to list. */
    if(search < 0) return 0;

    int count = 0;

    do
    {
        unsigned attributes = data.info.attributes;

        if(attributes & (DOS64_ATTR_DIRECTORY | DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM | DOS64_ATTR_VOLUME)) continue;
        if(!host_font_is_file(data.name)) continue;

        char path[1400];

        if(snprintf(path, sizeof(path), "%s\\%s", dir, data.name) >= (int)sizeof(path)) continue;

        size_t   size  = 0;
        uint8_t *bytes = host_font_read(path, HOST_FONT_FILE_MAX, &size);

        if(!bytes) continue;

        host_font_info info;
        bool           font = host_font_describe(bytes, size, data.name, &info);

        free(bytes);

        if(!font) continue;

        if(out && count < max) out[count] = info;

        count++;
    } while(dos64_find_next(search, &data) >= 0);

    dos64_find_close(search);

    return count;
}
