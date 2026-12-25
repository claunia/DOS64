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
 * @file psf.c
 * @brief The parser of Linux PSF1 console fonts, the format of GEM's system fonts in the OpenGEM
 * release: a 4-byte header (magic 36 04, mode, bytes per character) and 256 fixed 8-pixel wide
 * characters of that many bytes, a row a byte, its left pixel bit 7.
 */

#include "gemfonts.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PSF1_MAGIC0 0x36
#define PSF1_MAGIC1 0x04
#define PSF1_MODE_512 0x01

bool psf_load(const uint8_t *data, size_t size, const char *name, gem_font *out)
{
    if(!data || !out || !name || size < 4) return false;
    if(data[0] != PSF1_MAGIC0 || data[1] != PSF1_MAGIC1) return false;

    uint8_t mode     = data[2];
    uint8_t charsize = data[3];

    if(mode & PSF1_MODE_512) return false; /* 512-character fonts are not supported. */
    if(charsize == 0) return false;
    if(size < 4 + (size_t)256 * charsize) return false;

    memset(out, 0, sizeof(*out));

    out->first       = 0;
    out->last        = 255;
    out->cell_height = charsize;
    out->ascent      = (uint16_t)(charsize * 3 / 4); /* PSF carries no metrics; this is the convention. */
    out->descent     = (uint16_t)(charsize - out->ascent);
    out->baseline    = out->ascent;
    out->stride      = 256; /* 256 characters of 8 pixels: 256 bytes a row. */

    snprintf(out->name, sizeof(out->name), "%s", name);

    out->atlas = calloc((size_t)out->stride * charsize, 1);

    if(!out->atlas) return false;

    /* Transpose the glyph-major PSF data into the row-major atlas. */
    for(int g = 0; g < 256; g++)
    {
        out->widths[g]  = 8;
        out->present[g] = true;

        for(int r = 0; r < charsize; r++)
            out->atlas[(size_t)r * out->stride + g] = data[4 + (size_t)g * charsize + r];
    }

    return true;
}
