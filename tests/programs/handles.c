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
 * @file handles.c
 * @brief Checks handles on the standard devices; the exit code has a bit set for each check that fails.
 *
 * AUX is COM1, so what it writes shows in the serial log: "HANDLES.EXE: ..." lines.
 */

#include "dos64.h"

int main(dos64_pib *pib)
{
    int failed = 0;

    (void)pib;

    if(test_write(DOS64_STDAUX, "HANDLES.EXE: AUX works\r\n") != 24) failed |= 1;

    // A duplicate writes to the same device and closes on its own.
    int64_t copy = DOS64_CALL1(DOS64_SYS_DUPLICATE, DOS64_STDAUX);

    if(copy < 5 || test_write(copy, "HANDLES.EXE: the duplicate works\r\n") <= 0) failed |= 2;
    if(DOS64_CALL1(DOS64_SYS_CLOSE, copy) != 0) failed |= 4;
    if(DOS64_CALL1(DOS64_SYS_CLOSE, copy) != -DOS64_E_INVALID_HANDLE) failed |= 8;
    if(test_write(copy, "x") != -DOS64_E_INVALID_HANDLE) failed |= 16;
    if(test_write(300, "x") != -DOS64_E_INVALID_HANDLE) failed |= 32;
    if(DOS64_CALL3(DOS64_SYS_WRITE, DOS64_STDAUX, 0x10, 4) != -DOS64_E_BAD_POINTER) failed |= 64;

    // Standard output redirected to AUX, for this program and the children it runs.
    if(DOS64_CALL2(DOS64_SYS_REDIRECT, DOS64_STDAUX, DOS64_STDOUT) != DOS64_STDOUT) failed |= 128;
    if(test_write(DOS64_STDOUT, "HANDLES.EXE: standard output goes to AUX\r\n") <= 0) failed |= 256;
    if(DOS64_CALL3(DOS64_SYS_EXEC, "CHILD.EXE", "5 inherited the redirection", 0) != 5) failed |= 512;

    // The device is still open through handle 3 after closing standard output.
    if(DOS64_CALL1(DOS64_SYS_CLOSE, DOS64_STDOUT) != 0 || test_write(DOS64_STDAUX, "HANDLES.EXE: done\r\n") <= 0)
        failed |= 1024;

    return failed;
}