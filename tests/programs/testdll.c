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
 * @file testdll.c
 * @brief A test DLL: exports, a per-module TLS variable, and its entry point reporting on AUX.
 *
 * DLLTEST.EXE imports from it. Its entry point says on AUX when it attaches and detaches, and refuses to start when the
 * program's environment has TESTDLL=REFUSE, for DLLLOOP.EXE.
 */

#include "dos64.h"

__attribute__((section(".dos64"), used)) const dos64_program_header dos64_header = {
    .magic     = {'D', 'O', 'S', '6', '4', 'E', 'X', 'E'},
    .abi_major = DOS64_ABI_MAJOR,
    .abi_minor = DOS64_ABI_MINOR,
};

static __thread int calls = 100;
static int          attached;

__declspec(dllexport) int testdll_add(int a, int b) { return a + b; }

/** Counts calls in TLS, starting from the template's 100. */
__declspec(dllexport) int testdll_count(void) { return ++calls; }

__declspec(dllexport) int testdll_attached(void) { return attached; }

/** The entry point the kernel calls with the reason: 1 when the program starts, 0 when it ends. */
int dos64_dll_start(void *module, uint32_t reason, void *reserved)
{
    (void)module;
    (void)reserved;

    const dos64_pib *pib    = (const dos64_pib *)DOS64_CALL0(DOS64_SYS_GET_PIB);
    const char      *refuse = reason ? test_getenv(pib, "TESTDLL") : NULL;

    if(refuse && !test_strcmp(refuse, "REFUSE"))
    {
        test_write(DOS64_STDAUX, "TESTDLL.DLL: refused to start\r\n");
        return 0;
    }

    attached = (int)reason;
    test_write(DOS64_STDAUX, reason ? "TESTDLL.DLL: attached\r\n" : "TESTDLL.DLL: detached\r\n");

    return 1;
}