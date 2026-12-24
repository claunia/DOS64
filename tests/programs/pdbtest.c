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
 * @file pdbtest.c
 * @brief What DEBUG's reader of CodeView is tried on: built with -gcodeview, its PDB beside it; the result goes to AUX.
 *
 * It adds four numbers into a structure through a function, so that DEBUG stops at the function and at one of its
 * lines, and shows the structure's members change.
 */

#include "dos64.h"

struct pdbtest_tally
{
    int         count;
    int         total;
    const char *name;
};

struct pdbtest_tally pdbtest_tally = {0, 0, "PDBTEST"};

/** Adds twice @p value to the tally. */
__attribute__((noinline)) static int pdbtest_add(struct pdbtest_tally *tally, int value)
{
    int doubled = value * 2;

    tally->count++;
    tally->total += doubled;
    return tally->total;
}

int main(dos64_pib *pib)
{
    int failed = 0;

    (void)pib;

    for(int i = 1; i <= 4; i++) pdbtest_add(&pdbtest_tally, i);

    if(pdbtest_tally.count != 4 || pdbtest_tally.total != 20) failed |= 1 << 0;

    return test_report("PDBTEST.EXE", failed);
}