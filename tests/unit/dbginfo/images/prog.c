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
 * @file prog.c
 * @brief A program for DEBUG's readers' tests: functions, globals, an inlined call, structures and a DLL's function.
 *
 * Built without the C library by make-images.sh; the tests know its lines, so a change to this file needs the images
 * made again and the tests' line numbers checked.
 */

#include "lib.h"

struct point
{
    int           x, y;
    unsigned char flags : 3;
    unsigned char kind  : 5;
};

typedef struct point point_t;

enum colour
{
    COLOUR_RED   = 1,
    COLOUR_GREEN = 2,
    COLOUR_BLUE  = 4
};

int             counter    = 7;
static point_t  origin     = {1, 2, 3, 4};
const char      greeting[] = "hello";
enum colour     paint      = COLOUR_GREEN;
volatile double ratio      = 0.5;

static inline __attribute__((always_inline)) int twice(int value) { return value * 2; }

__attribute__((noinline)) int add_points(const point_t *a, const point_t *b)
{
    int sum = a->x + b->x;

    sum += a->y + b->y;
    return twice(sum);
}

static __attribute__((noinline)) int count_down(int n)
{
    int total = 0;

    for(int i = n; i > 0; i--)
    {
        int square = i * i;

        total += square;
    }

    return total;
}

void dos64_start(void)
{
    point_t p = {3, 4, 1, 2};

    counter += add_points(&p, &origin);
    counter += count_down(counter & 7);
    counter += lib_scale(counter, 3);

    for(;;) {}
}