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
 * @file dav1dcheck.c
 * @brief Decodes S8.IVF and S10.IVF, in the current directory, with dav1d and four worker threads.
 *
 * Each is 30 pictures of 352x288 in an IVF file, of 8 and 10 bits. Prints "dav1dcheck: ok" when both decode.
 */

#include <dav1d/dav1d.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static void freeData(const uint8_t *data, void *cookie)
{
    (void)data;
    (void)cookie;
}

/* The pictures of the IVF file at path that decode to bits bits a sample, or -1. */
static int decode(const char *path, int bits)
{
    static uint8_t file[1 << 20];
    FILE          *f = fopen(path, "rb");

    if(!f) return -1;

    size_t size = fread(file, 1, sizeof(file), f);

    fclose(f);

    Dav1dSettings settings;
    Dav1dContext *context = NULL;

    dav1d_default_settings(&settings);
    settings.n_threads = 4;

    if(size < 32 || size == sizeof(file) || memcmp(file, "DKIF", 4) != 0 || dav1d_open(&context, &settings) < 0)
        return -1;

    int       pictures = 0;
    size_t    at       = 32;
    Dav1dData data     = {0};

    while(pictures >= 0)
    {
        // A frame's header: four bytes of its size, and eight of its time.
        if(data.sz == 0 && at + 12 <= size)
        {
            size_t length = file[at] | file[at + 1] << 8 | (size_t)file[at + 2] << 16 | (size_t)file[at + 3] << 24;

            at += 12;

            if(length > size - at || dav1d_data_wrap(&data, file + at, length, freeData, NULL) < 0) break;

            at += length;
        }

        int sent = data.sz > 0 ? dav1d_send_data(context, &data) : 0;

        if(sent < 0 && sent != DAV1D_ERR(EAGAIN)) break;

        Dav1dPicture picture = {0};
        int          got     = dav1d_get_picture(context, &picture);

        if(got == 0)
        {
            if(picture.p.w == 352 && picture.p.h == 288 && picture.p.bpc == bits)
                pictures++;
            else
                pictures = -1;

            dav1d_picture_unref(&picture);
        }
        else if(got != DAV1D_ERR(EAGAIN))
            pictures = -1;
        else if(data.sz == 0 && at + 12 > size)
            break;
    }

    dav1d_data_unref(&data);
    dav1d_close(&context);

    return pictures;
}

int main(void)
{
    int eight = decode("S8.IVF", 8);
    int ten   = decode("S10.IVF", 10);

    if(eight != 30 || ten != 30)
    {
        printf("dav1dcheck: %s, %d and %d pictures\n", dav1d_version(), eight, ten);
        return 1;
    }

    puts("dav1dcheck: ok");

    return 0;
}