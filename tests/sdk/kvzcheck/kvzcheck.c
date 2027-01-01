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
 * @file kvzcheck.c
 * @brief Encodes pictures without loss with kvazaar, decodes them with libde265, and compares them with what they were.
 *
 * The encoder uses four threads. Prints "kvzcheck: ok" when every picture comes back exactly.
 */

#include <kvazaar.h>
#include <libde265/de265.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define WIDTH    176
#define HEIGHT   144
#define PICTURES 8

/* A sample of a plane of the picture'th picture: slopes that move. */
static uint8_t sample(int plane, int x, int y, int picture)
{
    return (uint8_t)((plane == 0 ? x + y : plane == 1 ? x * 2 : y * 2) % 200 + 20 + picture * 2);
}

static uint8_t stream[1 << 20];
static size_t  length;

static void keep(const kvz_api *api, kvz_data_chunk *chunks)
{
    for(kvz_data_chunk *chunk = chunks; chunk; chunk = chunk->next)
    {
        if(chunk->len <= sizeof(stream) - length) memcpy(stream + length, chunk->data, chunk->len);

        length += chunk->len;
    }

    api->chunk_free(chunks);
}

/* Writes the pictures' stream. Returns whether it did. */
static int encode(void)
{
    const kvz_api *api    = kvz_api_get(8);
    kvz_config    *config = api ? api->config_alloc() : NULL;

    if(!config || !api->config_init(config) || !api->config_parse(config, "lossless", "1") ||
       !api->config_parse(config, "threads", "4") || !api->config_parse(config, "preset", "ultrafast"))
        return 0;

    config->width  = WIDTH;
    config->height = HEIGHT;

    kvz_encoder *encoder = api->encoder_open(config);

    if(!encoder) return 0;

    for(int i = 0;; i++)
    {
        kvz_picture *picture = NULL;

        if(i < PICTURES)
        {
            picture = api->picture_alloc(WIDTH, HEIGHT);

            if(!picture) return 0;

            for(int plane = 0; plane < 3; plane++)
                for(int y = 0; y < HEIGHT >> (plane != 0); y++)
                    for(int x = 0; x < WIDTH >> (plane != 0); x++)
                        picture->data[plane][y * (picture->stride >> (plane != 0)) + x] = sample(plane, x, y, i);
        }

        kvz_data_chunk *chunks = NULL;
        uint32_t        bytes  = 0;

        if(!api->encoder_encode(encoder, picture, &chunks, &bytes, NULL, NULL, NULL)) return 0;

        api->picture_free(picture);

        if(chunks) keep(api, chunks);

        if(!picture && !bytes) break;
    }

    api->encoder_close(encoder);
    api->config_destroy(config);

    return length > 0 && length <= sizeof(stream);
}

/* Whether a decoded picture is the picture'th one. */
static int same(const struct de265_image *image, int picture)
{
    for(int plane = 0; plane < 3; plane++)
    {
        int            stride  = 0;
        const uint8_t *samples = de265_get_image_plane(image, plane, &stride);
        int            width   = WIDTH >> (plane != 0);
        int            height  = HEIGHT >> (plane != 0);

        if(de265_get_image_width(image, plane) != width || de265_get_image_height(image, plane) != height) return 0;

        for(int y = 0; y < height; y++)
            for(int x = 0; x < width; x++)
                if(samples[y * stride + x] != sample(plane, x, y, picture)) return 0;
    }

    return 1;
}

/* The pictures of the stream that come back exactly, or -1. */
static int decode(void)
{
    de265_decoder_context *decoder = de265_new_decoder();

    if(!decoder || de265_push_data(decoder, stream, (int)length, 0, NULL) != DE265_OK ||
       de265_flush_data(decoder) != DE265_OK)
        return -1;

    int pictures = 0;
    int more     = 1;

    while(more && pictures >= 0)
    {
        de265_error error = de265_decode(decoder, &more);

        if(error != DE265_OK && error != DE265_ERROR_IMAGE_BUFFER_FULL) break;

        const struct de265_image *image;

        while(pictures >= 0 && (image = de265_get_next_picture(decoder)) != NULL)
            pictures = same(image, pictures) ? pictures + 1 : -1;
    }

    de265_free_decoder(decoder);

    return pictures;
}

int main(void)
{
    int pictures = encode() ? decode() : -1;

    if(pictures != PICTURES)
    {
        printf("kvzcheck: %d pictures of %u bytes\n", pictures, (unsigned)length);
        return 1;
    }

    puts("kvzcheck: ok");

    return 0;
}