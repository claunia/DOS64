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
 * @file dbgsrc.c
 * @brief What DEBUG's source stepping, breakpoints and watchpoints are tried on, built by the SDK with -g.
 *
 * A function that calls an inlined function, a function with debugging information and one of the C library, which
 * has none; a loop that writes a global, for conditions, hit counts and a watchpoint on the variable; and, run as
 * DBGSRC SPIN, a loop without system calls that only DEBUG ends, after Ctrl+Break stops it, by setting a variable.
 * The runtime test finds the lines it stops at by the "L:" marks at their ends.
 */

#include <stdio.h>
#include <string.h>

volatile int           dbgsrc_total;
volatile int           dbgsrc_release;
volatile unsigned long dbgsrc_spins;
char                   dbgsrc_word[] = "debugged";

static inline __attribute__((always_inline)) int dbgsrc_twice(int value)
{
    return value * 2;  // L:twice
}

__attribute__((noinline)) int dbgsrc_square(int value)
{
    int result = value * value;  // L:square

    return result;
}

__attribute__((noinline)) int dbgsrc_compute(int value)
{
    int doubled = dbgsrc_twice(value);       // L:compute
    int squared = dbgsrc_square(doubled);    // L:call-square
    int length  = (int)strlen(dbgsrc_word);  // L:call-strlen

    return squared + length;  // L:compute-return
}

int main(int argc, char **argv)
{
    int result = dbgsrc_compute(3);  // L:main-compute

    for(int i = 0; i < 6; i++)
    {
        printf("DBGSRC: iteration %d\n", i);  // L:loop-print
        dbgsrc_total += i;                    // L:loop-total
    }

    if(argc > 1 && !strcmp(argv[1], "SPIN"))
    {
        printf("DBGSRC: spinning\n");
        fflush(stdout);

        while(!dbgsrc_release) dbgsrc_spins++;  // L:spin
    }

    printf("DBGSRC: result %d, total %d\n", result, dbgsrc_total);
    return result == 44 && dbgsrc_total == 15 ? 0 : 1;
}