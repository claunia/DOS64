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
 * @file picimport.c
 * @brief WRITE.APP's picture loader; see picimport.h and D515.
 */

#include "picimport.h"

#include "../paint/img.h" /* PAINT's codecs, compiled in from apps/paint/img.c; a relative include
                             * keeps PAINT's own headers (strings.h among them) off the include path */

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The sixteen GEM VDI inks as RGB triples, the same values PAINT measured from the original
 * running in a VM (D465): a .BMP's colours map to the nearest of these, and a colour picture
 * flattens by its luminance. */
static const pt_rgb vdi_rgb[16] = {
    {0xFF, 0xFF, 0xFF}, /* 0  white */
    {0xFF, 0x00, 0x00}, /* 1  red */
    {0x00, 0xFF, 0x00}, /* 2  green */
    {0xFF, 0xFF, 0x00}, /* 3  yellow */
    {0x00, 0x00, 0xFF}, /* 4  blue */
    {0xFF, 0x00, 0xFF}, /* 5  magenta */
    {0x00, 0xFF, 0xFF}, /* 6  cyan */
    {0xA8, 0xA8, 0xA8}, /* 7  light gray */
    {0x57, 0x57, 0x57}, /* 8  dark gray */
    {0xA8, 0x00, 0x00}, /* 9  dark red */
    {0x00, 0xA8, 0x00}, /* 10 dark green */
    {0xA8, 0xA8, 0x00}, /* 11 olive */
    {0x00, 0x00, 0xA8}, /* 12 dark blue */
    {0xA8, 0x00, 0xA8}, /* 13 dark magenta */
    {0x00, 0xA8, 0xA8}, /* 14 dark cyan */
    {0x00, 0x00, 0x00}, /* 15 black */
};

/** A word of a .GEM file, little-endian as Intel GEM writes them. */
static int gem_word(const uint8_t *data, size_t size, size_t at)
{
    if(at + 2 > size) return -1;

    return (int)(uint16_t)(data[at] | ((uint16_t)data[at + 1] << 8));
}

/** Reads a whole file, malloc'd into @p out with its size in @p out_size. Returns 0 on success. */
static int read_file(const char *path, uint8_t **out, size_t *out_size)
{
    FILE  *f;
    long   size;
    uint8_t *data;

    f = fopen(path, "rb");

    if(!f) return -1;

    if(fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0)
    {
        fclose(f);
        return -1;
    }

    data = malloc(size ? (size_t)size : 1);

    if(!data)
    {
        fclose(f);
        return -1;
    }

    if(size && fread(data, 1, (size_t)size, f) != (size_t)size)
    {
        free(data);
        fclose(f);
        return -1;
    }

    fclose(f);
    *out      = data;
    *out_size = (size_t)size;
    return 0;
}

/** The extension of @p path, without the dot, or "" when it has none. */
static const char *path_ext(const char *path)
{
    const char *dot = NULL, *p;

    for(p = path; *p; p++)
    {
        if(*p == '\\' || *p == '/') dot = NULL;
        else if(*p == '.') dot = p;
    }

    return dot ? dot + 1 : "";
}

