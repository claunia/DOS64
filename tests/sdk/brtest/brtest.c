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
 * @file brtest.c
 * @brief Runtime test of the SDK's Brotli: data compressed at every quality, in one go and in pieces, with a large
 * window and with a dictionary, comes back the same; data Brotli's authors compressed expands; data that is cut short
 * or is not Brotli's is refused; and the encoder returns when it runs out of memory.
 *
 * With KEEP as its first argument it leaves BRTEST.BR in the current directory, for another program to read. Prints
 * "brtest: ok" when everything matches, else what failed; the exit code is the number of failures.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <brotli/decode.h>
#include <brotli/encode.h>
#include <dos64.h>

#define SIZE    (256 * 1024)
#define ROOM    (SIZE + SIZE / 8)
#define VERSION 0x1002001

/** One of the files of Brotli's own tests, whose text most of comes from Brotli's method and not from the file. */
static const uint8_t known[]      = {0x1b, 0x76, 0x00, 0x00, 0x14, 0x4a, 0xac, 0x9b, 0x7a, 0xbd, 0xe1, 0x97, 0x9d, 0x7f,
                                     0x8e, 0xc2, 0x82, 0x36, 0x0e, 0x9c, 0xe0, 0x90, 0x03, 0xf7, 0x8b, 0x9e, 0x38, 0xe6,
                                     0xb6, 0x00, 0xab, 0xc3, 0xca, 0xa0, 0xc2, 0xda, 0x66, 0x36, 0xdc, 0xcd, 0x80, 0x8d,
                                     0x2e, 0x21, 0xd7, 0x6e, 0xe3, 0xea, 0x4c, 0xb8, 0xf0, 0xd2, 0xb8, 0xc7, 0xc2, 0x70,
                                     0x4d, 0x3a, 0xf0, 0x69, 0x7e, 0xa1, 0xb8, 0x45, 0x73, 0xab, 0xc4, 0x57, 0x1e};
static const char    known_text[] = "ukko nooa, ukko nooa oli kunnon mies, kun han meni saunaan, "
                                    "pisti laukun naulaan, ukko nooa, ukko nooa oli kunnon mies.";

static uint8_t data[SIZE], packed[ROOM], back[SIZE];
static int     failures;
static int     allocations_left = -1;  ///< The allocations that succeed before one fails, or -1 for all.

static void *allocate(void *opaque, size_t size)
{
    (void)opaque;

    if(allocations_left == 0) return NULL;

    if(allocations_left > 0) allocations_left--;

    return malloc(size);
}

static void release(void *opaque, void *address)
{
    (void)opaque;
    free(address);
}

static void check(int ok, const char *what)
{
    if(ok) return;

    printf("brtest: %s failed\n", what);
    failures++;
}

/** Whether @p size bytes expand to the data. */
static int expands(size_t size)
{
    size_t out = SIZE;

    memset(back, 0, SIZE);

    return BrotliDecoderDecompress(size, packed, &out, back) == BROTLI_DECODER_RESULT_SUCCESS && out == SIZE &&
           !memcmp(data, back, SIZE);
}

/** Compresses the data in pieces of @p piece bytes, with @p dictionary unless it is NULL; returns the size, or 0. */
static size_t compress(size_t piece, int quality, int window, const uint8_t *dictionary, size_t dictionary_size)
{
    BrotliEncoderState              *state    = BrotliEncoderCreateInstance(allocate, release, NULL);
    BrotliEncoderPreparedDictionary *prepared = NULL;
    size_t                           in = 0, out = 0;
    int                              ok = state != NULL;

    ok = ok && BrotliEncoderSetParameter(state, BROTLI_PARAM_QUALITY, quality);
    ok = ok && BrotliEncoderSetParameter(state, BROTLI_PARAM_LARGE_WINDOW, window > BROTLI_MAX_WINDOW_BITS);
    ok = ok && BrotliEncoderSetParameter(state, BROTLI_PARAM_LGWIN, window);

    if(ok && dictionary)
    {
        prepared = BrotliEncoderPrepareDictionary(BROTLI_SHARED_DICTIONARY_RAW, dictionary_size, dictionary, quality,
                                                  NULL, NULL, NULL);
        ok       = prepared && BrotliEncoderAttachPreparedDictionary(state, prepared);
    }

    while(ok && !BrotliEncoderIsFinished(state))
    {
        size_t         given = SIZE - in < piece ? SIZE - in : piece, left = given;
        size_t         room = ROOM - out < piece ? ROOM - out : piece, room_left = room;
        const uint8_t *next_in  = data + in;
        uint8_t       *next_out = packed + out;

        ok = room &&
             BrotliEncoderCompressStream(state, in + given == SIZE ? BROTLI_OPERATION_FINISH : BROTLI_OPERATION_PROCESS,
                                         &left, &next_in, &room_left, &next_out, NULL);
        in += given - left;
        out += room - room_left;
    }

    BrotliEncoderDestroyInstance(state);
    BrotliEncoderDestroyPreparedDictionary(prepared);
    return ok ? out : 0;
}

