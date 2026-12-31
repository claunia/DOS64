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
 * @file bz2test.c
 * @brief Runtime test of the SDK's libbz2: data compressed in memory, through a file and through a DOS64 handle comes
 * back the same.
 *
 * Prints "bz2test: ok" when every round trip matches, else what failed; the exit code is the number of failures.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <bzlib.h>
#include <dos64.h>

#define SIZE (1024 * 1024)
#define FILE_NAME "BZ2TEST.BZ2"

static int failures;

static void check(int ok, const char *what)
{
    printf("bz2test: %s %s\n", what, ok ? "matches" : "FAILED");
    failures += !ok;
}

/** Whether @p in, which it closes, expands to @p data, using @p back. */
static int expands(BZFILE *in, const char *data, char *back)
{
    if(!in) return 0;

    memset(back, 0, SIZE);

    // A read past the end tells that nothing follows.
    int  read = BZ2_bzread(in, back, SIZE);
    char more;
    int  ok = read == SIZE && BZ2_bzread(in, &more, 1) == 0 && !memcmp(data, back, SIZE);

    BZ2_bzclose(in);
    return ok;
}

int main(void)
{
    unsigned room = SIZE + SIZE / 100 + 600, back_size = SIZE;
    char    *data = malloc(SIZE), *back = malloc(SIZE), *packed = malloc(room);

    if(!data || !back || !packed)
    {
        printf("bz2test: no memory\n");
        return 1;
    }

    // Every byte value, line ends and Ctrl-Z among them, which a text stream would change.
    for(size_t i = 0; i < SIZE; i++) data[i] = (char)(i * 7 + i / 4096);

    check(BZ2_bzBuffToBuffCompress(packed, &room, data, SIZE, 9, 0, 0) == BZ_OK &&
              BZ2_bzBuffToBuffDecompress(back, &back_size, packed, room, 0, 0) == BZ_OK && back_size == SIZE &&
              !memcmp(data, back, SIZE),
          "memory");

    BZFILE *out     = BZ2_bzopen(FILE_NAME, "w9");
    int     written = out && BZ2_bzwrite(out, data, SIZE) == SIZE;

    if(out) BZ2_bzclose(out);

    check(written && expands(BZ2_bzopen(FILE_NAME, "r"), data, back), "a file");

    int64_t handle = dos64_open(FILE_NAME, DOS64_OPEN_READ, 0);

    check(handle >= 0 && expands(BZ2_bzdopen((int)handle, "r"), data, back), "a handle");
    remove(FILE_NAME);

    if(!failures) printf("bz2test: ok\n");

    return failures;
}