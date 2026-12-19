// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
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
 * @file ztest.c
 * @brief Runtime test of the SDK's Zstandard and zlib: data compressed and decompressed by each comes back the same.
 *
 * Prints "ztest: ok" when both round trips match, else what failed; the exit code is the number of failures.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <zlib.h>
#include <zstd.h>

#define SIZE (1024 * 1024)

int main(void)
{
    unsigned char *data = malloc(SIZE), *back = malloc(SIZE);
    size_t         room     = ZSTD_compressBound(SIZE);
    unsigned char *packed   = malloc(room > compressBound(SIZE) ? room : compressBound(SIZE));
    int            failures = 0;

    if(!data || !back || !packed)
    {
        printf("ztest: no memory\n");
        return 1;
    }

    // Text that repeats with variations, as programs and documents do.
    for(size_t i = 0; i < SIZE; i++) data[i] = (unsigned char)("DOS64 package data "[i % 19] ^ (i / 4096 % 7));

    size_t made = ZSTD_compress(packed, room, data, SIZE, 19);

    if(ZSTD_isError(made) || ZSTD_decompress(back, SIZE, packed, made) != SIZE || memcmp(data, back, SIZE))
    {
        printf("ztest: Zstandard failed\n");
        failures++;
    }
    else
        printf("ztest: Zstandard %u bytes to %u\n", SIZE, (unsigned)made);

    uLongf packed_size = compressBound(SIZE), back_size = SIZE;

    if(compress2(packed, &packed_size, data, SIZE, 9) != Z_OK ||
       uncompress(back, &back_size, packed, packed_size) != Z_OK || back_size != SIZE || memcmp(data, back, SIZE))
    {
        printf("ztest: zlib failed\n");
        failures++;
    }
    else
        printf("ztest: zlib %u bytes to %u\n", SIZE, (unsigned)packed_size);

    if(!failures) printf("ztest: ok\n");

    return failures;
}