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
 * @file lib.c
 * @brief LIB.DLL, for DEBUG's readers' tests: exported functions, one exported by name only from its export table.
 */

int lib_calls;

__declspec(dllexport) int lib_scale(int value, int factor)
{
    lib_calls++;
    return value * factor;
}

__declspec(dllexport) int lib_negate(int value) { return -value; }

int dos64_dll_start(void) { return 1; }