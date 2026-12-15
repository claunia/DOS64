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
 * @file ctrlc.c
 * @brief Checks Ctrl-C handling, typed at from LEMU: a handler that goes on, then the default that ends the program.
 *
 * Its progress goes to AUX. With BREAK=ON every syscall checks for a break, so sleeping is enough to notice one.
 */

#include "dos64.h"

static volatile int caught;

static int handler(void)
{
    caught++;

    return 1;
}

/** Sleeps until @p done is set or about fifteen seconds have passed. */
static void wait_for(volatile int *done)
{
    for(int i = 0; i < 300 && (!done || !*done); i++) DOS64_CALL1(DOS64_SYS_SLEEP, 50);
}

int main(dos64_pib *pib)
{
    (void)pib;

    DOS64_CALL1(DOS64_SYS_BREAK, 1);
    DOS64_CALL2(DOS64_SYS_SET_HANDLER, DOS64_HANDLER_CTRL_C, handler);
    test_write(DOS64_STDAUX, "CTRLC.EXE: press Ctrl-C\r\n");
    wait_for(&caught);
    test_write(DOS64_STDAUX, caught ? "CTRLC.EXE: the handler went on\r\n" : "CTRLC.EXE: no break seen\r\n");

    // Without a handler, the next break ends the program.
    DOS64_CALL2(DOS64_SYS_SET_HANDLER, DOS64_HANDLER_CTRL_C, 0);
    test_write(DOS64_STDAUX, "CTRLC.EXE: press Ctrl-C again to end\r\n");
    wait_for(NULL);
    test_write(DOS64_STDAUX, "CTRLC.EXE: still running\r\n");

    return 1;
}