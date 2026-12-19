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
 * @file apptest.c
 * @brief APPTEST.EXE: finds, opens or runs a file by its name, as APPEND's directories reach them (D179).
 *
 *     APPTEST FIND name    finds the first file matching the name and says its name
 *     APPTEST OPEN name    opens the file and shows its first line
 *     APPTEST RUN name     runs the program with no arguments and says its exit code
 *
 * Each ends with "APPTEST: passed" or "APPTEST: FAILED", and exit code 0 or 1.
 */

#include <dos64/dos64.h>
#include <stdio.h>

int main(int argc, char **argv)
{
    int64_t result = -1;

    if(argc == 3 && !dos64_stricmp(argv[1], "FIND"))
    {
        dos64_find_data data;
        int64_t         search = dos64_find_first(argv[2], 0, &data);

        if(search >= 0)
        {
            printf("Found %s\n", data.name);
            dos64_find_close(search);
        }

        result = search;
    }
    else if(argc == 3 && !dos64_stricmp(argv[1], "OPEN"))
    {
        char  line[256] = "";
        FILE *file      = fopen(argv[2], "r");

        if(file)
        {
            if(fgets(line, sizeof(line), file)) printf("%s", line);

            fclose(file);
            result = 0;
        }
    }
    else if(argc == 3 && !dos64_stricmp(argv[1], "RUN"))
    {
        result = dos64_exec(argv[2], "", NULL, 0);

        if(result >= 0) printf("Exit code %lld\n", (long long)result);
    }
    else
    {
        printf("APPTEST FIND name | OPEN name | RUN name\n");
        return 1;
    }

    printf("APPTEST: %s\n", result >= 0 ? "passed" : "FAILED");
    return result >= 0 ? 0 : 1;
}