/** Case-insensitive equality with an upper-case extension. */
static bool ext_is(const char *ext, const char *upper)
{
    while(*upper)
    {
        char c = *ext++;

        if(c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        if(c != *upper++) return false;
    }

    return *ext == 0;
}

/** The file's own name, the path's last component. */
static void path_name(const char *path, char *out, size_t out_size)
{
    const char *base = path, *p;

    for(p = path; *p; p++)
        if(*p == '\\' || *p == '/') base = p + 1;

    snprintf(out, out_size, "%s", base);
}

/** Flattens a decoded picture to 1-bit rows: a mono picture's ink is its non-white pixels, a
 *  colour one's the pixels whose ink luminance falls below the middle. */
static int flatten(const pt_image *img, wt_pic_image *out)
{
    size_t   row_bytes = (size_t)((img->width + 7) / 8);
    uint8_t *rows;
    int      x, y;

    if(img->width <= 0 || img->height <= 0 || !img->pixels) return -1;

    rows = calloc(row_bytes * (size_t)img->height, 1);

    if(!rows) return -1;

    for(y = 0; y < img->height; y++)
    {
        for(x = 0; x < img->width; x++)
        {
            int idx = img->pixels[(size_t)y * (size_t)img->width + (size_t)x] & 15;
            int ink;

            if(img->planes == 1) ink = idx != 0;
            else
            {
                const uint8_t *c = vdi_rgb[idx];
                int lum = (299 * c[0] + 587 * c[1] + 114 * c[2]) / 1000;

                ink = lum < 128;
            }

            if(ink) rows[(size_t)y * row_bytes + (size_t)x / 8] |= (uint8_t)(0x80 >> (x & 7));
        }
    }

    out->width  = img->width;
    out->height = img->height;
    out->rows   = rows;
    return 0;
}

/** A GEM Paint .GEM bitmap wrapper: exactly one drawing record, the bitmap-image escape (command
 *  5, subcommand 23), whose integers name the accompanying .IMG file, one character per word. The
 *  pixels are that sibling file's, resolved in the wrapper's own directory. A vector .GEM (GEM
 *  Draw's own, another command or subcommand) is refused. Returns 0 on success with the decoded
 *  picture in @p out. */
static int load_gem_wrapper(const uint8_t *data, size_t size, const char *path, pt_image *out)
{
    size_t p;
    int    hdrlen, n_points, n_ints, namelen, i;
    char   name[64];
    char   imgpath[192];
    const char *base, *slash;
    uint8_t *imgdata = NULL;
    size_t   imgsize = 0;
    int      rc = -1;

    if(gem_word(data, size, 0) != 0xFFFF) return -1; /* the metafile magic */

    hdrlen = gem_word(data, size, 2);

    if(hdrlen < 15 || (size_t)hdrlen * 2 > size) return -1;

    p = (size_t)hdrlen * 2;

    if(gem_word(data, size, p) != 5) return -1; /* not an escape record: a vector drawing */

    n_points = gem_word(data, size, p + 2);
    n_ints   = gem_word(data, size, p + 4);

    if(gem_word(data, size, p + 6) != 23) return -1; /* not the bitmap-image escape */
    if(n_points < 0 || n_ints < 5) return -1;

    p += 8 + (size_t)n_points * 4 + 5 * 2; /* the record's head, the points, aspect to valign */

    namelen = n_ints - 5; /* the filename's characters, one per word */

    if(namelen <= 0 || namelen >= (int)sizeof(name)) return -1;

    for(i = 0; i < namelen; i++)
    {
        int w = gem_word(data, size, p + (size_t)i * 2);

        if(w < 0 || w > 0xFF) return -1;

        name[i] = (char)w;
    }

    name[namelen] = 0;

    if(!strchr(name, '.'))
    {
        if(namelen + 4 >= (int)sizeof(name)) return -1;

        memcpy(name + namelen, ".IMG", 5);
    }

    /* The sibling .IMG in the wrapper's own directory. */
    slash = NULL;

    for(base = path; *base; base++)
        if(*base == '\\' || *base == '/') slash = base;

    if(slash)
        snprintf(imgpath, sizeof(imgpath), "%.*s%s", (int)(slash - path + 1), path, name);
    else
        snprintf(imgpath, sizeof(imgpath), "%s", name);

    if(read_file(imgpath, &imgdata, &imgsize) != 0) return -1;

    rc = pt_img_decode(imgdata, imgsize, out);

    free(imgdata);
    return rc;
}

int wt_pic_load(const char *path, wt_pic_image *out)
{
    uint8_t *data = NULL;
    size_t   size = 0;
    pt_image img;
    const char *ext;
    int      rc = -1;

    memset(out, 0, sizeof(*out));
    memset(&img, 0, sizeof(img));

    if(read_file(path, &data, &size) != 0) return -1;

    ext = path_ext(path);

    if(ext_is(ext, "IMG")) rc = pt_img_decode(data, size, &img);
    else if(ext_is(ext, "BMP")) rc = pt_bmp_decode(data, size, &img, vdi_rgb);
    else if(ext_is(ext, "GEM")) rc = load_gem_wrapper(data, size, path, &img);

    free(data);

    if(rc != 0) return -1;

    rc = flatten(&img, out);

    pt_img_free(&img);

    if(rc != 0) return -1;

    path_name(path, out->name, sizeof(out->name));
    return 0;
}

void wt_pic_free(wt_pic_image *img)
{
    free(img->rows);
    img->rows = NULL;
}