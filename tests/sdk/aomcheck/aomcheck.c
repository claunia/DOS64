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
 * @file aomcheck.c
 * @brief Encodes pictures with libaom, of 8 and of 10 bits, decodes them again, and compares them with what they were.
 *
 * Both use four threads. Prints "aomcheck: ok" when every picture comes back close to what was encoded.
 */

#include <aom/aom_decoder.h>
#include <aom/aom_encoder.h>
#include <aom/aomcx.h>
#include <aom/aomdx.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define WIDTH    176
#define HEIGHT   144
#define PICTURES 8

/* A sample of a plane of the picture'th picture, in 8 bits: slopes that move. */
static int sample(int plane, int x, int y, int picture)
{
    return (plane == 0 ? x + y : plane == 1 ? x * 2 : y * 2) % 200 + 20 + picture * 2;
}

static void draw(aom_image_t *image, int picture, int bits)
{
    for(int plane = 0; plane < 3; plane++)
    {
        int width  = plane ? WIDTH / 2 : WIDTH;
        int height = plane ? HEIGHT / 2 : HEIGHT;

        for(int y = 0; y < height; y++)
        {
            uint8_t *row = image->planes[plane] + (size_t)y * image->stride[plane];

            for(int x = 0; x < width; x++)
                if(bits == 8)
                    row[x] = (uint8_t)sample(plane, x, y, picture);
                else
                    ((uint16_t *)row)[x] = (uint16_t)(sample(plane, x, y, picture) << (bits - 8));
        }
    }
}

/* Whether the samples of image are, on average, within three steps of 8 bits of those drawn. */
static int close_to(const aom_image_t *image, int picture, int bits)
{
    if(image->d_w != WIDTH || image->d_h != HEIGHT) return 0;

    long long difference = 0;

    for(int y = 0; y < HEIGHT; y++)
    {
        const uint8_t *row = image->planes[0] + (size_t)y * image->stride[0];

        for(int x = 0; x < WIDTH; x++)
        {
            int got = (image->fmt & AOM_IMG_FMT_HIGHBITDEPTH) ? ((const uint16_t *)row)[x] >> (bits - 8) : row[x];

            difference += abs(got - sample(0, x, y, picture));
        }
    }

    return difference < 3LL * WIDTH * HEIGHT;
}

/* The pictures of bits bits a sample that come back, or -1. */
static int round_trip(int bits)
{
    aom_codec_iface_t  *encoding = aom_codec_av1_cx();
    aom_codec_enc_cfg_t settings;

    if(aom_codec_enc_config_default(encoding, &settings, AOM_USAGE_REALTIME)) return -1;

    settings.g_w             = WIDTH;
    settings.g_h             = HEIGHT;
    settings.g_threads       = 4;
    settings.g_bit_depth     = bits == 8 ? AOM_BITS_8 : AOM_BITS_10;
    settings.g_input_bit_depth = bits;
    settings.g_lag_in_frames = 0;
    settings.rc_target_bitrate = 500;

    aom_codec_ctx_t encoder;
    aom_codec_ctx_t decoder;
    aom_image_t     image;

    if(!aom_img_alloc(&image, bits == 8 ? AOM_IMG_FMT_I420 : AOM_IMG_FMT_I42016, WIDTH, HEIGHT, 16)) return -1;

    aom_codec_dec_cfg_t threads = {4, 0, 0, 1};

    if(aom_codec_enc_init(&encoder, encoding, &settings, bits == 8 ? 0 : AOM_CODEC_USE_HIGHBITDEPTH) ||
       aom_codec_control(&encoder, AOME_SET_CPUUSED, 8) || aom_codec_control(&encoder, AV1E_SET_TILE_COLUMNS, 1) ||
       aom_codec_dec_init(&decoder, aom_codec_av1_dx(), &threads, 0))
        return -1;

    int pictures = 0;

    for(int i = 0; i < PICTURES; i++)
    {
        draw(&image, i, bits);

        if(aom_codec_encode(&encoder, &image, i, 1, 0)) return -1;

        const aom_codec_cx_pkt_t *packet;
        aom_codec_iter_t          packets = NULL;

        while((packet = aom_codec_get_cx_data(&encoder, &packets)))
        {
            if(packet->kind != AOM_CODEC_CX_FRAME_PKT) continue;

            if(aom_codec_decode(&decoder, packet->data.frame.buf, packet->data.frame.sz, NULL)) return -1;

            aom_codec_iter_t frames = NULL;
            aom_image_t     *decoded;

            while((decoded = aom_codec_get_frame(&decoder, &frames)))
            {
                if(!close_to(decoded, pictures, bits)) return -1;

                pictures++;
            }
        }
    }

    aom_img_free(&image);
    aom_codec_destroy(&decoder);
    aom_codec_destroy(&encoder);

    return pictures;
}

int main(void)
{
    int eight = round_trip(8);
    int ten   = round_trip(10);

    if(eight != PICTURES || ten != PICTURES)
    {
        printf("aomcheck: %s, %d and %d pictures\n", aom_codec_version_str(), eight, ten);
        return 1;
    }

    puts("aomcheck: ok");

    return 0;
}