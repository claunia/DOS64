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
 * @file lzmatest.c
 * @brief Runtime test of the SDK's liblzma: data compressed as .xz and .lzma, with each check and with its filters,
 * comes back the same; its checksums are the published ones; and damaged data is refused.
 *
 * With KEEP as its first argument it leaves LZMATEST.XZ and LZMATEST.LZM in the current directory, for another program
 * to read. Prints "lzmatest: ok" when everything matches, else what failed; the exit code is the number of failures.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <lzma.h>

#define SIZE  (1024 * 1024)
#define ROOM  (SIZE + SIZE / 8)
#define CHUNK 10000

static unsigned char data[SIZE], packed[ROOM], back[SIZE];
static int           failures;

static void check(int ok, const char *what)
{
    if(ok) return;

    printf("lzmatest: %s failed\n", what);
    failures++;
}

/** Runs @p coder over all of @p in, a chunk of each side at a time; returns the bytes it gave, or 0 for a failure. */
static size_t run(lzma_stream *coder, const unsigned char *in, size_t in_size, unsigned char *out, size_t room)
{
    size_t   given = 0;
    lzma_ret result;

    coder->next_out  = out;
    coder->avail_out = 0;

    do {
        if(!coder->avail_in && given < in_size)
        {
            coder->next_in  = in + given;
            coder->avail_in = in_size - given < CHUNK ? in_size - given : CHUNK;
            given += coder->avail_in;
        }

        if(!coder->avail_out)
        {
            size_t left = room - (size_t)(coder->next_out - out);

            coder->avail_out = left < CHUNK ? left : CHUNK;
        }

        result = lzma_code(coder, given == in_size ? LZMA_FINISH : LZMA_RUN);
    } while(result == LZMA_OK);

    size_t size = (size_t)(coder->next_out - out);

    lzma_end(coder);
    return result == LZMA_STREAM_END ? size : 0;
}

/** Whether @p size bytes of @p packed expand to the data, whichever of the two formats they are in. */
static int expands(size_t size)
{
    lzma_stream coder = LZMA_STREAM_INIT;

    memset(back, 0, SIZE);

    return size && lzma_auto_decoder(&coder, UINT64_MAX, 0) == LZMA_OK &&
           run(&coder, packed, size, back, SIZE) == SIZE && !memcmp(data, back, SIZE);
}

static int save(const char *name, size_t size)
{
    int64_t handle = dos64_open(name, DOS64_OPEN_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_TRUNCATE, 0);
    int     ok     = handle >= 0 && dos64_write(handle, packed, size) == (int64_t)size;

    return handle >= 0 && dos64_close(handle) >= 0 && ok;
}

/** The checksums of "123456789", and of data long enough for the vector code, by pieces and whole. */
static void check_checksums(void)
{
    const uint8_t *digits = (const uint8_t *)"123456789";
    uint32_t       crc32  = 0;
    uint64_t       crc64  = 0;

    check(lzma_crc32(digits, 9, 0) == 0xCBF43926, "CRC-32");
    check(lzma_crc64(digits, 9, 0) == 0x995DC9BBDF1939FA, "CRC-64");

    for(size_t i = 0; i < SIZE; i++)
    {
        crc32 = lzma_crc32(data + i, 1, crc32);
        crc64 = lzma_crc64(data + i, 1, crc64);
    }

    check(lzma_crc32(data, SIZE, 0) == crc32, "a long CRC-32");
    check(lzma_crc64(data, SIZE, 0) == crc64, "a long CRC-64");
}

int main(int argc, char **argv)
{
    static const lzma_check checks[] = {LZMA_CHECK_NONE, LZMA_CHECK_CRC32, LZMA_CHECK_CRC64, LZMA_CHECK_SHA256};
    int                     keep     = argc > 1 && !dos64_stricmp(argv[1], "KEEP");
    unsigned                random   = 1;

    // Half of it compresses.
    for(int i = 0; i < SIZE; i++)
    {
        random  = random * 1103515245 + 12345;
        data[i] = i < SIZE / 2 ? (unsigned char)(random >> 16) : (unsigned char)(i * 7 + i / 4096);
    }

    check(!strcmp(lzma_version_string(), LZMA_VERSION_STRING), "the version");
    check_checksums();

    for(size_t i = 0; i < sizeof(checks) / sizeof(*checks); i++)
    {
        lzma_stream coder = LZMA_STREAM_INIT;

        check(lzma_easy_encoder(&coder, 6, checks[i]) == LZMA_OK && expands(run(&coder, data, SIZE, packed, ROOM)),
              "an .xz stream");
    }

    // The filters for programs' code and for tables, before LZMA2.
    lzma_options_lzma  options;
    lzma_options_delta delta     = {.type = LZMA_DELTA_TYPE_BYTE, .dist = 4};
    lzma_filter        filters[] = {{LZMA_FILTER_X86, NULL},
                                    {LZMA_FILTER_DELTA, &delta},
                                    {LZMA_FILTER_LZMA2, &options},
                                    {LZMA_VLI_UNKNOWN, NULL}};
    size_t             size      = 0;
    lzma_stream        coder     = LZMA_STREAM_INIT;

    check(!lzma_lzma_preset(&options, 9 | LZMA_PRESET_EXTREME) &&
              lzma_stream_buffer_encode(filters, LZMA_CHECK_SHA256, NULL, data, SIZE, packed, &size, ROOM) == LZMA_OK &&
              expands(size),
          "the filters");

    if(keep) check(save("LZMATEST.XZ", size), "writing LZMATEST.XZ");

    // A bit changed in the middle, and an end that is missing.
    if(size)
    {
        packed[size / 2] ^= 1;
        check(!expands(size), "refusing damaged data");
        packed[size / 2] ^= 1;
        check(!expands(size - 1), "refusing data cut short");
    }

    uint64_t limit = 1024;
    size_t   in = 0, out = 0;

    check(lzma_stream_buffer_decode(&limit, 0, NULL, packed, &in, size, back, &out, SIZE) == LZMA_MEMLIMIT_ERROR &&
              limit > 1024,
          "the memory limit");

    size = !lzma_lzma_preset(&options, 1) && lzma_alone_encoder(&coder, &options) == LZMA_OK
               ? run(&coder, data, SIZE, packed, ROOM)
               : 0;
    check(expands(size), "an .lzma file");

    if(keep) check(save("LZMATEST.LZM", size), "writing LZMATEST.LZM");

    dos64_memory_info memory = {.size = sizeof(memory)};

    check(dos64_get_memory_info(&memory) >= 0 && memory.total && lzma_physmem() == memory.total, "the memory's size");

    if(!failures) printf("lzmatest: ok\n");

    return failures;
}