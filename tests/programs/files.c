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
 * @file files.c
 * @brief Checks the file handle syscalls on C:; the exit code has a bit set for each check that fails.
 *
 * It leaves C:\\TESTS\\New File.txt ("Hel") and C:\\TESTS\\BIG.DAT behind, for fsck.fat to check the volume.
 */

#include "dos64.h"

static int same(const char *a, const char *b, size_t length)
{
    for(size_t i = 0; i < length; i++)
        if(a[i] != b[i]) return 0;

    return 1;
}

static char big[100000], back[100000];

int main(dos64_pib *pib)
{
    int     failed = 0;
    char    buffer[64];
    int64_t h;

    (void)pib;

    // Create, write, seek, read, and set the size with a write of nothing.
    h = DOS64_CALL2(DOS64_SYS_CREATE, "C:\\TESTS\\New File.txt", 0);

    if(h < 5) return 1;

    if(test_write(h, "Hello, file!\r\n") != 14) failed |= 1 << 1;
    if(DOS64_CALL3(DOS64_SYS_SEEK, h, 0, DOS64_SEEK_SET) != 0) failed |= 1 << 2;
    if(DOS64_CALL3(DOS64_SYS_READ, h, buffer, sizeof(buffer)) != 14 || !same(buffer, "Hello, file!\r\n", 14))
        failed |= 1 << 3;
    if(DOS64_CALL3(DOS64_SYS_SEEK, h, 0, DOS64_SEEK_END) != 14) failed |= 1 << 4;
    if(DOS64_CALL3(DOS64_SYS_SEEK, h, 5, DOS64_SEEK_SET) != 5 || DOS64_CALL3(DOS64_SYS_WRITE, h, buffer, 0) != 0)
        failed |= 1 << 5;

    dos64_file_info info;

    if(DOS64_CALL2(DOS64_SYS_FILE_INFO, h, &info) != 0 || info.size != 5 || info.drive != 2) failed |= 1 << 6;
    if(DOS64_CALL1(DOS64_SYS_CLOSE, h) != 0) failed |= 1 << 7;

    // Read only: reads work, writes do not.
    h = DOS64_CALL3(DOS64_SYS_OPEN, "c:\\tests\\NEW FILE.TXT", DOS64_OPEN_READ, 0);

    if(h < 0 || DOS64_CALL3(DOS64_SYS_READ, h, buffer, sizeof(buffer)) != 5 || !same(buffer, "Hello", 5))
        failed |= 1 << 8;
    if(test_write(h, "x") != -DOS64_E_ACCESS_DENIED) failed |= 1 << 9;

    DOS64_CALL1(DOS64_SYS_CLOSE, h);

    // Errors.
    if(DOS64_CALL3(DOS64_SYS_OPEN, "C:\\TESTS\\NOSUCH.TXT", DOS64_OPEN_READ, 0) != -DOS64_E_FILE_NOT_FOUND)
        failed |= 1 << 10;
    if(DOS64_CALL3(DOS64_SYS_OPEN, "C:\\NODIR\\X.TXT", DOS64_OPEN_READ | DOS64_OPEN_CREATE, 0) !=
       -DOS64_E_PATH_NOT_FOUND)
        failed |= 1 << 11;
    if(DOS64_CALL3(DOS64_SYS_OPEN, "C:\\TESTS\\New File.txt",
                   DOS64_OPEN_READ_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_EXCLUSIVE, 0) != -DOS64_E_FILE_EXISTS)
        failed |= 1 << 12;
    if(DOS64_CALL3(DOS64_SYS_OPEN, "C:\\TESTS", DOS64_OPEN_READ, 0) != -DOS64_E_ACCESS_DENIED) failed |= 1 << 13;

    // A device name in any directory, with an extension.
    h = DOS64_CALL3(DOS64_SYS_OPEN, "C:\\TESTS\\NUL.TXT", DOS64_OPEN_READ_WRITE, 0);

    if(h < 0 || test_write(h, "abc") != 3 || DOS64_CALL3(DOS64_SYS_READ, h, buffer, 4) != 0) failed |= 1 << 14;

    DOS64_CALL1(DOS64_SYS_CLOSE, h);

    // Appending.
    h = DOS64_CALL3(DOS64_SYS_OPEN, "C:\\TESTS\\New File.txt", DOS64_OPEN_READ_WRITE | DOS64_OPEN_APPEND, 0);

    if(h < 0 || test_write(h, "!!") != 2 || DOS64_CALL3(DOS64_SYS_SEEK, h, 0, DOS64_SEEK_SET) != 0 ||
       DOS64_CALL3(DOS64_SYS_READ, h, buffer, sizeof(buffer)) != 7 || !same(buffer, "Hello!!", 7))
        failed |= 1 << 15;

    // Truncating at the position.
    if(DOS64_CALL3(DOS64_SYS_SEEK, h, 3, DOS64_SEEK_SET) != 3 || DOS64_CALL1(DOS64_SYS_TRUNCATE, h) != 0 ||
       DOS64_CALL3(DOS64_SYS_SEEK, h, 0, DOS64_SEEK_END) != 3)
        failed |= 1 << 16;

    DOS64_CALL1(DOS64_SYS_CLOSE, h);

    // A file of many clusters, written and read back after closing.
    for(size_t i = 0; i < sizeof(big); i++) big[i] = (char)(i * 7 % 251);

    h = DOS64_CALL2(DOS64_SYS_CREATE, "C:\\TESTS\\BIG.DAT", 0);

    if(h < 0 || DOS64_CALL3(DOS64_SYS_WRITE, h, big, sizeof(big)) != (int64_t)sizeof(big)) failed |= 1 << 17;

    DOS64_CALL1(DOS64_SYS_FLUSH, h);
    DOS64_CALL1(DOS64_SYS_CLOSE, h);

    h = DOS64_CALL3(DOS64_SYS_OPEN, "C:\\TESTS\\BIG.DAT", DOS64_OPEN_READ, 0);

    if(h < 0 || DOS64_CALL3(DOS64_SYS_READ, h, back, sizeof(back)) != (int64_t)sizeof(back) ||
       !same(big, back, sizeof(big)))
        failed |= 1 << 18;

    DOS64_CALL1(DOS64_SYS_CLOSE, h);

    if(DOS64_CALL3(DOS64_SYS_SEEK, h, 0, DOS64_SEEK_SET) != -DOS64_E_INVALID_HANDLE) failed |= 1 << 19;

    test_write(DOS64_STDAUX, failed ? "FILES.EXE: failed\r\n" : "FILES.EXE: all passed\r\n");

    return failed;
}