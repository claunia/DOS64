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
 * @file nlsfunc.c
 * @brief NLSFUNC: lets programs and CHCP change the code page and the country.
 *
 * NLSFUNC [[drive:][path]filename]
 *
 * On MS-DOS, NLSFUNC stayed resident to read code page dependent country information from COUNTRY.SYS when the code
 * page changed. DOS64's kernel reads the file itself (D048), so NLSFUNC only tells it that it may, and which country
 * file to read, then ends: by default the file COUNTRY= named, or \DOS64\COUNTRY.SYS.
 */

#include <stdio.h>
#include <string.h>

#include <dos64/dos64.h>

int main(int argc, char **argv)
{
    const char *file = "";

    for(int i = 1; i < argc; i++)
    {
        if(!strcmp(argv[i], "/?"))
        {
            printf("Lets programs change the code page and the country while DOS64 runs.\n\n"
                   "NLSFUNC [[drive:][path]filename]\n\n"
                   "  [drive:][path]filename  The country file to read them from, in place of\n"
                   "                          the one CONFIG.SYS names or \\DOS64\\COUNTRY.SYS.\n");
            return 0;
        }

        if(argv[i][0] == '/' || file[0])
        {
            printf("Invalid parameter - %s\n", argv[i]);
            return 1;
        }

        file = argv[i];
    }

    int64_t status = dos64_syscall(DOS64_SYS_NLS_INSTALL, (uint64_t)file, 0, 0, 0, 0, 0);

    if(status == 1)
    {
        printf("NLSFUNC already installed\n");
        return 1;
    }

    if(status == -DOS64_E_FILE_NOT_FOUND || status == -DOS64_E_PATH_NOT_FOUND)
    {
        printf("File not found - %s\n", file[0] ? file : "COUNTRY.SYS");
        return 2;
    }

    if(status < 0)
    {
        printf("Invalid country information file - %s\n", file[0] ? file : "COUNTRY.SYS");
        return 2;
    }

    return 0;
}