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
 * @file lzotest.c
 * @brief Runtime test of the SDK's liblzo2: what each algorithm with a safe decompressor makes of the same data is what
 * LZO's own build makes of it on Linux, and comes back the same; and data cut short, or too big for its room, is
 * refused.
 *
 * Prints "lzotest: ok" when everything matches, else what failed; the exit code is the number of failures. With PRINT
 * as its first argument it prints the table of what it made instead of comparing, for another build of LZO.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <lzo/lzo1b.h>
#include <lzo/lzo1c.h>
#include <lzo/lzo1f.h>
#include <lzo/lzo1x.h>
#include <lzo/lzo1y.h>
#include <lzo/lzo1z.h>
#include <lzo/lzo2a.h>
#include <lzo/lzoconf.h>

#define SIZE (256 * 1024)
#define ROOM (SIZE + SIZE / 8 + 4096)

/** An algorithm, and the size and Adler-32 of what LZO's build on Linux compresses the test's data to. */
typedef struct
{
    const char      *name;
    lzo_compress_t   compress;
    lzo_decompress_t decompress;
    size_t           memory;
    unsigned         size;
    unsigned         sum;
} algorithm;

static const algorithm algorithms[] = {
    {    "LZO1X-1",    lzo1x_1_compress, lzo1x_decompress_safe,    LZO1X_1_MEM_COMPRESS, 139834, 0x6C35E83A},
    {"LZO1X-1(11)", lzo1x_1_11_compress, lzo1x_decompress_safe, LZO1X_1_11_MEM_COMPRESS, 141800, 0xD83BD66B},
    {"LZO1X-1(12)", lzo1x_1_12_compress, lzo1x_decompress_safe, LZO1X_1_12_MEM_COMPRESS, 141340, 0xD8BBE139},
    {"LZO1X-1(15)", lzo1x_1_15_compress, lzo1x_decompress_safe, LZO1X_1_15_MEM_COMPRESS, 140906, 0x641DFF16},
    {  "LZO1X-999",  lzo1x_999_compress, lzo1x_decompress_safe,  LZO1X_999_MEM_COMPRESS, 133664, 0x2C737947},
    {    "LZO1Y-1",    lzo1y_1_compress, lzo1y_decompress_safe,      LZO1Y_MEM_COMPRESS, 139824, 0x5FCDF04F},
    {  "LZO1Y-999",  lzo1y_999_compress, lzo1y_decompress_safe,  LZO1Y_999_MEM_COMPRESS, 133663, 0x3C167A61},
    {  "LZO1Z-999",  lzo1z_999_compress, lzo1z_decompress_safe,  LZO1Z_999_MEM_COMPRESS, 133664, 0x7F489007},
    {    "LZO1B-1",    lzo1b_1_compress, lzo1b_decompress_safe,      LZO1B_MEM_COMPRESS, 134561, 0xEAE4506F},
    {    "LZO1B-9",    lzo1b_9_compress, lzo1b_decompress_safe,      LZO1B_MEM_COMPRESS, 134691, 0x92893984},
    {  "LZO1B-999",  lzo1b_999_compress, lzo1b_decompress_safe,  LZO1B_999_MEM_COMPRESS, 133629, 0xFD398C34},
    {    "LZO1C-1",    lzo1c_1_compress, lzo1c_decompress_safe,      LZO1C_MEM_COMPRESS, 136308, 0x70379669},
    {    "LZO1C-9",    lzo1c_9_compress, lzo1c_decompress_safe,      LZO1C_MEM_COMPRESS, 134691, 0x29C2C572},
    {  "LZO1C-999",  lzo1c_999_compress, lzo1c_decompress_safe,  LZO1C_999_MEM_COMPRESS, 133443, 0x80A27B36},
    {    "LZO1F-1",    lzo1f_1_compress, lzo1f_decompress_safe,      LZO1F_MEM_COMPRESS, 136736, 0xFE0816A9},
    {  "LZO1F-999",  lzo1f_999_compress, lzo1f_decompress_safe,  LZO1F_999_MEM_COMPRESS, 133772, 0xD6D587FB},
    {  "LZO2A-999",  lzo2a_999_compress, lzo2a_decompress_safe,  LZO2A_999_MEM_COMPRESS, 148828, 0x9B425EC4},
};

static unsigned char data[SIZE], packed[ROOM], back[SIZE + 1];
static int           failures;

static void check(int ok, const char *what)
{
    if(ok) return;

    printf("lzotest: %s failed\n", what);
    failures++;
}

int main(int argc, char **argv)
{
    int      print  = argc > 1 && !strcmp(argv[1], "PRINT");
    unsigned random = 1;

    // Half of it compresses.
    for(int i = 0; i < SIZE; i++)
    {
        random  = random * 1103515245 + 12345;
        data[i] = i / 4096 % 2 ? (unsigned char)(random >> 16) : (unsigned char)(i * 7 + i / 512);
    }

    check(lzo_init() == LZO_E_OK, "starting the library");
    check(lzo_version() == LZO_VERSION, "the version");
    check(lzo_adler32(1, (const unsigned char *)"Wikipedia", 9) == 0x11E60398, "Adler-32");
    check(lzo_crc32(0, (const unsigned char *)"123456789", 9) == 0xCBF43926, "CRC-32");

    for(size_t i = 0; i < sizeof(algorithms) / sizeof(*algorithms); i++)
    {
        const algorithm *a      = &algorithms[i];
        void            *memory = malloc(a->memory);
        lzo_uint         size = ROOM, back_size = SIZE;

        if(!memory || a->compress(data, SIZE, packed, &size, memory) != LZO_E_OK)
        {
            check(0, a->name);
            free(memory);
            continue;
        }

        unsigned sum = lzo_adler32(1, packed, size);

        if(print)
            printf("%s %u 0x%08X\n", a->name, (unsigned)size, sum);
        else
            check(size == a->size && sum == a->sum, a->name);

        memset(back, 0, sizeof(back));
        check(a->decompress(packed, size, back, &back_size, memory) == LZO_E_OK && back_size == SIZE &&
                  !memcmp(data, back, SIZE),
              a->name);

        // The decompressors here are the safe ones: they stop at the end of what they read and of the room they have.
        back_size = SIZE;
        check(a->decompress(packed, size - 4, back, &back_size, memory) != LZO_E_OK, "refusing data cut short");
        back_size = SIZE / 2;
        check(a->decompress(packed, size, back, &back_size, memory) == LZO_E_OUTPUT_OVERRUN, "keeping to the room");
        free(memory);
    }

    if(!failures && !print) printf("lzotest: ok\n");

    return failures;
}