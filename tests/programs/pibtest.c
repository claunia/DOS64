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
 * @file pibtest.c
 * @brief Checks the Process Info Block; the exit code has a bit set for each check that fails.
 */

#include "dos64.h"

int main(dos64_pib *pib)
{
    int failed = 0;

    if(pib->size < sizeof(dos64_pib) || pib->version != 1) failed |= 1;
    if(!test_ends_with(pib->program, "\\TESTS\\PIBTEST.EXE")) failed |= 2;
    if(test_strcmp(pib->command_line, "one two  three")) failed |= 4;
    if(!test_getenv(pib, "COMSPEC") || !test_getenv(pib, "PATH")) failed |= 8;
    if((const dos64_pib *)DOS64_CALL0(DOS64_SYS_GET_PIB) != pib) failed |= 16;
    if(!pib->image || !pib->stack || pib->stack_size < 65536) failed |= 32;

    // The stack is the one the PIB describes.
    char here;

    if(&here < (char *)pib->stack || &here >= (char *)pib->stack + pib->stack_size) failed |= 64;

    return failed;
}