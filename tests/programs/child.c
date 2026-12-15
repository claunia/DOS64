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
 * @file child.c
 * @brief Exits with the number its command line gives, after clobbering vector registers.
 */

#include "dos64.h"

int main(dos64_pib *pib)
{
    int code = 0;

    for(const char *p = pib->command_line; *p >= '0' && *p <= '9'; p++) code = code * 10 + (*p - '0');

    // What it writes goes wherever its parent's standard output went.
    test_write(DOS64_STDOUT, "CHILD.EXE: ");
    test_write(DOS64_STDOUT, pib->command_line);
    test_write(DOS64_STDOUT, "\r\n");

    // A child is free to change every vector register; its parent must not see it.
    __asm__ volatile("pcmpeqd %%xmm6, %%xmm6\npcmpeqd %%xmm15, %%xmm15" : : : "xmm6", "xmm15");

    return code;
}