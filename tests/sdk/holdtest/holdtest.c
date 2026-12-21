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
 * @file holdtest.c
 * @brief HOLDTEST.EXE: holds a file open with a sharing mode and a locked range while a command runs (D264).
 *
 *     HOLDTEST file mode start length [command]
 *
 * Opens the file with DOS64_SYS_OPEN's mode, in hexadecimal as INT 21h AH=3Dh's AL (12 is reading and writing, deny
 * all; 40 reading, deny none), reads its first ten bytes, and locks @p length bytes from @p start unless @p length is
 * 0. Each says what it gave: "HOLDTEST: open 5", "HOLDTEST: read 10", "HOLDTEST: lock 0", or a negated DOS64 error, -32
 * for a sharing violation and -33 for a lock violation. Then, while the file stays open and locked, it runs the
 * command through COMMAND.COM /C, such as another HOLDTEST, a DOS program or PAUSE, while a client of the SMB server
 * tries the file, and closes the file. Exit code 0.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>

int main(int argc, char *argv[])
{
    if(argc < 5)
    {
        puts("HOLDTEST file mode start length [command]");
        return 2;
    }

    int64_t handle = dos64_open(argv[1], (unsigned)strtoul(argv[2], NULL, 16), 0);
    char    data[10];

    printf("HOLDTEST: open %lld\n", (long long)handle);

    if(handle >= 0)
    {
        printf("HOLDTEST: read %lld\n", (long long)dos64_read(handle, data, sizeof(data)));

        uint64_t length = strtoull(argv[4], NULL, 10);

        if(length)
            printf("HOLDTEST: lock %lld\n",
                   (long long)dos64_lock(handle, strtoull(argv[3], NULL, 10), length, DOS64_LOCK_RANGE));
    }

    if(argc > 5)
    {
        char        line[512] = " /C";
        const char *shell     = getenv("COMSPEC");

        for(int i = 5; i < argc; i++)
            if(strlen(line) + strlen(argv[i]) + 2 < sizeof(line))
            {
                strcat(line, " ");
                strcat(line, argv[i]);
            }

        dos64_exec(shell && *shell ? shell : "C:\\COMMAND.COM", line, NULL, 0);
    }

    if(handle >= 0) dos64_close(handle);

    return 0;
}