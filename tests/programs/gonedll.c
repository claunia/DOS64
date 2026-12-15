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
 * @file gonedll.c
 * @brief A DLL that is built but never staged, so that NODLL.EXE, which imports from it, cannot start.
 *
 * Only its import library is used.
 */

#include "dos64.h"

__attribute__((section(".dos64"), used)) const dos64_program_header dos64_header = {
    .magic     = {'D', 'O', 'S', '6', '4', 'E', 'X', 'E'},
    .abi_major = DOS64_ABI_MAJOR,
    .abi_minor = DOS64_ABI_MINOR,
};

__declspec(dllexport) int gonedll_value(void) { return 42; }

int dos64_dll_start(void *module, uint32_t reason, void *reserved)
{
    (void)module;
    (void)reason;
    (void)reserved;

    return 1;
}