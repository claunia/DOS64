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
 * @file dlltest.c
 * @brief Checks DLL imports and thread-local storage; the failure mask goes to AUX.
 *
 * It imports from TESTDLL.DLL, has TLS of its own and a TLS callback, and checks that a program whose DLL is missing
 * does not start.
 */

#include "dos64.h"

__declspec(dllimport) int testdll_add(int a, int b);
__declspec(dllimport) int testdll_count(void);
__declspec(dllimport) int testdll_attached(void);

static __thread int      mine = 7;
static __thread uint64_t zeroed;
static int               callback_reason = -1;

static void on_tls(void *module, uint32_t reason, void *reserved)
{
    (void)module;
    (void)reserved;

    callback_reason = (int)reason;
}

/** A TLS callback, between __xl_a and __xl_z. */
__attribute__((section(".CRT$XLB"), used)) void (*const tls_callback)(void *, uint32_t, void *) = on_tls;

int main(dos64_pib *pib)
{
    int failed = 0;

    (void)pib;

    if(testdll_add(2, 3) != 5) failed |= 1 << 0;
    if(!testdll_attached()) failed |= 1 << 1;
    if(testdll_count() != 101 || testdll_count() != 102) failed |= 1 << 2;

    // The program's own TLS: its template, then what it writes.
    if(mine != 7 || zeroed != 0) failed |= 1 << 3;

    mine   = 8;
    zeroed = 0x1122334455667788ULL;

    if(mine != 8 || zeroed != 0x1122334455667788ULL) failed |= 1 << 4;
    if(callback_reason != 1) failed |= 1 << 5;

    // GS points to the thread block, which points to itself at 30h.
    uint64_t self;

    __asm__ volatile("movq %%gs:0x30, %0" : "=r"(self));

    if(!self || self & 0xFFF) failed |= 1 << 6;

    // The module holding an address: the program, and the DLL, each by an address inside it.
    extern char __ImageBase;

    if(DOS64_CALL1(DOS64_SYS_FIND_MODULE, (uint64_t)&main) != (int64_t)&__ImageBase ||
       DOS64_CALL1(DOS64_SYS_FIND_MODULE, (uint64_t)&testdll_add) == (int64_t)&__ImageBase ||
       DOS64_CALL1(DOS64_SYS_FIND_MODULE, (uint64_t)&testdll_add) < 0 || DOS64_CALL1(DOS64_SYS_FIND_MODULE, 16) >= 0)
        failed |= 1 << 8;

    // A program whose DLL is missing does not start.
    if(DOS64_CALL3(DOS64_SYS_EXEC, "NODLL.EXE", "", 0) != -DOS64_E_MODULE_NOT_FOUND) failed |= 1 << 7;

    return test_report("DLLTEST.EXE", failed);
}