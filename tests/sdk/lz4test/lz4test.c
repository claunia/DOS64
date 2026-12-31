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
 * @file lz4test.c
 * @brief Runtime test of the SDK's liblz4: data compressed as blocks, with and without a dictionary, as frames and
 * through files comes back the same, a file is read out of order, and damaged data is refused.
 *
 * With KEEP as its first argument it leaves LZ4TEST.LZ4 in the current directory, for another program to read. Prints
 * "lz4test: ok" when everything matches, else what failed; the exit code is the number of failures.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <lz4.h>
#include <lz4file.h>
#include <lz4frame.h>
#include <lz4hc.h>

#define SIZE      (5 * 1024 * 1024)
#define ROOM      (SIZE + SIZE / 100 + 65536)
#define FILE_NAME "LZ4TEST.LZ4"

static char data[SIZE], packed[ROOM], back[SIZE];
static int  failures;

static void check(int ok, const char *what)
{
    if(ok) return;

    printf("lz4test: %s failed\n", what);
    failures++;
}

/** Whether a block of @p size bytes expands to the data. */
static int block_expands(int size)
{
    memset(back, 0, SIZE);

    return size > 0 && LZ4_decompress_safe(packed, back, size, SIZE) == SIZE && !memcmp(data, back, SIZE);
}

/** Expands the frame of @p size bytes; returns the bytes it gave, or 0 for one refused or cut short. */
static size_t expand_frame(size_t size)
{
    LZ4F_dctx *context;
    size_t     in = 0, out = 0, result = 1;

    memset(back, 0, SIZE);

    if(LZ4F_isError(LZ4F_createDecompressionContext(&context, LZ4F_VERSION))) return 0;

    while(result && in < size)
    {
        size_t given = size - in, room = SIZE - out;

        result = LZ4F_decompress(context, back + out, &room, packed + in, &given, NULL);

        if(LZ4F_isError(result)) break;

        in += given;
        out += room;
    }

    LZ4F_freeDecompressionContext(context);
    return result ? 0 : out;
}

static void check_blocks(void)
{
    static const char dictionary[] = "DOS64 is a 64-bit DOS, whose programs a dictionary helps when data is short";
    static const char text[]       = "a 64-bit DOS, whose programs a dictionary helps";
    LZ4_stream_t     *stream       = LZ4_createStream();
    char              small[128], short_back[128];

    check(LZ4_versionNumber() == LZ4_VERSION_NUMBER, "the version");
    check(block_expands(LZ4_compress_default(data, packed, SIZE, ROOM)), "a block");
    check(block_expands(LZ4_compress_fast(data, packed, SIZE, ROOM, 16)), "a faster block");
    check(block_expands(LZ4_compress_HC(data, packed, SIZE, ROOM, LZ4HC_CLEVEL_MAX)), "a smaller block");

    LZ4_loadDict(stream, dictionary, sizeof(dictionary));

    int size = LZ4_compress_fast_continue(stream, text, small, sizeof(text), sizeof(small), 1);

    check(size > 0 && size < (int)sizeof(text) / 2 &&
              LZ4_decompress_safe_usingDict(small, short_back, size, sizeof(short_back), dictionary,
                                            sizeof(dictionary)) == sizeof(text) &&
              !memcmp(text, short_back, sizeof(text)),
          "a block with a dictionary");
    LZ4_freeStream(stream);
}

static void check_frames(void)
{
    LZ4F_preferences_t wanted = LZ4F_INIT_PREFERENCES;

    wanted.frameInfo.contentChecksumFlag = LZ4F_contentChecksumEnabled;
    wanted.frameInfo.blockChecksumFlag   = LZ4F_blockChecksumEnabled;
    wanted.frameInfo.contentSize         = SIZE;

    size_t size = LZ4F_compressFrame(packed, ROOM, data, SIZE, &wanted);

    check(!LZ4F_isError(size) && expand_frame(size) == SIZE && !memcmp(data, back, SIZE), "a frame");

    if(LZ4F_isError(size)) return;

    check(!expand_frame(size - 1), "refusing a frame cut short");
    packed[size / 2] ^= 1;
    check(!expand_frame(size), "refusing a damaged frame");

    // Without threads in the library, asking for them compresses in this one.
    wanted.nbWorkers = 4;
    size             = LZ4F_compressFrame(packed, ROOM, data, SIZE, &wanted);
    check(!LZ4F_isError(size) && expand_frame(size) == SIZE && !memcmp(data, back, SIZE), "a frame asking for threads");
}

static void check_files(int keep)
{
    LZ4F_preferences_t wanted = LZ4F_INIT_PREFERENCES;
    LZ4_writeFile_t   *out    = NULL;
    LZ4_readFile_t    *in     = NULL;

    wanted.frameInfo.blockMode           = LZ4F_blockIndependent;
    wanted.frameInfo.contentChecksumFlag = LZ4F_contentChecksumEnabled;

    FILE *file = fopen(FILE_NAME, "wb");
    int   ok   = file && !LZ4F_isError(LZ4F_writeOpen(&out, file, &wanted));

    for(size_t at = 0; ok && at < SIZE; at += 65536)
        ok = LZ4F_write(out, data + at, 65536) == 65536;

    if(out) ok &= !LZ4F_isError(LZ4F_writeClose(out));

    if(file) ok &= !fclose(file);

    check(ok, "writing a file");
    file = fopen(FILE_NAME, "rb");
    ok   = file && !LZ4F_isError(LZ4F_readOpen(&in, file));
    memset(back, 0, SIZE);
    check(ok && LZ4F_read(in, back, SIZE) == SIZE && !memcmp(data, back, SIZE) && LZ4F_read(in, back, 1) == 0,
          "reading a file");

    static const long places[] = {SIZE - 10, 7, 3 * 1024 * 1024 + 1, 1024 * 1024};

    for(size_t i = 0; ok && i < sizeof(places) / sizeof(*places); i++)
        check(!LZ4F_isError(LZ4F_seek(in, places[i], SEEK_SET)) && LZ4F_tell(in) == (unsigned long long)places[i] &&
                  LZ4F_read(in, back, 10) == 10 && !memcmp(data + places[i], back, 10),
              "reading a file out of order");

    if(in) LZ4F_readClose(in);

    if(file) fclose(file);

    if(!keep) remove(FILE_NAME);
}

int main(int argc, char **argv)
{
    unsigned random = 1;

    // Half of it compresses.
    for(int i = 0; i < SIZE; i++)
    {
        random  = random * 1103515245 + 12345;
        data[i] = i / 65536 % 2 ? (char)(random >> 16) : (char)(i * 7 + i / 4096);
    }

    check_blocks();
    check_frames();
    check_files(argc > 1 && !dos64_stricmp(argv[1], "KEEP"));

    if(!failures) printf("lz4test: ok\n");

    return failures;
}