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
 * @file nodll.c
 * @brief Imports from GONEDLL.DLL, which is not on the disk: EXEC must refuse to start it.
 *
 * DLLTEST.EXE runs it and checks the error.
 */

#include "dos64.h"

__declspec(dllimport) int gonedll_value(void);

int main(dos64_pib *pib)
{
    (void)pib;

    return gonedll_value();
}