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
 * @file sharetest.c
 * @brief SHARETEST.EXE: checks that an open file cannot be deleted or renamed (D261).
 *
 *     SHARETEST file
 *
 * Creates the file and, while it is open, deletes it and renames it, both of which must fail with
 * DOS64_E_SHARING_VIOLATION; it then closes it, and renames and deletes it, which must work. Ends with "SHARETEST:
 * passed", exit code 0, or "SHARETEST: FAILED", exit code 1.
 */

#include <stdio.h>
#include <string.h>

#include <dos64/dos64.h>

static int failures;

/** Says what @p what gave, and counts it as a failure unless it is @p expected. */
static void check(const char *what, int64_t result, int64_t expected)
{
    printf("SHARETEST: %s: %lld%s\n", what, (long long)result, result == expected ? "" : " (wrong)");

    if(result != expected) failures++;
}

int main(int argc, char *argv[])
{
    char moved[512];

    if(argc != 2 || strlen(argv[1]) > sizeof(moved) - 5)
    {
        puts("SHARETEST file");
        return 2;
    }

    snprintf(moved, sizeof(moved), "%s.MOV", argv[1]);

    int64_t handle = dos64_open(argv[1], DOS64_OPEN_READ_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_TRUNCATE, 0);

    if(handle < 0)
    {
        printf("SHARETEST: cannot create %s: %lld\n", argv[1], (long long)handle);
        return 1;
    }

    check("write", dos64_write(handle, "kept", 4), 4);
    check("delete while open", dos64_delete(argv[1]), -DOS64_E_SHARING_VIOLATION);
    check("rename while open", dos64_rename(argv[1], moved), -DOS64_E_SHARING_VIOLATION);
    check("close", dos64_close(handle), 0);
    check("rename once closed", dos64_rename(argv[1], moved), 0);
    check("delete once closed", dos64_delete(moved), 1);

    puts(failures ? "SHARETEST: FAILED" : "SHARETEST: passed");
    return failures ? 1 : 0;
}