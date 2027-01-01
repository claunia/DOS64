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
 * @file avifcheck.c
 * @brief Writes an AVIF image without loss with libavif and libaom, reads it with dav1d, and compares it with what it
 * was.
 *
 * Prints "avifcheck: ok" when it comes back exactly.
 */

#include <avif/avif.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define WIDTH  176
#define HEIGHT 144

/* A sample of the image: slopes. */
static uint8_t sample(int x, int y, int channel)
{
    return (uint8_t)((channel == 0 ? x + y : channel == 1 ? x * 2 : y * 2) % 200 + 20);
}

static int write_image(avifRWData *file)
{
    avifImage   *image   = avifImageCreate(WIDTH, HEIGHT, 8, AVIF_PIXEL_FORMAT_YUV444);
    avifEncoder *encoder = avifEncoderCreate();

    if(!image || !encoder) return 0;

    // The samples of the RGB image are stored as they are, which loses nothing.
    image->matrixCoefficients = AVIF_MATRIX_COEFFICIENTS_IDENTITY;
    image->yuvRange           = AVIF_RANGE_FULL;

    avifRGBImage rgb;

    avifRGBImageSetDefaults(&rgb, image);
    rgb.format = AVIF_RGB_FORMAT_RGB;

    if(avifRGBImageAllocatePixels(&rgb) != AVIF_RESULT_OK) return 0;

    for(int y = 0; y < HEIGHT; y++)
        for(int x = 0; x < WIDTH; x++)
            for(int channel = 0; channel < 3; channel++)
                rgb.pixels[y * rgb.rowBytes + x * 3 + channel] = sample(x, y, channel);

    encoder->codecChoice = AVIF_CODEC_CHOICE_AOM;
    encoder->quality     = AVIF_QUALITY_LOSSLESS;
    encoder->speed       = 8;
    encoder->maxThreads  = 4;

    int written = avifImageRGBToYUV(image, &rgb) == AVIF_RESULT_OK &&
                  avifEncoderWrite(encoder, image, file) == AVIF_RESULT_OK;

    avifRGBImageFreePixels(&rgb);
    avifEncoderDestroy(encoder);
    avifImageDestroy(image);

    return written;
}

static int read_image(const avifRWData *file)
{
    avifDecoder *decoder = avifDecoderCreate();
    avifImage   *image   = avifImageCreateEmpty();

    if(!decoder || !image) return 0;

    decoder->codecChoice = AVIF_CODEC_CHOICE_DAV1D;
    decoder->maxThreads  = 4;

    if(avifDecoderReadMemory(decoder, image, file->data, file->size) != AVIF_RESULT_OK) return 0;

    avifRGBImage rgb;

    avifRGBImageSetDefaults(&rgb, image);
    rgb.format     = AVIF_RGB_FORMAT_RGB;
    rgb.maxThreads = 4;

    int same = image->width == WIDTH && image->height == HEIGHT &&
               avifRGBImageAllocatePixels(&rgb) == AVIF_RESULT_OK && avifImageYUVToRGB(image, &rgb) == AVIF_RESULT_OK;

    for(int y = 0; same && y < HEIGHT; y++)
        for(int x = 0; x < WIDTH; x++)
            for(int channel = 0; channel < 3; channel++)
                if(rgb.pixels[y * rgb.rowBytes + x * 3 + channel] != sample(x, y, channel)) same = 0;

    avifRGBImageFreePixels(&rgb);
    avifImageDestroy(image);
    avifDecoderDestroy(decoder);

    return same;
}

int main(void)
{
    avifRWData file = AVIF_DATA_EMPTY;

    if(!write_image(&file) || !read_image(&file))
    {
        printf("avifcheck: libavif %s failed, with %u bytes written\n", avifVersion(), (unsigned)file.size);
        return 1;
    }

    avifRWDataFree(&file);
    puts("avifcheck: ok");

    return 0;
}