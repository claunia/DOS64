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
 * @file img.c
 * @brief The .IMG picture format of GEM Paint 2.01, read and written byte-compatible with it (D465).
 *
 * See img.h for the format. The decoder is strict: a record that would run past its row, a truncated
 * file, a line count that does not match the header or trailing bytes are all errors, so a picture
 * that decodes is a picture the original would show. The encoder emits runs and literals only.
 */

#include "img.h"

#include <stdlib.h>
#include <string.h>

/* The picture's bounds, generously above anything GEM Paint 2.01 era pictures reach. */
#define PT_IMG_MAX_SIDE  4096
#define PT_IMG_MAX_PIXELS (4 * 1024 * 1024)

/** A cursor over the file's bytes. */
typedef struct
{
    const uint8_t *data;
    size_t         size;
    size_t         pos;
} pt_reader;

static int read_u16be(pt_reader *r, unsigned *out)
{
    if(r->pos + 2 > r->size) return -1;

    *out = ((unsigned)r->data[r->pos] << 8) | r->data[r->pos + 1];
    r->pos += 2;
    return 0;
}

static int read_byte(pt_reader *r, unsigned *out)
{
    if(r->pos + 1 > r->size) return -1;

    *out = r->data[r->pos++];
    return 0;
}

/* Decodes one plane row into @p row, which must hold @p row_bytes bytes. Returns 1 when the row is
 * decoded, 0 on any format error, and 2 when a scanline-run record was met instead: the row is not
 * decoded, @p repeat holds how many times the line that follows is emitted in total, and the caller
 * decodes that line. A record that would run past the row is an error, as is a truncated file. */
static int read_row(pt_reader *r, int row_bytes, int pattern_size, uint8_t *row, int *repeat)
{
    int filled = 0;

    while(filled < row_bytes)
    {
        unsigned b;

        if(read_byte(r, &b)) return 0;

        if(b == 0x00)
        {
            unsigned n;

            if(read_byte(r, &n)) return 0;

            if(n == 0)
            {
                /* The scanline-run escape: 0x00 0x00 0xFF count. */
                unsigned marker, count;

                if(read_byte(r, &marker) || marker != 0xFF) return 0;
                if(read_byte(r, &count) || count == 0) return 0;

                *repeat = (int)count;
                return 2;
            }

            /* A pattern: the pattern_size bytes that follow, repeated n times. */
            if(pattern_size < 1) return 0;
            if(r->pos + (size_t)pattern_size > r->size) return 0;
            if(filled + (int)n * pattern_size > row_bytes) return 0;

            for(unsigned i = 0; i < n; i++)
            {
                memcpy(row + filled, r->data + r->pos, (size_t)pattern_size);
                filled += pattern_size;
            }

            r->pos += (size_t)pattern_size;
        }
        else if(b == 0x80)
        {
            /* A literal: the next byte counts the bytes that follow. */
            unsigned count;

            if(read_byte(r, &count)) return 0;
            if(r->pos + count > r->size) return 0;
            if(filled + (int)count > row_bytes) return 0;

            memcpy(row + filled, r->data + r->pos, count);
            filled += (int)count;
            r->pos += count;
        }
        else
        {
            /* A run: 0x01-0x7F of 0x00 bytes, 0x81-0xFF of 0xFF bytes. */
            int      count = (int)(b & 0x7F);
            uint8_t  value = (b & 0x80) ? 0xFF : 0x00;

            if(count == 0) return 0;
            if(filled + count > row_bytes) return 0;

            memset(row + filled, value, (size_t)count);
            filled += count;
        }
    }

    return 1;
}

/** Stores one decoded line (its planes' rows) as pixels at line @p y. */
static void store_line(const pt_image *img, uint8_t *pixels, int y, uint8_t *rows)
{
    int row_bytes = (img->width + 7) / 8;

    for(int x = 0; x < img->width; x++)
    {
        int byte = x >> 3;
        int bit  = 7 - (x & 7);
        int idx  = 0;

        for(int p = 0; p < img->planes; p++)
            if((rows[p * row_bytes + byte] >> bit) & 1) idx |= 1 << p;

        /* Mono: a set bit is black ink, which is index 15 in the GEM VDI palette. */
        pixels[(size_t)y * img->width + x] = (uint8_t)(img->planes == 1 ? (idx ? 15 : 0) : idx);
    }
}

