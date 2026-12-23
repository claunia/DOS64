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
 * @file dbgtest.c
 * @brief What DEBUG's watchpoints are tried on; the failure mask goes to AUX.
 *
 * It is linked with TESTDLL.DLL, which the loader loads with it, as DLLTEST is. Run alone, it calls the DLL, then runs
 * itself as DBGTEST STEP, which sets TF and holds the step back with MOV SS over a syscall, into the kernel.
 */

#include "dos64.h"

__declspec(dllimport) int testdll_add(int a, int b);

static int self_test(void)
{
    int failed = 0;

    // The DLL it is linked with is there.
    if(testdll_add(2, 3) != 5) failed |= 1 << 0;

    // The step held back into the kernel: the child ends by vector 1, the system goes on.
    dos64_fault fault;

    if(DOS64_CALL3(DOS64_SYS_EXEC, "DBGTEST.EXE", "STEP", 0) < 0 ||
       (DOS64_CALL0(DOS64_SYS_RETURN_CODE) >> 8 & 0xFF) != DOS64_ENDED_FAULT ||
       DOS64_CALL1(DOS64_SYS_LAST_FAULT, &fault) < 0 || fault.vector != 1)
        failed |= 1 << 1;

    return test_report("DBGTEST.EXE", failed);
}

/**
 * A step that MOV SS holds back over a syscall, so that it reaches the kernel's syscall entry: the kernel goes on, and
 * the step, back in the program with TF, ends it with a debug exception. It used to stop the system.
 */
static int held_step(void)
{
    __asm__ volatile("mov %%ss, %%cx\n"
                     "mov %0, %%eax\n"
                     "pushfq\n"
                     "orq $0x100, (%%rsp)\n"
                     "popfq\n"
                     "mov %%cx, %%ss\n"
                     "syscall\n"
                     "nop\n"
                     :
                     : "i"(DOS64_SYS_GET_PIB)
                     : "rax", "rcx", "r11", "memory");

    return 1;
}

int main(dos64_pib *pib)
{
    const char *line = pib->command_line;

    while(*line == ' ') line++;

    if(test_ends_with(line, "STEP")) return held_step();

    return self_test();
}