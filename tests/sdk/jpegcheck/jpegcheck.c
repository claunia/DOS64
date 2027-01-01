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
 * @file jpegcheck.c
 * @brief JPEGCHEK.EXE, the check of the SDK's libjpeg-turbo: its two APIs, in memory and in a file.
 *
 * Its bit-exact output is checked by libjpeg-turbo's own tests of cjpeg, djpeg and jpegtran.
 */

#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <jpeglib.h>
#include <turbojpeg.h>

#define WIDTH  227
#define HEIGHT 149

static int failures;

#define CHECK(condition) check((condition), #condition, __LINE__)

static void check(int condition, const char *what, int line)
{
    if(condition) return;

    printf("jpegcheck: line %d: %s\n", line, what);
    failures++;
}

/* Smooth gradients, which come back close to what they were. */
static unsigned char pixels[HEIGHT][WIDTH * 3], back[HEIGHT][WIDTH * 3];

static void picture(void)
{
    for(int y = 0; y < HEIGHT; y++)
        for(int x = 0; x < WIDTH; x++)
        {
            pixels[y][x * 3]     = (unsigned char)x;
            pixels[y][x * 3 + 1] = (unsigned char)y;
            pixels[y][x * 3 + 2] = (unsigned char)((x + y) / 2);
        }
}

/* The greatest difference of a sample. */
static int difference(void)
{
    int worst = 0;

    for(int y = 0; y < HEIGHT; y++)
        for(int x = 0; x < WIDTH * 3; x++)
            if(abs(pixels[y][x] - back[y][x]) > worst) worst = abs(pixels[y][x] - back[y][x]);

    return worst;
}

struct error
{
    struct jpeg_error_mgr manager;
    jmp_buf               back;
};

static void fail(j_common_ptr common) { longjmp(((struct error *)common->err)->back, 1); }

static void quiet(j_common_ptr common) { (void)common; }

static void write_file(void)
{
    struct jpeg_compress_struct compress;
    struct jpeg_error_mgr       error;
    FILE                       *file = fopen("CHECK.JPG", "wb");

    CHECK(file != NULL);

    if(!file) return;

    compress.err = jpeg_std_error(&error);
    jpeg_create_compress(&compress);
    jpeg_stdio_dest(&compress, file);
    compress.image_width      = WIDTH;
    compress.image_height     = HEIGHT;
    compress.input_components = 3;
    compress.in_color_space   = JCS_RGB;
    jpeg_set_defaults(&compress);
    jpeg_set_quality(&compress, 95, TRUE);
    jpeg_simple_progression(&compress);
    jpeg_start_compress(&compress, TRUE);

    while(compress.next_scanline < HEIGHT)
    {
        JSAMPROW row = pixels[compress.next_scanline];

        jpeg_write_scanlines(&compress, &row, 1);
    }

    jpeg_finish_compress(&compress);
    jpeg_destroy_compress(&compress);
    CHECK(!fclose(file));
}

static void read_file(void)
{
    struct jpeg_decompress_struct decompress;
    struct error                  error;
    FILE                         *file = fopen("CHECK.JPG", "rb");

    CHECK(file != NULL);

    if(!file) return;

    decompress.err           = jpeg_std_error(&error.manager);
    error.manager.error_exit = fail;

    if(setjmp(error.back))
        CHECK(!"reading");
    else
    {
        jpeg_create_decompress(&decompress);
        jpeg_stdio_src(&decompress, file);
        jpeg_read_header(&decompress, TRUE);
        CHECK(decompress.image_width == WIDTH && decompress.progressive_mode);
        jpeg_start_decompress(&decompress);

        while(decompress.output_scanline < HEIGHT)
        {
            JSAMPROW row = back[decompress.output_scanline];

            jpeg_read_scanlines(&decompress, &row, 1);
        }

        jpeg_finish_decompress(&decompress);
        CHECK(difference() < 12);
    }

    jpeg_destroy_decompress(&decompress);
    fclose(file);
    remove("CHECK.JPG");
}

/* What is not a JPEG image is an error of the program's handler. */
static void refused(void)
{
    static const unsigned char            text[] = "not an image";
    static struct jpeg_decompress_struct decompress;
    static struct error                   error;

    decompress.err                = jpeg_std_error(&error.manager);
    error.manager.error_exit      = fail;
    error.manager.output_message  = quiet;

    if(!setjmp(error.back))
    {
        jpeg_create_decompress(&decompress);
        jpeg_mem_src(&decompress, text, sizeof(text));
        jpeg_read_header(&decompress, TRUE);
        CHECK(!"refused");
    }

    jpeg_destroy_decompress(&decompress);
}

/* TurboJPEG, in memory, lossy with each subsampling and then lossless. */
static void turbo(int subsampling, int lossless, int arithmetic)
{
    tjhandle       compressor = tj3Init(TJINIT_COMPRESS), decompressor = tj3Init(TJINIT_DECOMPRESS);
    unsigned char *image = NULL;
    size_t         size  = 0;

    CHECK(compressor && decompressor);

    if(!compressor || !decompressor) return;

    tj3Set(compressor, TJPARAM_SUBSAMP, subsampling);
    tj3Set(compressor, TJPARAM_QUALITY, 95);
    tj3Set(compressor, TJPARAM_LOSSLESS, lossless);
    tj3Set(compressor, TJPARAM_ARITHMETIC, arithmetic);
    CHECK(!tj3Compress8(compressor, &pixels[0][0], WIDTH, 0, HEIGHT, TJPF_RGB, &image, &size));
    CHECK(!tj3DecompressHeader(decompressor, image, size));
    CHECK(tj3Get(decompressor, TJPARAM_JPEGWIDTH) == WIDTH && tj3Get(decompressor, TJPARAM_JPEGHEIGHT) == HEIGHT);
    CHECK(!tj3Decompress8(decompressor, image, size, &back[0][0], 0, TJPF_RGB));
    CHECK(lossless ? !difference() : difference() < 16);

    tj3Free(image);
    tj3Destroy(compressor);
    tj3Destroy(decompressor);
}

int main(void)
{
    picture();
    write_file();
    read_file();
    refused();
    turbo(TJSAMP_444, 0, 0);
    turbo(TJSAMP_420, 0, 0);
    turbo(TJSAMP_422, 0, 1);
    turbo(TJSAMP_444, 1, 0);

    if(!failures) puts("jpegcheck: ok");

    return failures ? 1 : 0;
}