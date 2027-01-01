// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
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
 * @file fttest.c
 * @brief Checks the SDK's FreeType: its drivers, its hinting, and what it reads with zlib, libpng and Brotli.
 *
 * It takes ARIMO.TTF, a TrueType font, from the current directory, and builds from it a WOFF font, a WOFF2 one and one
 * with a colour bitmap, each of which must give what the font itself does.
 */

#include <brotli/encode.h>
#include <ft2build.h>
#include <png.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
#include FT_FREETYPE_H
#include FT_MODULE_H

#define CHECK(condition)                                                       \
    do                                                                         \
    {                                                                          \
        if(!(condition))                                                       \
        {                                                                      \
            printf("fttest: line %d: %s\n", __LINE__, #condition);             \
            exit(1);                                                           \
        }                                                                      \
    } while(0)

typedef struct
{
    unsigned char *data;
    size_t         size, room;
} Buffer;

typedef struct
{
    uint32_t             tag, length;
    const unsigned char *data;
} Table;

static void put(Buffer *b, const void *data, size_t size)
{
    if(b->size + size > b->room)
    {
        b->room = (b->size + size) * 2;
        b->data = realloc(b->data, b->room);
        CHECK(b->data != NULL);
    }

    if(data != NULL)
        memcpy(b->data + b->size, data, size);
    else
        memset(b->data + b->size, 0, size);

    b->size += size;
}

static void put8(Buffer *b, unsigned value)
{
    unsigned char c = (unsigned char)value;

    put(b, &c, 1);
}

static void put16(Buffer *b, unsigned value)
{
    put8(b, value >> 8);
    put8(b, value);
}

static void put32(Buffer *b, uint32_t value)
{
    put16(b, value >> 16);
    put16(b, value);
}

static void set32(Buffer *b, size_t at, uint32_t value)
{
    for(int i = 0; i < 4; i++)
        b->data[at + i] = (unsigned char)(value >> (24 - 8 * i));
}

static uint32_t get32(const unsigned char *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static unsigned get16(const unsigned char *p)
{
    return (unsigned)(p[0] << 8 | p[1]);
}

static size_t padded(size_t size)
{
    return (size + 3) & ~(size_t)3;
}

/* The glyph of a letter, rendered: its size, its place and its pixels. */
static Buffer render(FT_Face face, unsigned letter, FT_Int32 flags)
{
    Buffer       b = {0};
    FT_GlyphSlot slot;

    CHECK(FT_Set_Pixel_Sizes(face, 0, 32) == 0);
    CHECK(FT_Load_Char(face, letter, FT_LOAD_RENDER | flags) == 0);
    slot = face->glyph;
    CHECK(slot->bitmap.width > 0 && slot->bitmap.rows > 0);
    put32(&b, slot->bitmap.width);
    put32(&b, slot->bitmap.rows);
    put32(&b, (uint32_t)slot->bitmap_left);
    put32(&b, (uint32_t)slot->bitmap_top);
    put32(&b, (uint32_t)slot->advance.x);

    for(unsigned y = 0; y < slot->bitmap.rows; y++)
        put(&b, slot->bitmap.buffer + (ptrdiff_t)y * slot->bitmap.pitch, slot->bitmap.width);

    return b;
}

/* A font in memory draws its letters as the TrueType one does. */
static void same_letters(FT_Library library, const Buffer *font, FT_Face expected)
{
    FT_Face face;

    CHECK(FT_New_Memory_Face(library, font->data, (FT_Long)font->size, 0, &face) == 0);
    CHECK(strcmp(face->family_name, expected->family_name) == 0);

    for(const char *letter = "Ag@9"; *letter != '\0'; letter++)
    {
        Buffer a = render(expected, (unsigned)*letter, 0), b = render(face, (unsigned)*letter, 0);

        CHECK(a.size == b.size && memcmp(a.data, b.data, a.size) == 0);
        free(a.data);
        free(b.data);
    }

    CHECK(FT_Done_Face(face) == 0);
}

/* WOFF: an SFNT whose tables zlib compresses. */
static Buffer make_woff(uint32_t flavor, const Table *tables, unsigned count)
{
    Buffer b     = {0};
    size_t total = 12 + 16 * (size_t)count;

    put32(&b, 0x774f4646); /* wOFF */
    put32(&b, flavor);
    put32(&b, 0);
    put16(&b, count);
    put16(&b, 0);
    put32(&b, 0);
    put(&b, NULL, 24);
    put(&b, NULL, 20 * (size_t)count);

    for(unsigned i = 0; i < count; i++)
    {
        uLongf         size = compressBound(tables[i].length);
        unsigned char *out  = malloc(size);
        size_t         at = b.size, entry = 44 + 20 * (size_t)i;

        CHECK(out != NULL && compress2(out, &size, tables[i].data, tables[i].length, 9) == Z_OK);

        if(size >= tables[i].length)
        {
            size = tables[i].length;
            put(&b, tables[i].data, size);
        }
        else
            put(&b, out, size);

        put(&b, NULL, padded(b.size) - b.size);
        set32(&b, entry, tables[i].tag);
        set32(&b, entry + 4, (uint32_t)at);
        set32(&b, entry + 8, (uint32_t)size);
        set32(&b, entry + 12, tables[i].length);
        total += padded(tables[i].length);
        free(out);
    }

    set32(&b, 8, (uint32_t)b.size);
    set32(&b, 16, (uint32_t)total);
    return b;
}

static void put_base128(Buffer *b, uint32_t value)
{
    int shift = 28;

    while(shift > 0 && value >> shift == 0)
        shift -= 7;

    for(; shift > 0; shift -= 7)
        put8(b, 0x80 | (value >> shift & 0x7f));

    put8(b, value & 0x7f);
}

/* WOFF2: one Brotli stream of all the tables, glyf and loca last and together, and left as they are. */
static Buffer make_woff2(uint32_t flavor, const Table *tables, unsigned count)
{
    static const uint32_t last[] = {0x676c7966, 0x6c6f6361}; /* glyf, loca */
    Buffer                b = {0}, all = {0};
    size_t                total = 12 + 16 * (size_t)count;

    put32(&b, 0x774f4632); /* wOF2 */
    put32(&b, flavor);
    put32(&b, 0);
    put16(&b, count);
    put16(&b, 0);
    put(&b, NULL, 32);

    for(int pass = 0; pass < 3; pass++)
        for(unsigned i = 0; i < count; i++)
        {
            int which = tables[i].tag == last[0] ? 1 : tables[i].tag == last[1] ? 2 : 0;

            if(which != pass)
                continue;

            put8(&b, which != 0 ? 0xff : 0x3f); /* The tag follows; glyf and loca are not transformed. */
            put32(&b, tables[i].tag);
            put_base128(&b, tables[i].length);
            put(&all, tables[i].data, tables[i].length);
            total += padded(tables[i].length);
        }

    size_t         size = BrotliEncoderMaxCompressedSize(all.size);
    unsigned char *out  = malloc(size);

    CHECK(out != NULL && BrotliEncoderCompress(5, 22, BROTLI_MODE_FONT, all.size, all.data, &size, out));
    put(&b, out, size);
    put(&b, NULL, padded(b.size) - b.size);
    set32(&b, 8, (uint32_t)b.size);
    set32(&b, 16, (uint32_t)total);
    set32(&b, 20, (uint32_t)size);
    free(out);
    free(all.data);
    return b;
}

/* The font with an sbix table whose one strike, of 32 pixels, has a PNG picture of one colour for a glyph. */
static Buffer make_sbix(uint32_t flavor, const Table *tables, unsigned count, unsigned glyphs, unsigned glyph)
{
    unsigned char  pixels[8 * 8 * 4];
    unsigned char  picture[1024];
    png_image      image  = {0};
    png_alloc_size_t size = sizeof(picture);
    Buffer         sbix = {0}, b = {0};

    for(size_t i = 0; i < sizeof(pixels); i += 4)
        memcpy(pixels + i, "\x20\x80\xe0\xff", 4); /* red, green, blue, alpha */

    image.version = PNG_IMAGE_VERSION;
    image.width = image.height = 8;
    image.format = PNG_FORMAT_RGBA;
    CHECK(png_image_write_to_memory(&image, picture, &size, 0, pixels, 0, NULL));

    put16(&sbix, 1);
    put16(&sbix, 1);
    put32(&sbix, 1);
    put32(&sbix, 12);
    put16(&sbix, 32);
    put16(&sbix, 72);

    uint32_t start = 4 + 4 * (glyphs + 1);

    for(unsigned i = 0; i <= glyphs; i++)
        put32(&sbix, i <= glyph ? start : start + 8 + (uint32_t)size);

    put16(&sbix, 0);
    put16(&sbix, 0);
    put(&sbix, "png ", 4);
    put(&sbix, picture, size);

    unsigned all = count + 1;
    size_t   at  = 12 + 16 * (size_t)all;

    put32(&b, flavor);
    put16(&b, all);
    put(&b, NULL, 6);

    for(unsigned i = 0; i < all; i++)
    {
        uint32_t length = i < count ? tables[i].length : (uint32_t)sbix.size;

        put32(&b, i < count ? tables[i].tag : 0x73626978); /* sbix */
        put32(&b, 0);
        put32(&b, (uint32_t)at);
        put32(&b, length);
        at += padded(length);
    }

    for(unsigned i = 0; i < all; i++)
    {
        if(i < count)
            put(&b, tables[i].data, tables[i].length);
        else
            put(&b, sbix.data, sbix.size);

        put(&b, NULL, padded(b.size) - b.size);
    }

    free(sbix.data);
    return b;
}

/* A BDF font of one glyph, an arrow of 4 by 3 pixels: a bitmap font, read by a driver of its own. */
static void bdf(FT_Library library)
{
    static const char    font[] = "STARTFONT 2.1\nFONT -a-b-medium-r-normal--3-30-75-75-c-40-iso10646-1\nSIZE 3 75 75\n"
                                  "FONTBOUNDINGBOX 4 3 0 0\nSTARTPROPERTIES 2\nFONT_ASCENT 3\nFONT_DESCENT 0\n"
                                  "ENDPROPERTIES\nCHARS 1\nSTARTCHAR A\nENCODING 65\nSWIDTH 1000 0\nDWIDTH 4 0\n"
                                  "BBX 4 3 0 0\nBITMAP\n20\nF0\n20\nENDCHAR\nENDFONT\n";
    static const uint8_t rows[] = {0x20, 0xf0, 0x20};
    FT_Face              face;

    CHECK(FT_New_Memory_Face(library, (const FT_Byte *)font, (FT_Long)(sizeof(font) - 1), 0, &face) == 0);
    CHECK(FT_Select_Size(face, 0) == 0 && FT_Load_Char(face, 'A', FT_LOAD_RENDER | FT_LOAD_MONOCHROME) == 0);
    CHECK(face->glyph->bitmap.width == 4 && face->glyph->bitmap.rows == 3);

    for(int y = 0; y < 3; y++)
        CHECK(face->glyph->bitmap.buffer[y * face->glyph->bitmap.pitch] == rows[y]);

    CHECK(FT_Done_Face(face) == 0);
}

int main(void)
{
    static const char *modules[] = {"truetype", "type1", "cff", "t1cid", "pfr", "type42", "winfonts", "pcf", "bdf",
                                    "sfnt", "autofitter", "smooth", "raster1", "sdf", "ot-svg"};
    static Table       tables[64];
    FT_Library         library;
    FT_Face            face;
    FT_Int             major, minor, patch;
    long               length;
    unsigned char     *ttf;
    FILE              *file;

    CHECK(FT_Init_FreeType(&library) == 0);
    FT_Library_Version(library, &major, &minor, &patch);
    CHECK(major == FREETYPE_MAJOR && minor == FREETYPE_MINOR && patch == FREETYPE_PATCH);

    for(size_t i = 0; i < sizeof(modules) / sizeof(modules[0]); i++)
        CHECK(FT_Get_Module(library, modules[i]) != NULL);

    /* A font by its file's name, hinted by its own instructions and by FreeType's hinter. */
    CHECK(FT_New_Face(library, "ARIMO.TTF", 0, &face) == 0);
    CHECK(strcmp(face->family_name, "Arimo") == 0 && FT_IS_SCALABLE(face));

    Buffer own = render(face, 'A', 0), automatic = render(face, 'A', FT_LOAD_FORCE_AUTOHINT);

    free(own.data);
    free(automatic.data);

    file = fopen("ARIMO.TTF", "rb");
    CHECK(file != NULL && fseek(file, 0, SEEK_END) == 0);
    length = ftell(file);
    CHECK(length > 12 && fseek(file, 0, SEEK_SET) == 0);
    ttf = malloc((size_t)length);
    CHECK(ttf != NULL && fread(ttf, 1, (size_t)length, file) == (size_t)length);
    fclose(file);

    uint32_t flavor = get32(ttf);
    unsigned count  = get16(ttf + 4);

    CHECK(count < sizeof(tables) / sizeof(tables[0]));

    for(unsigned i = 0; i < count; i++)
    {
        const unsigned char *entry = ttf + 12 + 16 * (size_t)i;

        tables[i].tag    = get32(entry);
        tables[i].data   = ttf + get32(entry + 8);
        tables[i].length = get32(entry + 12);
    }

    Buffer woff = make_woff(flavor, tables, count);

    CHECK(woff.size < (size_t)length);
    same_letters(library, &woff, face);

    Buffer woff2 = make_woff2(flavor, tables, count);

    CHECK(woff2.size < woff.size);
    same_letters(library, &woff2, face);

    unsigned glyph = FT_Get_Char_Index(face, 'A');
    Buffer   sbix  = make_sbix(flavor, tables, count, (unsigned)face->num_glyphs, glyph);
    FT_Face  colour;

    CHECK(FT_New_Memory_Face(library, sbix.data, (FT_Long)sbix.size, 0, &colour) == 0);
    CHECK(FT_HAS_COLOR(colour) && FT_Select_Size(colour, 0) == 0);
    CHECK(FT_Load_Glyph(colour, glyph, FT_LOAD_COLOR) == 0);
    CHECK(colour->glyph->bitmap.pixel_mode == FT_PIXEL_MODE_BGRA);
    CHECK(colour->glyph->bitmap.width == 8 && colour->glyph->bitmap.rows == 8);
    CHECK(memcmp(colour->glyph->bitmap.buffer, "\xe0\x80\x20\xff", 4) == 0);
    CHECK(FT_Done_Face(colour) == 0);

    bdf(library);
    CHECK(FT_Done_Face(face) == 0);
    CHECK(FT_Done_FreeType(library) == 0);
    free(woff.data);
    free(woff2.data);
    free(sbix.data);
    free(ttf);
    puts("fttest: ok");
    return 0;
}