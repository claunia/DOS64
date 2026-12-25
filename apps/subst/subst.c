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
 * @file subst.c
 * @brief SUBST: makes a directory a drive of its own, ends such a drive, or lists them.
 *
 * The kernel keeps the SUBST drives (D044): every program and the shell see the drive, and paths on it resolve to the
 * directory it stands for, which TRUENAME shows.
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include <dos64.h>
#include <shell/listing.h>

static void usage(void)
{
    printf("Associates a path with a drive letter.\n\n"
           "SUBST [drive1: [drive2:]path]\n"
           "SUBST drive1: /D\n\n"
           "  drive1:        Specifies a virtual drive to which you want to assign a path.\n"
           "  [drive2:]path  Specifies a physical drive and path you want to assign to\n"
           "                 a virtual drive.\n"
           "  /D             Deletes a substituted (virtual) drive.\n\n"
           "Type SUBST with no parameters to display a list of current virtual drives.\n");
}

/** True for "X:" alone; @p drive gets 1 for A:. */
static bool drive_letter(const char *text, int *drive)
{
    if(!isalpha((unsigned char)text[0]) || text[1] != ':' || text[2]) return false;

    *drive = toupper((unsigned char)text[0]) - 'A' + 1;
    return true;
}

/** Lists the SUBST drives as "X: => C:\DIR". */
static int list(void)
{
    char path[1024], shown[1040];

    // Each name the code page does not spell by its alias, as DIR lists it.
    for(int drive = 1; drive <= 26; drive++)
        if(dos64_subst_path(drive, path, sizeof(path)) >= 0)
            printf("%c: => %s\n", 'A' + drive - 1, shell_list_path(path, shown, sizeof(shown)));

    return 0;
}

int main(int argc, char **argv)
{
    const char *names[3];
    int         count  = 0;
    bool        remove = false;

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(a[0] == '/')
        {
            if(!strcmp(a, "/?"))
            {
                usage();
                return 0;
            }

            if(toupper((unsigned char)a[1]) == 'D' && !a[2])
            {
                remove = true;
                continue;
            }

            printf("Invalid switch - %s\n", a);
            return 1;
        }

        if(count == 2)
        {
            printf("Too many parameters - %s\n", a);
            return 1;
        }

        names[count++] = a;
    }

    if(!count && !remove) return list();

    int drive;

    // SUBST drive1: /D, or SUBST drive1: [drive2:]path.
    if((remove && count != 1) || (!remove && count != 2))
    {
        printf("Incorrect number of parameters\n");
        return 1;
    }

    if(!drive_letter(names[0], &drive))
    {
        printf("Invalid parameter - %s\n", names[0]);
        return 1;
    }

    if(remove)
    {
        if(dos64_unsubst(drive) < 0)
        {
            printf("Invalid parameter - %s\n", names[0]);
            return 1;
        }

        return 0;
    }

    int64_t status = dos64_subst(drive, names[1]);

    if(status == -DOS64_E_PATH_NOT_FOUND)
    {
        printf("Path not found - %s\n", names[1]);
        return 1;
    }

    if(status == -DOS64_E_NOT_READY)
    {
        printf("Drive not ready - %s\n", names[1]);
        return 1;
    }

    if(status < 0)
    {
        // The letter is past LASTDRIVE, or in use already.
        printf("Invalid parameter - %s\n", names[0]);
        return 1;
    }

    return 0;
}