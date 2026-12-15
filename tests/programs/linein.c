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
 * @file linein.c
 * @brief Reads a line from the console and writes it to AUX, for typing at it from LEMU.
 */

#include "dos64.h"

int main(dos64_pib *pib)
{
    char line[128];

    (void)pib;

    test_write(DOS64_STDOUT, "Type a line: ");

    int64_t n = DOS64_CALL2(DOS64_SYS_CONSOLE_LINE, line, sizeof(line));

    test_write(DOS64_STDAUX, "LINEIN.EXE: ");
    test_write(DOS64_STDAUX, n >= 0 ? line : "(error)");
    test_write(DOS64_STDAUX, "\r\n");

    return n < 0 ? 1 : 0;
}