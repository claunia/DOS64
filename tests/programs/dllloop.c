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
 * @file dllloop.c
 * @brief Loads and unloads DLLs many times, and checks that no memory is lost; the failure mask goes to AUX.
 *
 * It runs DLLTEST.EXE, which imports from TESTDLL.DLL, DLLTEST.EXE again with TESTDLL=REFUSE, which makes the DLL's
 * entry point refuse to start, and NODLL.EXE, whose DLL is missing, again and again, and compares the free memory and
 * the kernel heap in use before and after. The first round is not counted: the disk buffers and the kernel heap grow
 * once, for what is read the first time.
 */

#include "dos64.h"

#define ROUNDS 25

/** The memory DOS64 has free, and the bytes of its heap in use. */
static int memory(uint64_t *free, uint64_t *heap)
{
    dos64_memory_info info = {.size = sizeof(info)};

    if(DOS64_CALL1(DOS64_SYS_MEMORY_INFO, &info) < 0) return 0;

    *free = info.free;
    *heap = info.kernel_heap_used;
    return 1;
}

/** Writes "DLLLOOP.EXE: <what> <value in hex>" to AUX. */
static void tell(const char *what, uint64_t value)
{
    char hex[17];

    for(int i = 0; i < 16; i++) hex[i] = "0123456789abcdef"[(value >> (60 - 4 * i)) & 0xF];

    hex[16] = '\0';
    test_write(DOS64_STDAUX, "DLLLOOP.EXE: ");
    test_write(DOS64_STDAUX, what);
    test_write(DOS64_STDAUX, hex);
    test_write(DOS64_STDAUX, "\r\n");
}

/** One round: the program with its DLL, with its DLL refusing to start, then the one whose DLL is missing. */
static int round_trip(void)
{
    int failed = 0;

    if(DOS64_CALL3(DOS64_SYS_EXEC, "DLLTEST.EXE", "", 0) != 0) failed |= 1 << 0;
    if(DOS64_CALL3(DOS64_SYS_EXEC, "DLLTEST.EXE", "", "TESTDLL=REFUSE\0") != -DOS64_E_DLL_INIT_FAILED) failed |= 1 << 5;
    if(DOS64_CALL3(DOS64_SYS_EXEC, "NODLL.EXE", "", 0) != -DOS64_E_MODULE_NOT_FOUND) failed |= 1 << 1;

    return failed;
}

int main(dos64_pib *pib)
{
    uint64_t free_before, heap_before, free_after, heap_after;
    int      failed = round_trip();

    (void)pib;

    if(!memory(&free_before, &heap_before)) failed |= 1 << 2;

    for(int i = 0; i < ROUNDS; i++) failed |= round_trip();

    if(!memory(&free_after, &heap_after)) failed |= 1 << 2;

    tell("free before ", free_before);
    tell("free after  ", free_after);
    tell("heap before ", heap_before);
    tell("heap after  ", heap_after);

    if(free_after < free_before) failed |= 1 << 3;
    if(heap_after > heap_before) failed |= 1 << 4;

    return test_report("DLLLOOP.EXE", failed);
}