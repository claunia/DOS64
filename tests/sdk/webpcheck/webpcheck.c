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
 * @file webpcheck.c
 * @brief Checks the SDK's libwebp: images encoded, with and without threads, decode again, lossless ones exactly; an
 * animation muxed and demuxed; sharp YUV conversion; and damaged data refused. Prints "webpcheck: ok".
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <webp/decode.h>
#include <webp/demux.h>
#include <webp/encode.h>
#include <webp/mux.h>
#include <webp/sharpyuv/sharpyuv.h>
#include <webp/sharpyuv/sharpyuv_csp.h>

#define WIDTH  640
#define HEIGHT 480
#define BYTES  (WIDTH * HEIGHT * 4)

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            printf("webpcheck: line %d: %s\n", __LINE__, #condition);                                                  \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

static void paint(uint8_t *rgba, int frame)
{
    for (int y = 0; y < HEIGHT; y++)
        for (int x = 0; x < WIDTH; x++)
        {
            uint8_t *p = rgba + 4 * (y * WIDTH + x);
            p[0]       = (uint8_t)(x / 3 + frame * 40);
            p[1]       = (uint8_t)(y / 2);
            p[2]       = (uint8_t)((x + y) / 5);
            p[3]       = (uint8_t)(255 - x / 8);
        }
}

// The sum of the differences of the colours, per pixel.
static unsigned difference(const uint8_t *a, const uint8_t *b)
{
    uint64_t sum = 0;

    for (int i = 0; i < BYTES; i++)
        if (i % 4 != 3) sum += (uint64_t)abs(a[i] - b[i]);

    return (unsigned)(sum / (WIDTH * HEIGHT));
}

static void decode(const WebPData *data, const uint8_t *expected, int threads, unsigned tolerance)
{
    WebPDecoderConfig config;
    CHECK(WebPInitDecoderConfig(&config));
    CHECK(WebPGetFeatures(data->bytes, data->size, &config.input) == VP8_STATUS_OK);
    CHECK(config.input.width == WIDTH && config.input.height == HEIGHT && config.input.has_alpha);
    config.output.colorspace = MODE_RGBA;
    config.options.use_threads = threads;
    CHECK(WebPDecode(data->bytes, data->size, &config) == VP8_STATUS_OK);
    CHECK(difference(config.output.u.RGBA.rgba, expected) <= tolerance);
    WebPFreeDecBuffer(&config.output);
}

static void still(const uint8_t *rgba, int lossless, int threads)
{
    WebPConfig       config;
    WebPPicture      picture;
    WebPMemoryWriter writer;

    CHECK(WebPConfigInit(&config) && WebPPictureInit(&picture));
    config.lossless     = lossless;
    config.quality      = 90;
    config.thread_level = threads;
    config.exact        = 1;
    CHECK(WebPValidateConfig(&config));

    picture.use_argb = lossless;
    picture.width    = WIDTH;
    picture.height   = HEIGHT;
    CHECK(WebPPictureImportRGBA(&picture, rgba, WIDTH * 4));
    WebPMemoryWriterInit(&writer);
    picture.writer     = WebPMemoryWrite;
    picture.custom_ptr = &writer;
    CHECK(WebPEncode(&config, &picture));
    WebPPictureFree(&picture);

    WebPData data = {writer.mem, writer.size};
    CHECK(data.size > 0 && data.size < BYTES / 2);
    decode(&data, rgba, threads, lossless ? 0 : 12);

    // Cut short, and not WebP at all.
    uint8_t *out = WebPDecodeRGBA(data.bytes, data.size / 2, NULL, NULL);
    CHECK(out == NULL);
    CHECK(!WebPGetInfo((const uint8_t *)"Not a WebP image, nor anything like one.", 40, NULL, NULL));
    WebPMemoryWriterClear(&writer);
}

static void animation(uint8_t *rgba)
{
    WebPAnimEncoderOptions options;
    CHECK(WebPAnimEncoderOptionsInit(&options));
    WebPAnimEncoder *encoder = WebPAnimEncoderNew(WIDTH, HEIGHT, &options);
    CHECK(encoder != NULL);

    for (int frame = 0; frame < 3; frame++)
    {
        WebPPicture picture;
        WebPConfig  config;
        CHECK(WebPPictureInit(&picture) && WebPConfigInit(&config));
        config.lossless  = 1;
        config.exact     = 1;
        picture.use_argb = 1;
        picture.width    = WIDTH;
        picture.height   = HEIGHT;
        paint(rgba, frame);
        CHECK(WebPPictureImportRGBA(&picture, rgba, WIDTH * 4));
        CHECK(WebPAnimEncoderAdd(encoder, &picture, frame * 100, &config));
        WebPPictureFree(&picture);
    }

    CHECK(WebPAnimEncoderAdd(encoder, NULL, 300, NULL));
    WebPData data = {NULL, 0};
    CHECK(WebPAnimEncoderAssemble(encoder, &data));
    WebPAnimEncoderDelete(encoder);

    FILE *file = fopen("WEBPCHEK.WBP", "wb");
    CHECK(file != NULL && fwrite(data.bytes, 1, data.size, file) == data.size && fclose(file) == 0);
    CHECK(remove("WEBPCHEK.WBP") == 0);

    WebPAnimDecoder *decoder = WebPAnimDecoderNew(&data, NULL);
    CHECK(decoder != NULL);
    WebPAnimInfo info;
    CHECK(WebPAnimDecoderGetInfo(decoder, &info) && info.frame_count == 3 && info.canvas_width == WIDTH);

    for (int frame = 0; frame < 3; frame++)
    {
        uint8_t *canvas = NULL;
        int      time   = 0;
        CHECK(WebPAnimDecoderGetNext(decoder, &canvas, &time) && time == (frame + 1) * 100);
        paint(rgba, frame);
        CHECK(difference(canvas, rgba) == 0);
    }

    CHECK(!WebPAnimDecoderHasMoreFrames(decoder));
    WebPAnimDecoderDelete(decoder);
    WebPDataClear(&data);
}

static void sharp_yuv(const uint8_t *rgba)
{
    static uint8_t                   y[WIDTH * HEIGHT], u[WIDTH * HEIGHT / 4], v[WIDTH * HEIGHT / 4];
    const SharpYuvConversionMatrix *matrix = SharpYuvGetConversionMatrix(kSharpYuvMatrixWebp);

    CHECK(matrix != NULL);
    CHECK(SharpYuvConvert(rgba, rgba + 1, rgba + 2, 4, WIDTH * 4, 8, y, WIDTH, u, WIDTH / 2, v, WIDTH / 2, 8, WIDTH,
                          HEIGHT, matrix));
    CHECK(y[0] != 0 && y[WIDTH * HEIGHT - 1] > y[0]);
}

int main(void)
{
    static uint8_t rgba[BYTES];

    CHECK(WebPGetEncoderVersion() == 0x010600 && WebPGetDecoderVersion() == 0x010600);
    paint(rgba, 0);

    for (int threads = 0; threads < 2; threads++)
    {
        still(rgba, 0, threads);
        still(rgba, 1, threads);
        printf("webpcheck: %s threads done\n", threads ? "with" : "without");
    }

    sharp_yuv(rgba);
    animation(rgba);
    puts("webpcheck: ok");
    return 0;
}