int pt_img_decode(const uint8_t *data, size_t size, pt_image *out)
{
    pt_reader r;
    unsigned  version, header_size, planes, pattern_size, pixel_w, pixel_h, width, height;

    memset(out, 0, sizeof(*out));

    if(!data || size < 16) return -1;

    r = (pt_reader){data, size, 0};

    if(read_u16be(&r, &version) || read_u16be(&r, &header_size) || read_u16be(&r, &planes) ||
       read_u16be(&r, &pattern_size) || read_u16be(&r, &pixel_w) || read_u16be(&r, &pixel_h) ||
       read_u16be(&r, &width) || read_u16be(&r, &height))
        return -1;

    if(version != 1 || header_size < 8) return -1;
    if((size_t)header_size * 2 > size) return -1;
    if(planes != 1 && planes != 4) return -1;
    if(pattern_size == 0 || pattern_size > 1024) return -1;
    if(width == 0 || height == 0 || width > PT_IMG_MAX_SIDE || height > PT_IMG_MAX_SIDE) return -1;
    if((size_t)width * height > PT_IMG_MAX_PIXELS) return -1;

    r.pos = (size_t)header_size * 2;

    out->width    = (int)width;
    out->height   = (int)height;
    out->planes   = (int)planes;
    out->pixel_w  = (int)pixel_w;
    out->pixel_h  = (int)pixel_h;
    out->pixels   = malloc((size_t)width * height);

    if(!out->pixels)
    {
        memset(out, 0, sizeof(*out));
        return -1;
    }

    int   row_bytes = ((int)width + 7) / 8;
    uint8_t *rows   = malloc((size_t)planes * row_bytes);
    uint8_t *line   = malloc((size_t)planes * row_bytes);

    if(!rows || !line)
    {
        free(rows);
        free(line);
        pt_img_free(out);
        return -1;
    }

    int y       = 0;
    int pending = 0; /* rows of the current line already decoded */

    while(r.pos < r.size)
    {
        int repeat = 1;
        int code   = read_row(&r, row_bytes, (int)pattern_size, rows + pending * row_bytes, &repeat);

        if(code == 0) goto fail;

        if(code == 2)
        {
            /* A scanline run: the line that follows is emitted repeat times in total. It must come
             * at a line's start, with no half-decoded line pending. */
            if(pending != 0) goto fail;

            for(int p = 0; p < (int)planes; p++)
            {
                int dummy = 0;

                if(read_row(&r, row_bytes, (int)pattern_size, line + p * row_bytes, &dummy) != 1) goto fail;
            }

            for(int i = 0; i < repeat; i++)
            {
                if(y >= (int)height) goto fail;
                store_line(out, out->pixels, y, line);
                y++;
            }

            continue;
        }

        pending++;

        if(pending == (int)planes)
        {
            if(y >= (int)height) goto fail;
            store_line(out, out->pixels, y, rows);
            y++;
            pending = 0;
        }
    }

    if(pending != 0 || y != (int)height) goto fail;

    free(rows);
    free(line);
    return 0;

fail:
    free(rows);
    free(line);
    pt_img_free(out);
    return -1;
}

int pt_img_encode(const pt_image *img, uint8_t **out, size_t *out_size)
{
    if(!img || !img->pixels || !out || !out_size) return -1;
    if(img->width <= 0 || img->height <= 0 || img->width > PT_IMG_MAX_SIDE || img->height > PT_IMG_MAX_SIDE)
        return -1;
    if(img->planes != 1 && img->planes != 4) return -1;
    if((size_t)img->width * img->height > PT_IMG_MAX_PIXELS) return -1;

    int row_bytes = (img->width + 7) / 8;

    /* The worst case per row is under three bytes per row byte (single-byte literals); the header
     * takes sixteen. */
    size_t cap = 16 + (size_t)img->height * img->planes * ((size_t)row_bytes * 3 + 8);
    uint8_t *buf = malloc(cap);
    uint8_t *row = malloc((size_t)row_bytes);

    if(!buf || !row)
    {
        free(buf);
        free(row);
        return -1;
    }

    size_t pos = 0;

    /* The header: eight big-endian words. */
    unsigned header[8] = {1,
                          8,
                          (unsigned)img->planes,
                          2,
                          (unsigned)(img->pixel_w > 0 ? img->pixel_w : 1),
                          (unsigned)(img->pixel_h > 0 ? img->pixel_h : 1),
                          (unsigned)img->width,
                          (unsigned)img->height};

    for(int i = 0; i < 8; i++)
    {
        buf[pos++] = (uint8_t)(header[i] >> 8);
        buf[pos++] = (uint8_t)(header[i] & 0xFF);
    }

    for(int y = 0; y < img->height; y++)
        for(int p = 0; p < img->planes; p++)
        {
            /* The plane's row, from the pixels: plane p gives bit p of the index; mono gives ink. */
            memset(row, 0, (size_t)row_bytes);

            for(int x = 0; x < img->width; x++)
            {
                int idx = img->pixels[(size_t)y * img->width + x];
                int bit = img->planes == 1 ? (idx ? 1 : 0) : ((idx >> p) & 1);

                if(bit) row[x >> 3] |= (uint8_t)(0x80 >> (x & 7));
            }

            /* The row's records: runs of 0x00 and 0xFF, literals for the rest. */
            int i = 0;

            while(i < row_bytes)
            {
                if(row[i] == 0x00 || row[i] == 0xFF)
                {
                    uint8_t value = row[i];
                    int     run   = 1;

                    while(i + run < row_bytes && row[i + run] == value && run < 127) run++;

                    buf[pos++] = (uint8_t)(value ? (0x80 | run) : run);
                    i += run;
                }
                else
                {
                    int start = i;

                    while(i < row_bytes && row[i] != 0x00 && row[i] != 0xFF && i - start < 127) i++;

                    buf[pos++] = 0x80;
                    buf[pos++] = (uint8_t)(i - start);
                    memcpy(buf + pos, row + start, (size_t)(i - start));
                    pos += (size_t)(i - start);
                }
            }
        }

    free(row);
    *out      = buf;
    *out_size = pos;
    return 0;
}

void pt_img_free(pt_image *img)
{
    if(!img) return;

    free(img->pixels);
    img->pixels = NULL;
}