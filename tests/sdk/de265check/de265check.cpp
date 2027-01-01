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
 * @file de265check.cpp
 * @brief Checks the SDK's libde265: decodes girlshy.h265, in the current directory, with worker threads and the
 * stream's picture hashes checked, and writes the frames to DE265.YUV, which the host compares with those a build of
 * the same release for it decodes. Prints "de265check: ok".
 */

#include <cstdio>
#include <cstdlib>
#include <libde265/de265.h>

#define PROGRAM "de265check"

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            std::printf("%s: line %d: %s\n", PROGRAM, __LINE__, #condition);                                           \
            std::exit(1);                                                                                              \
        }                                                                                                              \
    } while (0)

int main()
{
    CHECK(de265_get_version_number() == LIBDE265_NUMERIC_VERSION);

    std::FILE *in  = std::fopen("girlshy.h265", "rb");
    std::FILE *out = std::fopen("DE265.YUV", "wb");
    CHECK(in != nullptr && out != nullptr);

    de265_decoder_context *decoder = de265_new_decoder();
    CHECK(decoder != nullptr);
    de265_set_parameter_bool(decoder, DE265_DECODER_PARAM_BOOL_SEI_CHECK_HASH, 1);
    CHECK(de265_start_worker_threads(decoder, 4) == DE265_OK);

    static unsigned char buffer[65536];
    int                  frames = 0;
    int                  more   = 1;

    while (more)
    {
        const de265_error error = de265_decode(decoder, &more);

        if (error == DE265_ERROR_WAITING_FOR_INPUT_DATA)
        {
            const size_t bytes = std::fread(buffer, 1, sizeof(buffer), in);

            if (bytes > 0)
                CHECK(de265_push_data(decoder, buffer, static_cast<int>(bytes), 0, nullptr) == DE265_OK);
            else
                CHECK(de265_flush_data(decoder) == DE265_OK);

            more = 1;
        }
        else
            CHECK(error == DE265_OK || error == DE265_ERROR_IMAGE_BUFFER_FULL);

        for (const de265_image *image; (image = de265_get_next_picture(decoder)) != nullptr; frames++)
            for (int channel = 0; channel < 3; channel++)
            {
                int                  stride = 0;
                const unsigned char *plane  = de265_get_image_plane(image, channel, &stride);
                const size_t         width  = static_cast<size_t>(de265_get_image_width(image, channel));

                for (int row = 0; row < de265_get_image_height(image, channel); row++)
                    CHECK(std::fwrite(plane + row * stride, 1, width, out) == width);
            }

        // A wrong picture hash is a warning.
        CHECK(de265_get_warning(decoder) != DE265_ERROR_CHECKSUM_MISMATCH);
    }

    CHECK(frames == 75);
    CHECK(de265_free_decoder(decoder) == DE265_OK);
    CHECK(std::fclose(in) == 0 && std::fclose(out) == 0);
    std::puts("de265check: ok");
    return 0;
}