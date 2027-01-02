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
 * @file xdf.c
 * @brief XDF: turns on the floppy drives' view of IBM's eXtended Density Format disks, and with /U off.
 *
 *     XDF [/U]
 *
 * PC-DOS 7's XDF.COM stayed resident to read XDF disks through INT 13h; DOS64's floppy controller driver reads them
 * itself (D228), so XDF only turns that on and off. XDF disks are those of 1.52 MB on 5.25" high density disks, of
 * 1.86 MB on 3.5" ones and of 3.68 MB on 3.5" extra-high density ones, in the floppy controller's drives: USB floppy
 * drives cannot read them.
 */

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include <dos64.h>

static void usage(void)
{
    printf("Lets programs use the files of eXtended Density Format (XDF) diskettes.\n\n"
           "XDF [/U]\n\n"
           "  /U   Turns XDF support off again.\n\n"
           "XDF diskettes hold 1.86 MB on 3.5\" high density diskettes, 3.68 MB on 3.5\"\n"
           "extra-high density ones and 1.52 MB on 5.25\" ones, in the floppy\n"
           "controller's drives.\n");
}

int main(int argc, char **argv)
{
    int unload = 0;

    for(int i = 1; i < argc; i++)
    {
        if(!strcmp(argv[i], "/?"))
        {
            usage();
            return 0;
        }

        if((argv[i][0] == '/' || argv[i][0] == '-') && toupper((unsigned char)argv[i][1]) == 'U' && !argv[i][2])
            unload = 1;
        else
        {
            printf("Error: Invalid command line switch.\n");
            return 1;
        }
    }

    int64_t was = dos64_xdf(-1);

    if(was < 0)
    {
        printf("Error: XDF support is not available.\n");
        return 1;
    }

    if(unload)
    {
        if(!was)
        {
            printf("Cannot unload; XDF not previously loaded.\n");
            return 1;
        }

        dos64_xdf(0);
        printf("XDF unloaded.\n");
        return 0;
    }

    if(was)
    {
        printf("XDF already loaded -- to unload, type \"XDF /U\"\n");
        return 1;
    }

    dos64_xdf(1);
    printf("XDF support loaded.\n");
    return 0;
}