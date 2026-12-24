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
 * @file exitc.c
 * @brief The C program of M29's exit scenario, which calls EXITDLL.DLL, built with debugging information.
 *
 * A loop fills a structure and passes it to a function that calls the DLL, and writes a global with what they
 * return: DEBUG stops at the function, steps into the DLL and out, shows the call stack, the structure and the locals,
 * stops at a line when a condition holds and when the global is written. Built as EXITC.EXE with DWARF and as
 * EXITCP.EXE with a PDB file. The runtime test finds the lines it stops at by the "L:" marks at their ends.
 */

#include <stdio.h>

__declspec(dllimport) int exitdll_mix(int a, int b);

enum shade
{
    DARK  = 1,
    LIGHT = 2
};

struct sample
{
    int         index;
    int         value;
    enum shade  shade;
    const char *label;
};

volatile int exitc_total;

static __attribute__((noinline)) int exitc_measure(const struct sample *s)
{
    int mixed = exitdll_mix(s->index, s->value);  // L:c-mix

    return mixed + 1;  // L:c-return
}

int main(void)
{
    struct sample s      = {0, 10, DARK, "sample"};
    int           result = 0;

    for(int i = 0; i < 5; i++)  // L:c-loop
    {
        s.index = i;                  // L:c-index
        result += exitc_measure(&s);  // L:c-call
        exitc_total = result;         // L:c-total
    }

    printf("EXITC %d %d\n", result, exitc_total);
    return result == 125 ? 0 : 1;
}