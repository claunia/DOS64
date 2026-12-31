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
 * @brief Runtime test of the SDK's Zstandard and zlib: data compressed and decompressed by each comes back the same, and
 * so it does through zlib's gzip files and DOS64 handles.
 *
 * Prints "ztest: ok" when everything matches, else what failed; the exit code is the number of failures.
 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <zlib.h>
#include <zstd.h>

#define SIZE      (1024 * 1024)
#define FILE_NAME "ZTEST.GZ"

/** Whether @p in, which it closes, reads @p data from where it is, and then ends. */
static int expands(gzFile in, const unsigned char *data, unsigned char *back)
{
    if(!in) return 0;

    memset(back, 0, SIZE);

    int ok = gzread(in, back, SIZE) == SIZE && gzgetc(in) == -1 && gzeof(in) && !memcmp(data, back, SIZE);

    return gzclose(in) == Z_OK && ok;
}

/** Checks zlib's gz functions with @p data; returns the number of failures. */
static int check_files(const unsigned char *data, unsigned char *back)
{
    int failures = 0;

#define CHECK(ok, what)                                                                                                \
    do {                                                                                                               \
        if(!(ok))                                                                                                      \
        {                                                                                                              \
            printf("ztest: %s failed\n", what);                                                                        \
            failures++;                                                                                                \
        }                                                                                                              \
    } while(0)

    gzFile out     = gzopen(FILE_NAME, "wb9");
    int    written = out && gzwrite(out, data, SIZE / 2) == SIZE / 2;

    if(out) written &= gzclose(out) == Z_OK;

    // The second half is a gzip member of its own at the end of the file.
    out = gzopen(FILE_NAME, "ab1");
    written &= out && gzoffset(out) > 0 && gzwrite(out, data + SIZE / 2, SIZE / 2) == SIZE / 2;

    if(out) written &= gzclose(out) == Z_OK;

    CHECK(written && expands(gzopen(FILE_NAME, "rb"), data, back), "a gzip file and what was added to it");

    gzFile in = gzopen(FILE_NAME, "rb");
    int    ok = in && gzseek(in, SIZE - 1000, SEEK_SET) == SIZE - 1000 && gzgetc(in) == data[SIZE - 1000] &&
             gzseek(in, 5, SEEK_SET) == 5 && gzgetc(in) == data[5] && gztell(in) == 6 && gzrewind(in) == 0;

    CHECK(expands(in, data, back) && ok, "a gzip file read out of order");

    int64_t handle = dos64_open(FILE_NAME, DOS64_OPEN_READ, 0);

    CHECK(handle >= 0 && expands(gzdopen((int)handle, "rb"), data, back), "a gzip file by its handle");
    CHECK(handle >= 0 && dos64_close(handle) < 0, "closing the handle with the gzip file");

    // As zlib documents it, "x" refuses a file that is there, and errno says why a file did not open.
    errno = 0;
    out   = gzopen(FILE_NAME, "wx");
    CHECK(!out && errno == EEXIST, "refusing a file that exists");
    errno = 0;
    in    = gzopen("ZTEST.NOT", "rb");
    CHECK(!in && errno == ENOENT, "refusing a file that does not");
    CHECK(sizeof(z_off_t) == 8, "the size of an offset");
    remove(FILE_NAME);

    if(!failures) printf("ztest: zlib's gzip files match\n");

    return failures;
}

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

    failures += check_files(data, back);

    if(!failures) printf("ztest: ok\n");

    return failures;
}