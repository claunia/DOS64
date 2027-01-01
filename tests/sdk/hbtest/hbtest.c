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
 * @file hbtest.c
 * @brief Checks the SDK's HarfBuzz: shaping, with its own font functions and FreeType's, threads, subsetting and its
 * two outputs.
 *
 * It takes ARIMO.TTF, a TrueType font with Latin and Hebrew letters, from the current directory.
 */

#include <hb-ft.h>
#include <hb-ot.h>
#include <hb-raster.h>
#include <hb-subset.h>
#include <hb-vector.h>
#include <hb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <threads.h>

#define CHECK(condition)                                                       \
    do                                                                         \
    {                                                                          \
        if(!(condition))                                                       \
        {                                                                      \
            printf("hbtest: line %d: %s\n", __LINE__, #condition);             \
            exit(1);                                                           \
        }                                                                      \
    } while(0)

static hb_buffer_t *shape(hb_font_t *font, const char *text, const char *feature)
{
    hb_buffer_t *buffer = hb_buffer_create();
    hb_feature_t off;

    hb_buffer_add_utf8(buffer, text, -1, 0, -1);
    hb_buffer_guess_segment_properties(buffer);

    if(feature != NULL)
        CHECK(hb_feature_from_string(feature, -1, &off));

    hb_shape(font, buffer, &off, feature != NULL ? 1 : 0);
    CHECK(hb_buffer_allocation_successful(buffer));
    return buffer;
}

/* The glyph a letter has in the font, without shaping. */
static hb_codepoint_t glyph_of(hb_font_t *font, hb_codepoint_t letter)
{
    hb_codepoint_t glyph = 0;

    CHECK(hb_font_get_nominal_glyph(font, letter, &glyph));
    return glyph;
}

static void latin(hb_font_t *font)
{
    hb_buffer_t         *kerned = shape(font, "AVATAR", NULL), *plain = shape(font, "AVATAR", "-kern");
    unsigned             count  = 0;
    hb_glyph_info_t     *info   = hb_buffer_get_glyph_infos(kerned, &count);
    hb_glyph_position_t *close  = hb_buffer_get_glyph_positions(kerned, NULL);
    hb_glyph_position_t *apart  = hb_buffer_get_glyph_positions(plain, NULL);

    CHECK(count == 6);

    for(unsigned i = 0; i < count; i++)
    {
        CHECK(info[i].codepoint == glyph_of(font, (unsigned char)"AVATAR"[i]) && info[i].cluster == i);
        CHECK(apart[i].x_advance == hb_font_get_glyph_h_advance(font, info[i].codepoint));
    }

    /* "AV" are brought together. */
    CHECK(close[0].x_advance < apart[0].x_advance);
    hb_buffer_destroy(kerned);
    hb_buffer_destroy(plain);
}

static void scripts(hb_font_t *font)
{
    /* Hebrew goes from right to left: the glyphs come in the order they are drawn in. */
    hb_buffer_t     *hebrew = shape(font, "\xd7\xa9\xd7\x9c\xd7\x95\xd7\x9d", NULL);
    unsigned         count  = 0;
    hb_glyph_info_t *info   = hb_buffer_get_glyph_infos(hebrew, &count);

    CHECK(hb_buffer_get_direction(hebrew) == HB_DIRECTION_RTL && count == 4);
    CHECK(info[0].codepoint == glyph_of(font, 0x5dd) && info[3].codepoint == glyph_of(font, 0x5e9));
    CHECK(info[0].cluster == 6 && info[3].cluster == 0);
    hb_buffer_destroy(hebrew);

    /* A letter and a combining accent are the font's accented letter. */
    hb_buffer_t *accented = shape(font, "e\xcc\x81", NULL);

    info = hb_buffer_get_glyph_infos(accented, &count);
    CHECK(count == 1 && info[0].codepoint == glyph_of(font, 0xe9));
    hb_buffer_destroy(accented);
}

/* With FreeType's font functions the glyphs are the same, and the advances are FreeType's. */
static void freetype(hb_font_t *font)
{
    FT_Library library;
    FT_Face    face;

    CHECK(FT_Init_FreeType(&library) == 0 && FT_New_Face(library, "ARIMO.TTF", 0, &face) == 0);
    CHECK(FT_Set_Pixel_Sizes(face, 0, 64) == 0);

    hb_font_t *other = hb_ft_font_create_referenced(face);

    hb_ft_font_set_load_flags(other, FT_LOAD_NO_HINTING);

    hb_buffer_t         *ours = shape(font, "Office", "-kern"), *theirs = shape(other, "Office", "-kern");
    unsigned             count = 0, other_count = 0;
    hb_glyph_info_t     *a = hb_buffer_get_glyph_infos(ours, &count);
    hb_glyph_info_t     *b = hb_buffer_get_glyph_infos(theirs, &other_count);
    hb_glyph_position_t *p = hb_buffer_get_glyph_positions(theirs, NULL);

    CHECK(count == other_count && count > 0);

    for(unsigned i = 0; i < count; i++)
    {
        CHECK(a[i].codepoint == b[i].codepoint);
        CHECK(FT_Load_Glyph(face, b[i].codepoint, FT_LOAD_NO_HINTING) == 0);
        CHECK(labs(p[i].x_advance - face->glyph->advance.x) <= 16);
    }

    hb_buffer_destroy(ours);
    hb_buffer_destroy(theirs);
    hb_font_destroy(other);
    CHECK(FT_Done_Face(face) == 0 && FT_Done_FreeType(library) == 0);
}

/* Threads share a font, and what HarfBuzz makes once for it. */
static int shaper(void *argument)
{
    for(int i = 0; i < 200; i++)
    {
        hb_buffer_t *buffer = shape(argument, "Threads of one font", NULL);

        CHECK(hb_buffer_get_length(buffer) == 19);
        hb_buffer_destroy(buffer);
    }

    return 0;
}

static void threads(hb_font_t *font)
{
    thrd_t thread[3];

    for(int i = 0; i < 3; i++)
        CHECK(thrd_create(&thread[i], shaper, font) == thrd_success);

    for(int i = 0; i < 3; i++)
        CHECK(thrd_join(thread[i], NULL) == thrd_success);
}

static void subset(hb_face_t *face)
{
    hb_subset_input_t *input = hb_subset_input_create_or_fail();

    CHECK(input != NULL);
    hb_set_add(hb_subset_input_unicode_set(input), 'A');
    hb_set_add(hb_subset_input_unicode_set(input), 'B');

    hb_face_t *small = hb_subset_or_fail(face, input);

    CHECK(small != NULL);

    hb_blob_t     *blob = hb_face_reference_blob(small);
    hb_font_t     *font = hb_font_create(small);
    hb_codepoint_t glyph;

    CHECK(hb_blob_get_length(blob) > 0 && hb_blob_get_length(blob) < 40000);
    CHECK(hb_face_get_glyph_count(small) < 10);
    CHECK(hb_font_get_nominal_glyph(font, 'A', &glyph) && glyph != 0);
    CHECK(!hb_font_get_nominal_glyph(font, 'C', &glyph));
    hb_font_destroy(font);
    hb_blob_destroy(blob);
    hb_face_destroy(small);
    hb_subset_input_destroy(input);
}

/* A glyph as pixels, and as PNG, and as SVG. */
static void outputs(hb_font_t *font)
{
    hb_codepoint_t     glyph = glyph_of(font, 'O');
    hb_glyph_extents_t extents;
    hb_raster_draw_t  *raster = hb_raster_draw_create_or_fail();

    CHECK(raster != NULL && hb_font_get_glyph_extents(font, glyph, &extents));
    /* The font's units are 2048 to the em: 32 of them to a pixel. */
    hb_raster_draw_set_scale_factor(raster, 32, 32);
    CHECK(hb_raster_draw_set_glyph_extents(raster, &extents));
    hb_raster_draw_glyph(raster, font, glyph);

    hb_raster_image_t  *image = hb_raster_draw_render(raster);
    hb_raster_extents_t size;

    CHECK(image != NULL);
    hb_raster_image_get_extents(image, &size);
    CHECK(size.width > 20 && size.width < 80 && size.height > 20 && size.height < 80);

    const uint8_t *pixels = hb_raster_image_get_buffer(image);

    /* An O is empty in its middle, and inked somewhere. */
    CHECK(pixels[(size.height / 2) * size.stride + size.width / 2] == 0);

    unsigned inked = 0;

    for(unsigned y = 0; y < size.height; y++)
        for(unsigned x = 0; x < size.width; x++)
            inked += pixels[y * size.stride + x] == 255;

    CHECK(inked > 50);

    hb_raster_image_destroy(image);
    hb_raster_draw_destroy(raster);

    /* PNG pictures are of colour images. */
    hb_raster_image_t  *colour = hb_raster_image_create_or_fail();
    hb_raster_extents_t small  = {0, 0, 16, 8, 0};

    CHECK(colour != NULL && hb_raster_image_configure(colour, HB_RASTER_FORMAT_BGRA32, &small));
    hb_raster_image_clear(colour);

    hb_blob_t         *png    = hb_raster_image_serialize_to_png_or_fail(colour);
    hb_raster_image_t *loaded = hb_raster_image_create_or_fail();

    CHECK(png != NULL && memcmp(hb_blob_get_data(png, NULL), "\x89PNG", 4) == 0);
    CHECK(loaded != NULL && hb_raster_image_deserialize_from_png_or_fail(loaded, png));
    hb_raster_image_get_extents(loaded, &size);
    CHECK(size.width == 16 && size.height == 8);
    hb_blob_destroy(png);
    hb_raster_image_destroy(loaded);
    hb_raster_image_destroy(colour);

    hb_vector_draw_t *vector = hb_vector_draw_create_or_fail(HB_VECTOR_FORMAT_SVG);

    CHECK(vector != NULL);
    hb_vector_draw_glyph(vector, font, glyph, HB_VECTOR_EXTENTS_MODE_EXPAND);

    hb_blob_t *svg    = hb_vector_draw_render(vector);
    unsigned   length = 0;

    CHECK(svg != NULL);

    const char *text = hb_blob_get_data(svg, &length);
    char       *copy = calloc(1, length + 1);

    CHECK(copy != NULL);
    memcpy(copy, text, length);
    CHECK(strstr(copy, "<svg") != NULL && strstr(copy, "<path") != NULL);
    free(copy);
    hb_blob_destroy(svg);
    hb_vector_draw_destroy(vector);
}

int main(void)
{
    CHECK(strcmp(hb_version_string(), HB_VERSION_STRING) == 0);

    hb_blob_t *blob = hb_blob_create_from_file_or_fail("ARIMO.TTF");

    CHECK(blob != NULL);

    hb_face_t *face = hb_face_create(blob, 0);
    hb_font_t *font = hb_font_create(face);

    CHECK(hb_face_get_upem(face) == 2048 && hb_face_get_glyph_count(face) > 500);
    threads(font);
    latin(font);
    scripts(font);
    freetype(font);
    subset(face);
    outputs(font);
    hb_font_destroy(font);
    hb_face_destroy(face);
    hb_blob_destroy(blob);
    puts("hbtest: ok");
    return 0;
}