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
 * @file parent.c
 * @brief Runs CHILD.EXE and checks what EXEC gives back; the exit code has a bit set for each check that fails.
 */

#include "dos64.h"

int main(dos64_pib *pib)
{
    int failed = 0;

    (void)pib;

    // XMM6 and XMM15 are kept across calls in the Microsoft x64 ABI, so they must come back from EXEC as they were.
    __asm__ volatile("pxor %%xmm6, %%xmm6\npxor %%xmm15, %%xmm15" : : : "xmm6", "xmm15");

    int64_t result = DOS64_CALL3(DOS64_SYS_EXEC, "CHILD.EXE", "42", 0);

    if(result != 42) failed |= 1;
    if(DOS64_CALL0(DOS64_SYS_RETURN_CODE) != 42) failed |= 2;

    int mask;

    __asm__ volatile("pcmpeqd %%xmm6, %%xmm15\npmovmskb %%xmm15, %0" : "=r"(mask) : : "xmm15");

    if(mask != 0xFFFF) failed |= 4;

    // A program that faults ends with DOS64_ENDED_FAULT; one that does not exist is not found.
    if(DOS64_CALL3(DOS64_SYS_EXEC, "WXTEST.EXE", "", 0) != DOS64_ENDED_FAULT << 8) failed |= 8;
    if(DOS64_CALL3(DOS64_SYS_EXEC, "NOSUCH.EXE", "", 0) != -DOS64_E_FILE_NOT_FOUND) failed |= 16;

    // A child gets the environment it is given.
    if(DOS64_CALL3(DOS64_SYS_EXEC, "CHILD.EXE", "7", "A=1\0B=2\0") != 7) failed |= 32;

    return failed;
}