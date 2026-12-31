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

/* The picture's bounds: what New Picture makes, 65535 pixels a side, the most the .IMG header's 16-bit dimension
 * words hold, so every picture Paint makes can be saved and read back; memory is the only other bound. */
#define PT_IMG_MAX_SIDE  65535
#define PT_IMG_MAX_PIXELS ((size_t)PT_IMG_MAX_SIDE * PT_IMG_MAX_SIDE)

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

/* ----- Windows bitmaps (.BMP, D484). */

/* Little-endian reads and writes, as the format's fields are. */
static unsigned bmp_u16(const uint8_t *d)
{
    return (unsigned)d[0] | ((unsigned)d[1] << 8);
}

static uint32_t bmp_u32(const uint8_t *d)
{
    return (uint32_t)d[0] | ((uint32_t)d[1] << 8) | ((uint32_t)d[2] << 16) | ((uint32_t)d[3] << 24);
}

static void bmp_put16(uint8_t *d, unsigned v)
{
    d[0] = (uint8_t)(v & 0xFF);
    d[1] = (uint8_t)((v >> 8) & 0xFF);
}

static void bmp_put32(uint8_t *d, uint32_t v)
{
    d[0] = (uint8_t)(v & 0xFF);
    d[1] = (uint8_t)((v >> 8) & 0xFF);
    d[2] = (uint8_t)((v >> 16) & 0xFF);
    d[3] = (uint8_t)((v >> 24) & 0xFF);
}

/* The palette index whose colour is nearest to (r, g, b), by squared distance in RGB. */
static int bmp_nearest(const pt_rgb palette[16], unsigned r, unsigned g, unsigned b)
{
    int  best  = 0;
    long bestd = 0x7FFFFFFFL;

    for(int i = 0; i < 16; i++)
    {
        long dr = (long)r - palette[i][0];
        long dg = (long)g - palette[i][1];
        long db = (long)b - palette[i][2];
        long d  = dr * dr + dg * dg + db * db;

        if(d < bestd)
        {
            bestd = d;
            best  = i;
        }
    }

    return best;
}

int pt_bmp_decode(const uint8_t *data, size_t size, pt_image *out, const pt_rgb palette[16])
{
    memset(out, 0, sizeof(*out));

    if(!data || !palette || size < 54) return -1;
    if(data[0] != 'B' || data[1] != 'M') return -1;

    uint32_t data_off = bmp_u32(data + 10);
    uint32_t hdr      = bmp_u32(data + 14);

    if(hdr < 40 || (uint64_t)hdr + 14 > size) return -1;

    int64_t w = (int32_t)bmp_u32(data + 18);
    int64_t h = (int32_t)bmp_u32(data + 22);

    unsigned planes = bmp_u16(data + 26);
    unsigned bpp    = bmp_u16(data + 28);
    uint32_t comp   = bmp_u32(data + 30);
    uint32_t colors = bmp_u32(data + 46);

    if(planes != 1 || comp != 0) return -1; /* uncompressed only */
    if(bpp != 1 && bpp != 4 && bpp != 8 && bpp != 24 && bpp != 32) return -1;
    if(w <= 0 || h == 0) return -1;

    int      top_down = h < 0;
    uint64_t height   = top_down ? (uint64_t)(-h) : (uint64_t)h;

    if((uint64_t)w > PT_IMG_MAX_SIDE || height > PT_IMG_MAX_SIDE) return -1;
    if((uint64_t)w * height > PT_IMG_MAX_PIXELS) return -1;

    /* The file's own palette for the indexed depths: B, G, R, 0 quads after the info header. */
    pt_rgb file_pal[256];
    int    pal_n = 0;

    if(bpp <= 8)
    {
        pal_n = colors ? (int)colors : (1 << bpp);
        if(pal_n > (1 << bpp)) pal_n = 1 << bpp;
        if(pal_n <= 0) return -1;

        uint64_t pal_off = (uint64_t)hdr + 14;

        if(pal_off + (uint64_t)pal_n * 4 > size) return -1;

        for(int i = 0; i < pal_n; i++)
        {
            file_pal[i][0] = data[pal_off + (size_t)i * 4 + 2]; /* R */
            file_pal[i][1] = data[pal_off + (size_t)i * 4 + 1]; /* G */
            file_pal[i][2] = data[pal_off + (size_t)i * 4 + 0]; /* B */
        }
    }

    uint64_t row_bytes = ((uint64_t)w * bpp + 7) / 8;
    uint64_t stride    = (row_bytes + 3) & ~(uint64_t)3;

    if(data_off > size || stride * height > size - data_off) return -1;

    out->width   = (int)w;
    out->height  = (int)height;
    out->planes  = 4; /* a bitmap has no plane count; the picture carries four-plane indices */
    out->pixel_w = 165; /* square pixels, as the .IMG writer's (D469) */
    out->pixel_h = 165;
    out->pixels  = malloc((size_t)w * (size_t)height);

    if(!out->pixels)
    {
        memset(out, 0, sizeof(*out));
        return -1;
    }

    for(uint64_t y = 0; y < height; y++)
    {
        uint64_t src_y = top_down ? y : height - 1 - y;
        const uint8_t *row = data + data_off + (size_t)(src_y * stride);

        for(int64_t x = 0; x < w; x++)
        {
            unsigned r = 0, g = 0, b = 0;

            if(bpp == 24 || bpp == 32)
            {
                const uint8_t *p = row + (size_t)x * (bpp / 8);

                b = p[0];
                g = p[1];
                r = p[2];
            }
            else
            {
                unsigned v;

                if(bpp == 8) v = row[x];
                else if(bpp == 4) v = (x & 1) ? (row[x >> 1] & 0x0F) : (row[x >> 1] >> 4);
                else v = (row[x >> 3] >> (7 - (x & 7))) & 1;

                if((int)v >= pal_n) goto fail;

                r = file_pal[v][0];
                g = file_pal[v][1];
                b = file_pal[v][2];
            }

            out->pixels[(size_t)y * (size_t)w + (size_t)x] = (uint8_t)bmp_nearest(palette, r, g, b);
        }
    }

    return 0;

fail:
    pt_img_free(out);
    return -1;
}

