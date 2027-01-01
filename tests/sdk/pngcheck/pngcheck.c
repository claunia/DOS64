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
 * @file pngcheck.c
 * @brief PNGCHECK.EXE, the check of the SDK's libpng: images written and read back, in memory and in a file.
 */

#include <png.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WIDTH  67
#define HEIGHT 45

static int failures;

#define CHECK(condition) check((condition), #condition, __LINE__)

static void check(int condition, const char *what, int line)
{
    if(condition) return;

    printf("pngcheck: line %d: %s\n", line, what);
    failures++;
}

/* Smooth runs and noise, so that the encoder takes each of its filters. */
static void picture(unsigned char *pixels, size_t size)
{
    unsigned seed = 1;

    for(size_t i = 0; i < size; i++)
    {
        seed      = seed * 1103515245 + 12345;
        pixels[i] = (unsigned char)((i * 4 / size) & 1 ? seed >> 16 : i * 3 + i / 200);
    }
}

/* The simplified API, in memory, for one format. */
static void memory(png_uint_32 format)
{
    static unsigned char file[WIDTH * HEIGHT * 10];

    png_image image = {.version = PNG_IMAGE_VERSION, .width = WIDTH, .height = HEIGHT, .format = format};

    const size_t     size   = PNG_IMAGE_SIZE(image);
    unsigned char   *pixels = malloc(size), *back = malloc(size);
    png_alloc_size_t length = sizeof(file);

    CHECK(pixels && back);

    if(!pixels || !back) return;

    picture(pixels, size);
    CHECK(png_image_write_to_memory(&image, file, &length, 0, pixels, 0, NULL));

    png_image read = {.version = PNG_IMAGE_VERSION};

    CHECK(png_image_begin_read_from_memory(&read, file, length));
    CHECK(read.width == WIDTH && read.height == HEIGHT);
    read.format = format;
    CHECK(png_image_finish_read(&read, NULL, back, 0, NULL));
    CHECK(!memcmp(pixels, back, size));

    // Damaged data is refused.
    file[length / 2] ^= 0x55;

    png_image damaged = {.version = PNG_IMAGE_VERSION};
    int       refused = !png_image_begin_read_from_memory(&damaged, file, length);

    if(!refused)
    {
        damaged.format = format;
        refused        = !png_image_finish_read(&damaged, NULL, back, 0, NULL);
    }

    CHECK(refused && damaged.message[0]);
    free(pixels);
    free(back);
}

static unsigned char pixels[HEIGHT][WIDTH * 3], back[HEIGHT][WIDTH * 3];

/* The classic API writes an interlaced file with a text. */
static void write_file(void)
{
    png_bytep rows[HEIGHT];
    char      key[] = "Title", text[] = "DOS64";
    png_text  comment = {.compression = PNG_TEXT_COMPRESSION_NONE, .key = key, .text = text};

    picture(&pixels[0][0], sizeof(pixels));

    for(int y = 0; y < HEIGHT; y++) rows[y] = pixels[y];

    FILE       *stream = fopen("PNGCHECK.PNG", "wb");
    png_structp png    = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    png_infop   info   = png_create_info_struct(png);

    CHECK(stream && png && info);

    if(!stream) return;

    if(setjmp(png_jmpbuf(png)))
        CHECK(!"writing");
    else
    {
        png_init_io(png, stream);
        png_set_IHDR(png, info, WIDTH, HEIGHT, 8, PNG_COLOR_TYPE_RGB, PNG_INTERLACE_ADAM7,
                     PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
        png_set_text(png, info, &comment, 1);
        png_set_rows(png, info, rows);
        png_write_png(png, info, PNG_TRANSFORM_IDENTITY, NULL);
    }

    png_destroy_write_struct(&png, &info);
    CHECK(!fclose(stream));
}

/* And reads it back. */
static void read_file(void)
{
    png_bytep rows[HEIGHT];

    for(int y = 0; y < HEIGHT; y++) rows[y] = back[y];

    FILE       *stream = fopen("PNGCHECK.PNG", "rb");
    png_structp png    = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    png_infop   info   = png_create_info_struct(png);

    CHECK(stream && png && info);

    if(!stream) return;

    if(setjmp(png_jmpbuf(png)))
        CHECK(!"reading");
    else
    {
        png_textp texts;
        int       count = 0;

        png_init_io(png, stream);
        png_read_info(png, info);
        CHECK(png_get_image_width(png, info) == WIDTH && png_get_interlace_type(png, info) == PNG_INTERLACE_ADAM7);
        CHECK(png_get_text(png, info, &texts, &count) == 1 && !strcmp(texts[0].text, "DOS64"));
        png_set_interlace_handling(png);
        png_read_update_info(png, info);
        png_read_image(png, rows);
        png_read_end(png, NULL);
        CHECK(!memcmp(pixels, back, sizeof(pixels)));
    }

    png_destroy_read_struct(&png, &info, NULL);
    fclose(stream);
    remove("PNGCHECK.PNG");
}

int main(void)
{
    CHECK(png_access_version_number() == PNG_LIBPNG_VER);

    // Three and four bytes a pixel are what the SSE2 filters take.
    memory(PNG_FORMAT_GRAY);
    memory(PNG_FORMAT_RGB);
    memory(PNG_FORMAT_RGBA);
    memory(PNG_FORMAT_LINEAR_Y);  // 16 bits a pixel; with alpha they would be premultiplied.
    write_file();
    read_file();

    if(!failures) puts("pngcheck: ok");

    return failures ? 1 : 0;
}