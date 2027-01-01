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
 * @file heifcheck.cpp
 * @brief Checks the SDK's libheif: decodes example.heic, in the current directory, into HEIF.YUV, which the host
 * compares with what a build of the same release for it writes; writes images as JPEG, uncompressed, HEVC and AV1
 * in HEIF files and reads them back; and refuses what is not HEIF. Prints "heifcheck: ok".
 */

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <libheif/heif.h>

#define PROGRAM "heifcheck"

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            std::printf("%s: line %d: %s\n", PROGRAM, __LINE__, #condition);                                           \
            std::exit(1);                                                                                              \
        }                                                                                                              \
    } while (0)

#define OK(call) CHECK((call).code == heif_error_Ok)

static constexpr int width  = 160;
static constexpr int height = 96;

// The planes of an HEVC image, as libde265 decodes them.
static void decode_heic()
{
    heif_context *context = heif_context_alloc();
    CHECK(context != nullptr);
    OK(heif_context_read_from_file(context, "example.heic", nullptr));

    heif_image_handle *handle = nullptr;
    heif_image        *image  = nullptr;
    OK(heif_context_get_primary_image_handle(context, &handle));
    OK(heif_decode_image(handle, &image, heif_colorspace_YCbCr, heif_chroma_420, nullptr));

    std::FILE *out = std::fopen("HEIF.YUV", "wb");
    CHECK(out != nullptr);

    for (const heif_channel channel : {heif_channel_Y, heif_channel_Cb, heif_channel_Cr})
    {
        int            stride = 0;
        const uint8_t *plane  = heif_image_get_plane_readonly(image, channel, &stride);
        const size_t   bytes  = static_cast<size_t>(heif_image_get_width(image, channel));
        CHECK(plane != nullptr);

        for (int row = 0; row < heif_image_get_height(image, channel); row++)
            CHECK(std::fwrite(plane + row * stride, 1, bytes, out) == bytes);
    }

    CHECK(std::fclose(out) == 0);
    std::printf("heifcheck: example.heic is %d x %d\n", heif_image_handle_get_width(handle),
                heif_image_handle_get_height(handle));
    heif_image_release(image);
    heif_image_handle_release(handle);
    heif_context_free(context);
}

static uint8_t value(int x, int y, int component) { return static_cast<uint8_t>(x + y / 2 + component * 60); }

// Writes an RGB image in a HEIF file with the codec, and reads it back within the tolerance.
static void round_trip(heif_compression_format format, int tolerance)
{
    heif_image *image = nullptr;
    OK(heif_image_create(width, height, heif_colorspace_RGB, heif_chroma_interleaved_RGB, &image));
    OK(heif_image_add_plane(image, heif_channel_interleaved, width, height, 8));

    int      stride = 0;
    uint8_t *pixels = heif_image_get_plane(image, heif_channel_interleaved, &stride);

    for (int y = 0; y < height; y++)
        for (int x = 0; x < width * 3; x++) pixels[y * stride + x] = value(x / 3, y, x % 3);

    heif_context *context = heif_context_alloc();
    heif_encoder *encoder = nullptr;
    OK(heif_context_get_encoder_for_format(context, format, &encoder));

    if (tolerance == 0)
        OK(heif_encoder_set_lossless(encoder, 1));
    else
        OK(heif_encoder_set_lossy_quality(encoder, 95));

    OK(heif_context_encode_image(context, image, encoder, nullptr, nullptr));
    OK(heif_context_write_to_file(context, "HEIFCHEK.HEI"));
    heif_encoder_release(encoder);
    heif_context_free(context);
    heif_image_release(image);

    context = heif_context_alloc();
    OK(heif_context_read_from_file(context, "HEIFCHEK.HEI", nullptr));

    heif_image_handle *handle = nullptr;
    OK(heif_context_get_primary_image_handle(context, &handle));
    OK(heif_decode_image(handle, &image, heif_colorspace_RGB, heif_chroma_interleaved_RGB, nullptr));
    CHECK(heif_image_handle_get_width(handle) == width && heif_image_handle_get_height(handle) == height);

    const uint8_t *decoded    = heif_image_get_plane_readonly(image, heif_channel_interleaved, &stride);
    long           difference = 0;

    for (int y = 0; y < height; y++)
        for (int x = 0; x < width * 3; x++) difference += std::labs(decoded[y * stride + x] - value(x / 3, y, x % 3));

    CHECK(difference <= static_cast<long>(tolerance) * width * height * 3);
    heif_image_release(image);
    heif_image_handle_release(handle);
    heif_context_free(context);
    CHECK(std::remove("HEIFCHEK.HEI") == 0);
}

int main()
{
    CHECK(std::strcmp(heif_get_version(), "1.23.7") == 0);
    CHECK(heif_have_decoder_for_format(heif_compression_HEVC));
    decode_heic();
    round_trip(heif_compression_JPEG, 4);
    round_trip(heif_compression_uncompressed, 0);
    // HEIC, encoded by kvazaar, and AVIF, encoded by libaom.
    round_trip(heif_compression_HEVC, 4);
    round_trip(heif_compression_AV1, 4);

    heif_context *context = heif_context_alloc();
    const char    text[]  = "Not a HEIF file, nor anything like one.";
    CHECK(heif_context_read_from_memory(context, text, sizeof(text), nullptr).code != heif_error_Ok);
    CHECK(heif_context_read_from_file(context, "NOSUCH.HEI", nullptr).code != heif_error_Ok);
    heif_context_free(context);

    std::puts("heifcheck: ok");
    return 0;
}