/** Expands @p size bytes in pieces of @p piece; returns whether they are the data. */
static int expands_in_pieces(size_t size, size_t piece, int large, const uint8_t *dictionary, size_t dictionary_size)
{
    BrotliDecoderState *state  = BrotliDecoderCreateInstance(NULL, NULL, NULL);
    BrotliDecoderResult result = BROTLI_DECODER_RESULT_ERROR;
    size_t              in = 0, out = 0;
    int                 ok = state && BrotliDecoderSetParameter(state, BROTLI_DECODER_PARAM_LARGE_WINDOW, large);

    if(ok && dictionary)
        ok = BrotliDecoderAttachDictionary(state, BROTLI_SHARED_DICTIONARY_RAW, dictionary_size, dictionary);

    memset(back, 0, SIZE);

    while(ok)
    {
        size_t         given = size - in < piece ? size - in : piece, left = given;
        size_t         room = SIZE - out < piece ? SIZE - out : piece, room_left = room;
        const uint8_t *next_in  = packed + in;
        uint8_t       *next_out = back + out;

        result = BrotliDecoderDecompressStream(state, &left, &next_in, &room_left, &next_out, NULL);
        in += given - left;
        out += room - room_left;
        ok = (result == BROTLI_DECODER_RESULT_NEEDS_MORE_INPUT && in < size) ||
             (result == BROTLI_DECODER_RESULT_NEEDS_MORE_OUTPUT && out < SIZE);
    }

    BrotliDecoderDestroyInstance(state);
    return result == BROTLI_DECODER_RESULT_SUCCESS && in == size && out == SIZE && !memcmp(data, back, SIZE);
}

int main(int argc, char **argv)
{
    int      keep   = argc > 1 && !dos64_stricmp(argv[1], "KEEP");
    unsigned random = 1;
    size_t   size;

    // Half of it compresses.
    for(int i = 0; i < SIZE; i++)
    {
        random  = random * 1103515245 + 12345;
        data[i] = i / 4096 % 2 ? (uint8_t)(random >> 16) : (uint8_t)(i * 7 + i / 512);
    }

    check(BrotliEncoderVersion() == VERSION && BrotliDecoderVersion() == VERSION, "the version");

    size = sizeof(back);
    check(BrotliDecoderDecompress(sizeof(known), known, &size, back) == BROTLI_DECODER_RESULT_SUCCESS &&
              size == sizeof(known_text) - 1 && !memcmp(known_text, back, size),
          "expanding a file of Brotli's tests");

    for(int quality = BROTLI_MIN_QUALITY; quality <= BROTLI_MAX_QUALITY; quality++)
    {
        char what[32];

        snprintf(what, sizeof(what), "quality %d", quality);
        size = ROOM;
        check(BrotliEncoderCompress(quality, BROTLI_DEFAULT_WINDOW, BROTLI_DEFAULT_MODE, SIZE, data, &size, packed) &&
                  size < SIZE * 3 / 4 && expands(size),
              what);
    }

    // What the last quality made, the best one's.
    check(!expands(size - 1), "refusing data cut short");

    if(keep)
    {
        FILE *file = fopen("BRTEST.BR", "wb");
        int   ok   = file && fwrite(packed, 1, size, file) == size;

        if(file) ok &= !fclose(file);

        check(ok, "writing BRTEST.BR");
    }

    memset(packed, 0xFF, sizeof(known));
    check(!expands(sizeof(known)), "refusing what is not Brotli's");

    size = compress(1000, 5, BROTLI_DEFAULT_WINDOW, NULL, 0);
    check(size && expands_in_pieces(size, 777, 0, NULL, 0), "compressing in pieces");

    // The largest one, 30 bits, takes 2 GB.
    size = compress(65536, 9, BROTLI_MAX_WINDOW_BITS + 2, NULL, 0);
    check(size && expands_in_pieces(size, 65536, 1, NULL, 0), "a large window");

    // The data's own start as the dictionary, half of which does not compress without it.
    size_t plain = compress(65536, 9, BROTLI_DEFAULT_WINDOW, NULL, 0);

    size = compress(65536, 9, BROTLI_DEFAULT_WINDOW, data, SIZE / 2);
    check(size && size < plain * 3 / 4 && expands_in_pieces(size, 65536, 0, data, SIZE / 2), "a dictionary");
    check(!expands_in_pieces(size, 65536, 0, NULL, 0), "refusing data without its dictionary");

    // Every allocation fails in its turn, and then none. The data goes in one piece, as Brotli's encoder gave an empty
    // stream and no error when it had no memory to keep it.
    static const int qualities[] = {1, 5};

    for(size_t i = 0; i < sizeof(qualities) / sizeof(*qualities); i++)
    {
        int failed = -1;

        do
        {
            allocations_left = ++failed;
            size             = compress(SIZE, qualities[i], BROTLI_DEFAULT_WINDOW, NULL, 0);
        } while(!size && failed < 1000);

        check(failed > 3 && expands(size), "running out of memory");
    }

    if(!failures) printf("brtest: ok\n");

    return failures;
}