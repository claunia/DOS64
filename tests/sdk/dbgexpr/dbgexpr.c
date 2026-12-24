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
 * @file dbgexpr.c
 * @brief A C program built with debugging information, on which DEBUG's call stack and expressions are tried.
 *
 * main() calls sum_point(), which calls TESTDLL.DLL's testdll_add(): stopped there, DEBUG shows the three frames
 * with their arguments, the locals of each, a structure, an array, a string and an enumeration, and sets counter,
 * which main() prints after the call.
 */

#include <stdio.h>

__declspec(dllimport) int testdll_add(int a, int b);

enum colour
{
    RED   = 1,
    GREEN = 2,
    BLUE  = 4
};

struct point
{
    int         x, y;
    enum colour colour;
    const char *label;
};

struct point origin     = {1, 2, GREEN, "origin"};
int          primes[5]  = {2, 3, 5, 7, 11};
char         greeting[] = "hello";
int          counter    = 0;

static __attribute__((noinline)) int sum_point(const struct point *p, int scale)
{
    int total = (p->x + p->y) * scale;

    return testdll_add(total, counter);
}

int main(void)
{
    struct point local  = {3, 4, BLUE, "local"};
    int          result = sum_point(&local, 2);

    printf("DBGEXPR %d %d\n", result, counter);
    return 0;
}