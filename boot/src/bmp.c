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
 * @file bmp.c
 * @brief Reading BMP pictures and shrinking them to fit the screen, for the start-up logo.
 *
 * Windows' BMP: a BITMAPFILEHEADER, then a BITMAPINFOHEADER or one of its longer versions (V4, V5), the palette of a
 * picture of 8 bits or fewer, and the rows, the bottom one first unless the height is negative, each padded to four
 * bytes. Only uncompressed pictures are read, as every paint program can write them.
 */

#include "bmp.h"

#define FILE_HEADER  14
#define BI_RGB       0
#define BI_BITFIELDS 3

typedef struct
{
    uint32_t width, height, bits, offset, stride, colors, palette;
    bool     top_down, alpha;
} layout;

static uint32_t u16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }

static uint32_t u32(const uint8_t *p) { return u16(p) | u16(p + 2) << 16; }

static bool read_layout(const uint8_t *data, size_t size, layout *l)
{
    if(size < FILE_HEADER + 40 || data[0] != 'B' || data[1] != 'M') return false;

    uint32_t header = u32(data + 14), compression = u32(data + 30);
    int32_t  width = (int32_t)u32(data + 18), height = (int32_t)u32(data + 22);

    if(header < 40 || header > size - FILE_HEADER || u16(data + 26) != 1) return false;

    l->bits     = u16(data + 28);
    l->offset   = u32(data + 10);
    l->top_down = height < 0;
    l->width    = (uint32_t)width;
    l->height   = height < 0 ? (uint32_t)-(int64_t)height : (uint32_t)height;
    l->alpha    = false;

    if(width <= 0 || !l->height || l->width > BMP_MAX_SIDE || l->height > BMP_MAX_SIDE) return false;

    if(l->bits != 1 && l->bits != 4 && l->bits != 8 && l->bits != 24 && l->bits != 32) return false;

    if(compression == BI_BITFIELDS)
    {
        // Only the usual layout of 32 bits: blue in the lowest byte, then green, red and alpha.
        const uint8_t *masks = data + FILE_HEADER + 40;

        if(l->bits != 32 || (header < 52 && size < FILE_HEADER + 40 + 12)) return false;

        if(u32(masks) != 0x00FF0000 || u32(masks + 4) != 0x0000FF00 || u32(masks + 8) != 0x000000FF) return false;

        l->alpha = header >= 56 && u32(masks + 12) == 0xFF000000;
    }
    else if(compression != BI_RGB)
        return false;
    else if(l->bits == 32)
        l->alpha = header >= 56 && u32(data + FILE_HEADER + 52) == 0xFF000000;

    l->stride  = (l->width * l->bits + 31) / 32 * 4;
    l->palette = FILE_HEADER + header + (compression == BI_BITFIELDS && header < 52 ? 12 : 0);
    l->colors  = l->bits <= 8 ? (u32(data + 46) ? u32(data + 46) : 1u << l->bits) : 0;

    if(l->colors > 256 || (uint64_t)l->palette + (uint64_t)l->colors * 4 > size) return false;

    return l->offset <= size && (uint64_t)l->stride * l->height <= size - l->offset;
}

bool bmp_size(const uint8_t *data, size_t size, uint32_t *width, uint32_t *height)
{
    layout l;

    if(!read_layout(data, size, &l)) return false;

    *width  = l.width;
    *height = l.height;
    return true;
}

bool bmp_decode(const uint8_t *data, size_t size, uint32_t *out)
{
    layout l;

    if(!read_layout(data, size, &l)) return false;

    for(uint32_t y = 0; y < l.height; y++)
    {
        const uint8_t *row = data + l.offset + (uint64_t)l.stride * (l.top_down ? y : l.height - 1 - y);
        uint32_t      *to  = out + (uint64_t)y * l.width;

        for(uint32_t x = 0; x < l.width; x++)
        {
            uint32_t blue, green, red;

            if(l.bits <= 8)
            {
                uint32_t bit   = x * l.bits;
                uint32_t index = row[bit / 8] >> (8 - l.bits - bit % 8) & ((1u << l.bits) - 1);

                // An index past the palette is black.
                const uint8_t *entry = data + l.palette + index * 4;

                if(index >= l.colors)
                {
                    to[x] = 0;
                    continue;
                }

                blue  = entry[0];
                green = entry[1];
                red   = entry[2];
            }
            else
            {
                const uint8_t *p = row + x * (l.bits / 8);

                blue  = p[0];
                green = p[1];
                red   = p[2];

                // Over black: each colour scaled by its alpha.
                if(l.alpha)
                {
                    blue  = blue * p[3] / 255;
                    green = green * p[3] / 255;
                    red   = red * p[3] / 255;
                }
            }

            to[x] = red << 16 | green << 8 | blue;
        }
    }

    return true;
}

void bmp_fit(uint32_t width, uint32_t height, uint32_t most_width, uint32_t most_height, uint32_t *shown_width,
             uint32_t *shown_height)
{
    uint32_t w = width, h = height;

    if(w > most_width)
    {
        h = (uint32_t)((uint64_t)h * most_width / w);
        w = most_width;
    }

    if(h > most_height)
    {
        w = (uint32_t)((uint64_t)w * most_height / h);
        h = most_height;
    }

    *shown_width  = w;
    *shown_height = h;
}

void bmp_shrink(const uint32_t *pixels, uint32_t width, uint32_t height, uint32_t *out, uint32_t shown_width,
                uint32_t shown_height)
{
    for(uint32_t y = 0; y < shown_height; y++)
    {
        uint32_t y0 = (uint32_t)((uint64_t)y * height / shown_height);
        uint32_t y1 = (uint32_t)((uint64_t)(y + 1) * height / shown_height);

        if(y1 <= y0) y1 = y0 + 1;

        for(uint32_t x = 0; x < shown_width; x++)
        {
            uint32_t x0  = (uint32_t)((uint64_t)x * width / shown_width);
            uint32_t x1  = (uint32_t)((uint64_t)(x + 1) * width / shown_width);
            uint64_t red = 0, green = 0, blue = 0, count = 0;

            if(x1 <= x0) x1 = x0 + 1;

            for(uint32_t sy = y0; sy < y1; sy++)
                for(uint32_t sx = x0; sx < x1; sx++, count++)
                {
                    uint32_t p = pixels[(uint64_t)sy * width + sx];

                    red += p >> 16 & 0xFF;
                    green += p >> 8 & 0xFF;
                    blue += p & 0xFF;
                }

            out[(uint64_t)y * shown_width + x] =
                (uint32_t)(red / count) << 16 | (uint32_t)(green / count) << 8 | (uint32_t)(blue / count);
        }
    }
}