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
 * @file console.c
 * @brief Checks the console syscalls with standard input and output redirected; the failure mask goes to AUX.
 */

#include "dos64.h"

int main(dos64_pib *pib)
{
    int  failed = 0;
    char line[64];

    (void)pib;

    int64_t h = DOS64_CALL2(DOS64_SYS_CREATE, "C:\\TESTS\\INPUT.TXT", 0);

    if(h < 0) return test_report("CONSOLE.EXE", 1);

    test_write(h, "first line\r\nX\nsecond\r\n");
    DOS64_CALL3(DOS64_SYS_SEEK, h, 0, DOS64_SEEK_SET);

    // Standard input from the file.
    if(DOS64_CALL2(DOS64_SYS_REDIRECT, h, DOS64_STDIN) != DOS64_STDIN) failed |= 1 << 1;
    if(DOS64_CALL2(DOS64_SYS_CONSOLE_LINE, line, sizeof(line)) != 10 || test_strcmp(line, "first line"))
        failed |= 1 << 2;
    if(DOS64_CALL1(DOS64_SYS_CONSOLE_READ, 0) != 'X') failed |= 1 << 3;
    if(DOS64_CALL1(DOS64_SYS_CONSOLE_READ, 0) != '\n') failed |= 1 << 4;
    if(DOS64_CALL0(DOS64_SYS_CONSOLE_STATUS) != 1) failed |= 1 << 5;
    if(DOS64_CALL2(DOS64_SYS_CONSOLE_LINE, line, 4) != 3 || test_strcmp(line, "sec")) failed |= 1 << 6;
    if(DOS64_CALL0(DOS64_SYS_CONSOLE_STATUS) != 0) failed |= 1 << 7;

    // Standard output to AUX.
    if(DOS64_CALL2(DOS64_SYS_REDIRECT, DOS64_STDAUX, DOS64_STDOUT) != DOS64_STDOUT) failed |= 1 << 8;

    static const char text[] = "CONSOLE.EXE: written through standard output\r\n";

    if(DOS64_CALL2(DOS64_SYS_CONSOLE_WRITE, text, sizeof(text) - 1) != sizeof(text) - 1) failed |= 1 << 9;

    // Modes and the type-ahead buffer. The mode is CON's, not the program's: a shell waiting at its prompt has it
    // raw, so the checks start from cooked mode and give the mode back as they found it.
    int64_t mode = DOS64_CALL1(DOS64_SYS_CONSOLE_MODE, 0);

    if(mode < 0 || DOS64_CALL1(DOS64_SYS_CONSOLE_MODE, DOS64_CONSOLE_RAW) != 0) failed |= 1 << 10;
    if(DOS64_CALL1(DOS64_SYS_CONSOLE_MODE, 0) != DOS64_CONSOLE_RAW) failed |= 1 << 11;

    DOS64_CALL1(DOS64_SYS_CONSOLE_MODE, mode > 0 ? DOS64_CONSOLE_RAW : 0);
    if(DOS64_CALL0(DOS64_SYS_CONSOLE_FLUSH) != 0) failed |= 1 << 12;

    DOS64_CALL1(DOS64_SYS_CLOSE, h);
    DOS64_CALL1(DOS64_SYS_DELETE, "C:\\TESTS\\INPUT.TXT");

    return test_report("CONSOLE.EXE", failed);
}