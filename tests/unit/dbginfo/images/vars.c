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
 * @file vars.c
 * @brief A C program of DEBUG's expression and stack tests: structures that point to each other, a union, a
 * two-dimensional array, strings, enumerations, numbers of each kind, a unit's static and a block's local that hides a
 * global, and a call into lib.dll.
 */

#include "lib.h"

struct node
{
    int          value;
    const char  *name;
    struct node *next;
};

union number
{
    int           i;
    float         f;
    unsigned char bytes[4];
};

enum shade
{
    SHADE_DARK  = 1,
    SHADE_LIGHT = 2,
    SHADE_EDGE  = 4
};

typedef enum
{
    MODE_OFF,
    MODE_ON
} mode_t;

struct node second     = {2, "second", 0};
struct node first      = {1, "first", &second};
int         grid[2][3] = {
    {1, 2, 3},
    {4, 5, 6}
};
union number       number    = {.i = 0x3F800000};
const char        *message   = "a message";
double             scale     = 2.5;
float              ratio     = -0.25f;
signed char        small     = -5;
unsigned long long big       = 0x123456789ABCDEFull;
_Bool              flag      = 1;
enum shade         shade     = SHADE_DARK;
enum shade         shades    = SHADE_DARK | SHADE_EDGE;
mode_t             mode      = MODE_ON;
short              values[4] = {-1, 2, -3, 4};
int (*scaler)(int, int)      = lib_scale;
static int hidden            = 42;

__attribute__((noinline)) int walk(struct node *list, int limit)
{
    int total = 0;

    for(struct node *n = list; n && limit; n = n->next, limit--)
    {
        int scale = n->value * 10;

        total += scale;
    }

    return total + hidden + lib_scale(total, limit);
}

void dos64_start(void)
{
    int         local = 5;
    struct node own   = {3, "own", &first};

    local += walk(&own, 3);
    grid[0][0] = local;

    for(;;) {}
}