int pt_bmp_encode(const pt_image *img, uint8_t **out, size_t *out_size, const pt_rgb palette[16])
{
    if(!img || !img->pixels || !out || !out_size || !palette) return -1;
    if(img->width <= 0 || img->height <= 0 || img->width > PT_IMG_MAX_SIDE || img->height > PT_IMG_MAX_SIDE)
        return -1;
    if((size_t)img->width * img->height > PT_IMG_MAX_PIXELS) return -1;

    size_t row_bytes = (size_t)img->width * 3;
    size_t stride    = (row_bytes + 3) & ~(size_t)3;
    size_t data_size = stride * (size_t)img->height;
    size_t total     = 14 + 40 + data_size;

    if(total > UINT32_MAX) return -1; /* the file's size is a 32-bit field */

    uint8_t *buf = calloc(1, total); /* calloc zeroes each row's padding */

    if(!buf) return -1;

    /* The file header, then the info header. */
    buf[0] = 'B';
    buf[1] = 'M';
    bmp_put32(buf + 2, (uint32_t)total);
    bmp_put32(buf + 10, 54);
    bmp_put32(buf + 14, 40);
    bmp_put32(buf + 18, (uint32_t)img->width);
    bmp_put32(buf + 22, (uint32_t)img->height); /* positive: bottom-up */
    bmp_put16(buf + 26, 1);
    bmp_put16(buf + 28, 24);
    bmp_put32(buf + 30, 0); /* BI_RGB */
    bmp_put32(buf + 34, (uint32_t)data_size);
    bmp_put32(buf + 38, 2835); /* 72 dots per inch */
    bmp_put32(buf + 42, 2835);

    /* The pixels, bottom-up, each as its palette colour in B, G, R order. */
    for(int y = 0; y < img->height; y++)
    {
        int      src_y = img->height - 1 - y;
        uint8_t *row   = buf + 54 + (size_t)y * stride;

        for(int x = 0; x < img->width; x++)
        {
            int idx = img->pixels[(size_t)src_y * img->width + x] & 15;

            row[x * 3 + 0] = palette[idx][2];
            row[x * 3 + 1] = palette[idx][1];
            row[x * 3 + 2] = palette[idx][0];
        }
    }

    *out      = buf;
    *out_size = total;
    return 0;
}