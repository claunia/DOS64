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
 * @file fonts.c
 * @brief The fonts a program holds in the host (D463): making them of uploaded cells or of a font file's
 *        bytes, finding a font file, and rasterizing a text into a buffer.
 */

#include "fonts.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/** The subdirectory of the Sapphire directory every font lives in (D444). */
#define FONTS_SUBDIR "FONTS"

/** The widest and the tallest buffer a text is rasterized into, in pixels. */
#define RENDER_MAX 16384

host_font *host_font_cells(int height, const uint8_t *glyphs)
{
    if(!glyphs || height < 1 || height > 64) return NULL;

    size_t     bytes = 256 * (size_t)height;
    host_font *f     = calloc(1, sizeof(*f));
    uint8_t   *copy  = malloc(bytes);

    if(!f || !copy)
    {
        free(f);
        free(copy);
        return NULL;
    }

    memcpy(copy, glyphs, bytes);

    f->data          = copy;
    f->bitmap.height = height;
    f->bitmap.glyphs = copy;
    f->font          = (sap_font){SAP_FONT_BITMAP, height, &f->bitmap, NULL};

    return f;
}

host_font *host_font_from_file(uint8_t *data, size_t size, int em, float default_em)
{
    host_font *f = data && size ? calloc(1, sizeof(*f)) : NULL;

    if(!f)
    {
        free(data);
        return NULL;
    }

    f->data = data;

    if(sap_bitmap_font_load(&f->bitmap, data, size))
    {
        /* A bitmap font has one size, its file's. */
        f->font = (sap_font){SAP_FONT_BITMAP, f->bitmap.height, &f->bitmap, NULL};
        return f;
    }

    float pixels = em > 0 ? (float)em : default_em;

    if(pixels < HOST_FONT_EM_MIN) pixels = HOST_FONT_EM_MIN;
    if(pixels > HOST_FONT_EM_MAX) pixels = HOST_FONT_EM_MAX;

    f->ttf = sap_ttf_init(data, size, pixels);

    if(!f->ttf)
    {
        host_font_destroy(f);
        return NULL;
    }

    f->font = (sap_font){SAP_FONT_TRUETYPE, sap_ttf_line_height(f->ttf), NULL, f->ttf};

    return f;
}

void host_font_destroy(host_font *f)
{
    if(!f) return;

    if(f->ttf) sap_ttf_free(f->ttf);  /* Before the bytes it rasterizes from. */

    free(f->data);
    free(f);
}

bool host_font_path(const char *sapphire_dir, const char *path, char *out, size_t size)
{
    if(!out || !size) return false;

    out[0] = 0;

    if(!path || !*path) return false;

    /* A bare file name has no directory and no drive. */
    bool bare = !strchr(path, '\\') && !strchr(path, '/') && !strchr(path, ':');
    int  n;

    if(bare && sapphire_dir && *sapphire_dir)
    {
        size_t dir = strlen(sapphire_dir);

        n = snprintf(out, size, "%s%s" FONTS_SUBDIR "\\%s", sapphire_dir, sapphire_dir[dir - 1] == '\\' ? "" : "\\",
                     path);
    }
    else
        n = snprintf(out, size, "%s", path);

    if(n < 0 || (size_t)n >= size)
    {
        out[0] = 0;
        return false;
    }

    return true;
}

bool host_text_render(const sap_font *font, const char *text, size_t length, const sap_text_attr *attr,
                      uint8_t *coverage, int width, int height)
{
    if(!font || !coverage || width < 1 || height < 1 || width > RENDER_MAX || height > RENDER_MAX) return false;

    /* A surface of Sapphire's pixels, with no ink in it: white ink without a background leaves in each pixel's
     * red how much of it is ink, all of it from a bitmap font and a TrueType glyph's coverage at its edges. */
    sap_surface *s = sap_surface_new(width, height, SAP_PIXEL_RGBA);

    if(!s) return false;

    if(text && length)
        sap_draw_text_ex(s, font, 0, 0, text, length, (sap_colour){0xFF, 0xFF, 0xFF, 0xFF}, (sap_colour){0, 0, 0, 0},
                         attr);

    for(int y = 0; y < height; y++)
    {
        const uint8_t *row = (const uint8_t *)s->pixels + (size_t)y * (size_t)s->pitch;

        for(int x = 0; x < width; x++) coverage[(size_t)y * (size_t)width + (size_t)x] = row[(size_t)x * 4];
    }

    sap_surface_free(s);

    return true;
}

