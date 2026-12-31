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
 * @file zngtest.c
 * @brief Runtime test of the SDK's zlib-ng: data compressed at every level, through gzip files and DOS64 handles, and
 * by it and zlib for each other, comes back the same.
 *
 * Linked with both zlib-ng and the SDK's zlib, which have to be able to share a program. Prints "zngtest: ok" when
 * everything matches, else what failed; the exit code is the number of failures.
 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <zlib-ng.h>

#define SIZE      (1024 * 1024)
#define FILE_NAME "ZNGTEST.GZ"

// The SDK's zlib, declared here as its header and zlib-ng's do not go in the same source.
int           compress2(unsigned char *to, unsigned long *to_size, const unsigned char *from, unsigned long size,
                        int level);
int           uncompress(unsigned char *to, unsigned long *to_size, const unsigned char *from, unsigned long size);
unsigned long crc32(unsigned long crc, const unsigned char *data, unsigned size);
unsigned long adler32(unsigned long adler, const unsigned char *data, unsigned size);

static uint8_t *data, *back, *packed;
static size_t   room;
static int      failures;

static void check(int ok, const char *what)
{
    printf("zngtest: %s %s\n", what, ok ? "matches" : "FAILED");
    failures += !ok;
}

/** Whether @p in, which it closes, reads @p data from where it is, and then ends. */
static int expands(gzFile in)
{
    if(!in) return 0;

    memset(back, 0, SIZE);

    int ok = zng_gzread(in, back, SIZE) == SIZE && zng_gzgetc(in) == -1 && zng_gzeof(in) && !memcmp(data, back, SIZE);

    return zng_gzclose(in) == Z_OK && ok;
}

/** Whether every level of zlib-ng and of zlib is expanded by the other. */
static void check_memory(void)
{
    int own = 1, to_zlib = 1, from_zlib = 1;

    for(int level = 0; level <= 9; level++)
    {
        size_t        size = room, back_size = SIZE;
        unsigned long old_size = SIZE;

        if(zng_compress2(packed, &size, data, SIZE, level) != Z_OK) own = to_zlib = 0;

        memset(back, 0, SIZE);
        own &= zng_uncompress(back, &back_size, packed, size) == Z_OK && back_size == SIZE && !memcmp(data, back, SIZE);
        memset(back, 0, SIZE);
        to_zlib &= uncompress(back, &old_size, packed, (unsigned long)size) == Z_OK && old_size == SIZE &&
                   !memcmp(data, back, SIZE);

        old_size  = (unsigned long)room;
        back_size = SIZE;
        memset(back, 0, SIZE);
        from_zlib &= compress2(packed, &old_size, data, SIZE, level) == Z_OK &&
                     zng_uncompress(back, &back_size, packed, old_size) == Z_OK && back_size == SIZE &&
                     !memcmp(data, back, SIZE);
    }

    check(own, "every level");
    check(to_zlib, "zlib's reading of it");
    check(from_zlib, "its reading of zlib's");
}

/** Whether the checksums are zlib's at lengths and alignments that take each path of the vector code. */
static void check_sums(void)
{
    int same = 1;

    for(unsigned start = 0; start < 64; start += 7)
        for(unsigned size = 0; size < 5000; size += size < 300 ? 1 : 461)
            same &= zng_crc32(0, data + start, size) == crc32(0, data + start, size) &&
                    zng_adler32(1, data + start, size) == adler32(1, data + start, size);

    check(same, "every checksum");
}

static void check_files(void)
{
    gzFile out     = zng_gzopen(FILE_NAME, "wb9");
    int    written = out && zng_gzwrite(out, data, SIZE / 2) == SIZE / 2;

    if(out) written &= zng_gzclose(out) == Z_OK;

    // The second half is a gzip member of its own at the end of the file.
    out = zng_gzopen(FILE_NAME, "ab1");
    written &= out && zng_gzoffset(out) > 0 && zng_gzwrite(out, data + SIZE / 2, SIZE / 2) == SIZE / 2;

    if(out) written &= zng_gzclose(out) == Z_OK;

    check(written && expands(zng_gzopen(FILE_NAME, "rb")), "a file and what was added to it");

    // Forward, back past the start of the buffer, and to the start.
    gzFile in = zng_gzopen(FILE_NAME, "rb");
    int    ok = in != NULL;

    if(in)
    {
        ok = zng_gzseek(in, SIZE - 1000, SEEK_SET) == SIZE - 1000 && zng_gzgetc(in) == data[SIZE - 1000] &&
             zng_gzseek(in, 5, SEEK_SET) == 5 && zng_gzgetc(in) == data[5] && zng_gztell(in) == 6 &&
             zng_gzrewind(in) == 0;
        ok &= expands(in);
    }

    check(ok, "a file read out of order");

    int64_t handle = dos64_open(FILE_NAME, DOS64_OPEN_READ, 0);

    check(handle >= 0 && expands(zng_gzdopen((int)handle, "rb")), "a handle");
    check(handle >= 0 && dos64_close(handle) < 0, "a handle closed with it");

    // As zlib-ng documents it, "x" refuses a file that is there, and errno says why a file did not open.
    errno = 0;
    out   = zng_gzopen(FILE_NAME, "wx");
    check(!out && errno == EEXIST, "a file that exists");
    errno = 0;
    in    = zng_gzopen("ZNGTEST.NOT", "rb");
    check(!in && errno == ENOENT, "a file that does not");
    check(sizeof(z_off64_t) == 8, "the size of an offset");
    remove(FILE_NAME);
}

int main(void)
{
    room   = zng_compressBound(SIZE) + 1024;
    data   = malloc(SIZE);
    back   = malloc(SIZE);
    packed = malloc(room);

    if(!data || !back || !packed)
    {
        printf("zngtest: no memory\n");
        return 1;
    }

    // Text that repeats near and far, then bytes that do not, every value among them.
    uint32_t random = 1;

    for(size_t i = 0; i < SIZE; i++)
    {
        random  = random * 1103515245 + 12345;
        data[i] = i < SIZE / 2 ? (uint8_t)("DOS64 packs this line.\r\n\x1A"[i % 25] ^ (i / 30000 & 3)) : random >> 16;
    }

    printf("zngtest: zlib-ng %s\n", zlibng_version());
    check_memory();
    check_sums();
    check_files();

    if(!failures) printf("zngtest: ok\n");

    return failures;
}