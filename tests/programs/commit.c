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
 * @file commit.c
 * @brief Checks that committing a file open for writing lets another open find what was written.
 *
 * COMMIT [directory] writes COMMIT.TMP in the directory (the current one when none is given) and, while it is still
 * open, opens it again: after DOS64_SYS_FLUSH, and after closing a duplicate of its handle, as DOS programs commit a
 * file, the other open must find its size and its data. The exit code has a bit set for each check that fails, and
 * "COMMIT.EXE: all passed" or the failed bits go to AUX. The file is deleted at the end.
 */

#include "dos64.h"

static char path[260];

static int same(const char *a, const char *b, size_t length)
{
    for(size_t i = 0; i < length; i++)
        if(a[i] != b[i]) return 0;

    return 1;
}

/** Opens the file again, as another program would, and checks its size and what it holds. */
static int other_open_finds(const char *data, size_t length)
{
    char            back[64];
    dos64_file_info info;
    int64_t         h = DOS64_CALL3(DOS64_SYS_OPEN, path, DOS64_OPEN_READ | DOS64_OPEN_SHARE_DENY_NONE, 0);

    if(h < 0) return 0;

    int found = DOS64_CALL2(DOS64_SYS_FILE_INFO, h, &info) == 0 && info.size == length &&
                DOS64_CALL3(DOS64_SYS_READ, h, back, sizeof(back)) == (int64_t)length && same(back, data, length);

    DOS64_CALL1(DOS64_SYS_CLOSE, h);
    return found;
}

int main(dos64_pib *pib)
{
    int         failed = 0;
    size_t      n      = 0;
    const char *arg    = pib->command_line;

    while(*arg == ' ') arg++;

    for(; *arg && *arg != ' ' && n < sizeof(path) - 12; arg++) path[n++] = *arg;

    if(n && path[n - 1] != '\\' && path[n - 1] != ':') path[n++] = '\\';

    for(const char *p = "COMMIT.TMP"; *p; p++) path[n++] = *p;

    path[n] = '\0';

    int64_t h =
        DOS64_CALL3(DOS64_SYS_OPEN, path,
                    DOS64_OPEN_READ_WRITE | DOS64_OPEN_SHARE_DENY_NONE | DOS64_OPEN_CREATE | DOS64_OPEN_TRUNCATE, 0);

    if(h < 0) return test_report("COMMIT.EXE", 1);

    // Committed with DOS64_SYS_FLUSH, as INT 21h AH=68h.
    if(test_write(h, "first part") != 10) failed |= 1 << 1;
    if(DOS64_CALL1(DOS64_SYS_FLUSH, h) != 0) failed |= 1 << 2;
    if(!other_open_finds("first part", 10)) failed |= 1 << 3;

    // Committed by closing a duplicate of the handle, as DOS programs did with INT 21h AH=45h and AH=3Eh.
    int64_t copy = DOS64_CALL1(DOS64_SYS_DUPLICATE, h);

    if(test_write(h, ", second") != 8) failed |= 1 << 4;
    if(copy < 0 || DOS64_CALL1(DOS64_SYS_CLOSE, copy) != 0) failed |= 1 << 5;
    if(!other_open_finds("first part, second", 18)) failed |= 1 << 6;

    // Still open: written again, and closed.
    if(test_write(h, ".") != 1) failed |= 1 << 7;
    if(DOS64_CALL1(DOS64_SYS_CLOSE, h) != 0) failed |= 1 << 8;
    if(!other_open_finds("first part, second.", 19)) failed |= 1 << 9;

    if(DOS64_CALL1(DOS64_SYS_DELETE, path) < 0) failed |= 1 << 10;

    return test_report("COMMIT.EXE", failed);
}