/* The names a font file gives itself (D525): its 'name' table, read for the family and the style. */

#define NAME_TAG_NAME 0x6E616D65u /* 'name' */
#define NAME_FAMILY   16u         /* The typographic family, or else the family (1). */
#define NAME_FAMILY_1 1u
#define NAME_STYLE    17u /* The typographic subfamily, or else the subfamily (2). */
#define NAME_STYLE_2  2u
#define LANGUAGE_US   0x0409u
#define PLATFORM_MAC  1u
#define PLATFORM_WIN  3u

static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }

static uint32_t be32(const uint8_t *p)
{ return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

/** Writes code point @p cp into @p out at @p length as UTF-8, when all of it fits in @p size with the zero that
 *  ends the text. Returns the bytes written, 0 when they do not fit. */
static size_t put_utf8(uint32_t cp, char *out, size_t length, size_t size)
{
    char   bytes[4];
    size_t n;

    if(cp < 0x80)
    {
        bytes[0] = (char)cp;
        n        = 1;
    }
    else if(cp < 0x800)
    {
        bytes[0] = (char)(0xC0 | cp >> 6);
        bytes[1] = (char)(0x80 | (cp & 0x3F));
        n        = 2;
    }
    else if(cp < 0x10000)
    {
        bytes[0] = (char)(0xE0 | cp >> 12);
        bytes[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        bytes[2] = (char)(0x80 | (cp & 0x3F));
        n        = 3;
    }
    else
    {
        bytes[0] = (char)(0xF0 | cp >> 18);
        bytes[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        bytes[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        bytes[3] = (char)(0x80 | (cp & 0x3F));
        n        = 4;
    }

    if(length + n >= size) return 0;

    for(size_t i = 0; i < n; i++) out[length + i] = bytes[i];

    return n;
}

/** Copies a name record into @p out, @p size bytes at most with its zero, as UTF-8: UTF-16BE for Windows' records,
 *  and the bytes as they are, the ones above ASCII shown as '?', for Macintosh's. A name cut short keeps only the
 *  whole characters that fit. */
static void copy_name(const uint8_t *text, size_t bytes, bool utf16, char *out, size_t size)
{
    size_t length = 0;

    if(!size) return;

    if(utf16)
    {
        for(size_t i = 0; i + 1 < bytes; i += 2)
        {
            uint32_t cp = be16(text + i);

            if(cp >= 0xD800 && cp < 0xDC00 && i + 3 < bytes && be16(text + i + 2) >= 0xDC00 &&
               be16(text + i + 2) < 0xE000)
            {
                cp = 0x10000 + ((cp - 0xD800) << 10) + (be16(text + i + 2) - 0xDC00);
                i += 2;
            }
            else if(cp >= 0xD800 && cp < 0xE000)
                cp = '?';

            size_t n = put_utf8(cp, out, length, size);

            if(!n) break;

            length += n;
        }
    }
    else
    {
        for(size_t i = 0; i < bytes; i++)
        {
            uint32_t cp = text[i] < 0x80 ? text[i] : '?';
            size_t   n  = put_utf8(cp, out, length, size);

            if(!n) break;

            length += n;
        }
    }

    out[length] = 0;
}

/** Finds the best record of name @p id in the 'name' table @p table of @p length bytes: a Windows record in
 *  US English is best, another Windows record next, a Macintosh one last. Returns false when there is none. */
static bool find_name(const uint8_t *table, size_t length, uint16_t id, const uint8_t **text, size_t *bytes,
                      bool *utf16)
{
    if(length < 6) return false;

    uint16_t count   = be16(table + 2);
    uint16_t strings = be16(table + 4);

    if(6 + 12 * (size_t)count > length) return false;

    int best = 0;

    for(uint16_t i = 0; i < count; i++)
    {
        const uint8_t *r = table + 6 + 12 * (size_t)i;

        if(be16(r + 6) != id) continue;

        uint16_t platform = be16(r), language = be16(r + 4);
        size_t   size = be16(r + 8), offset = (size_t)strings + be16(r + 10);
        int      rank = platform == PLATFORM_WIN ? (language == LANGUAGE_US ? 3 : 2) : platform == PLATFORM_MAC ? 1 : 0;

        if(rank == 0 || rank <= best || offset + size > length) continue;

        best   = rank;
        *text  = table + offset;
        *bytes = size;
        *utf16 = platform == PLATFORM_WIN;
    }

    return best > 0;
}

bool host_font_names(const uint8_t *data, size_t size, char *family, size_t family_size, char *style, size_t style_size)
{
    if(family_size) family[0] = 0;
    if(style_size) style[0] = 0;

    if(!data || size < 12) return false;

    uint16_t tables = be16(data + 4);

    if(12 + 16 * (size_t)tables > size) return false;

    for(uint16_t i = 0; i < tables; i++)
    {
        const uint8_t *entry = data + 12 + 16 * (size_t)i;

        if(be32(entry) != NAME_TAG_NAME) continue;

        uint32_t offset = be32(entry + 8), length = be32(entry + 12);

        if(offset > size || length > size - offset) return false;

        const uint8_t *text;
        size_t         bytes;
        bool           utf16;
        bool           found = false;

        if(find_name(data + offset, length, NAME_FAMILY, &text, &bytes, &utf16) ||
           find_name(data + offset, length, NAME_FAMILY_1, &text, &bytes, &utf16))
        {
            copy_name(text, bytes, utf16, family, family_size);
            found = family_size && family[0];
        }

        if(find_name(data + offset, length, NAME_STYLE, &text, &bytes, &utf16) ||
           find_name(data + offset, length, NAME_STYLE_2, &text, &bytes, &utf16))
            copy_name(text, bytes, utf16, style, style_size);

        if(style_size && !style[0]) snprintf(style, style_size, "Regular");

        return found;
    }

    return false;
}

/** Reads the whole of the file @p path into memory from malloc(), its size in @p size. Returns NULL when it
 *  cannot be read, is empty, or is larger than @p most. */
uint8_t *host_font_read(const char *path, size_t most, size_t *size)
{
    FILE *f = fopen(path, "rb");

    if(!f) return NULL;

    uint8_t *data   = NULL;
    long     length = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;

    if(length > 0 && (size_t)length <= most && fseek(f, 0, SEEK_SET) == 0) data = malloc((size_t)length);

    if(data && fread(data, 1, (size_t)length, f) != (size_t)length)
    {
        free(data);
        data = NULL;
    }

    fclose(f);

    if(data) *size = (size_t)length;

    return data;
}

/* The fonts Sapphire lists (D525): the files of its FONTS directory that are TrueType or OpenType fonts the renderer
 * accepts, each described by its names. */

static bool has_suffix_ci(const char *name, const char *suffix)
{
    size_t length = strlen(name), count = strlen(suffix);

    if(length < count) return false;

    for(size_t i = 0; i < count; i++)
    {
        char a = name[length - count + i], b = suffix[i];

        if(a >= 'a' && a <= 'z') a = (char)(a - 'a' + 'A');
        if(b >= 'a' && b <= 'z') b = (char)(b - 'a' + 'A');
        if(a != b) return false;
    }

    return true;
}

bool host_font_is_file(const char *name)
{
    return name && (has_suffix_ci(name, ".TTF") || has_suffix_ci(name, ".OTF"));
}

bool host_font_describe(const uint8_t *data, size_t size, const char *file, host_font_info *out)
{
    if(!data || !file || !out || !sap_ttf_check(data, size)) return false;

    snprintf(out->file, sizeof(out->file), "%s", file);

    if(!host_font_names(data, size, out->family, sizeof(out->family), out->style, sizeof(out->style)))
    {
        /* A font that names no family is listed under its file's name, without the extension. */
        snprintf(out->family, sizeof(out->family), "%s", file);

        char *dot = strrchr(out->family, '.');

        if(dot) *dot = 0;
    }

    if(!out->style[0]) snprintf(out->style, sizeof(out->style), "Regular");

    return true;
}