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
 * @file join.c
 * @brief JOIN: makes a drive a directory of another drive, ends that, or lists the drives joined (D178).
 *
 *     JOIN [drive1: [drive2:]path]
 *     JOIN drive1: /D
 *
 * The kernel keeps the joins: while a drive is joined, its root is the directory, which every program and the shell
 * see, and its own letter is no drive. The directory must be empty, and is made when it is not there.
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include <dos64.h>
#include <shell/listing.h>

static void usage(void)
{
    printf("Makes a drive a directory of another drive.\n\n"
           "JOIN [drive1: [drive2:]path]\n"
           "JOIN drive1: /D\n\n"
           "  drive1:        The drive that becomes the directory.\n"
           "  [drive2:]path  The directory, empty, that it becomes; it is made when it is\n"
           "                 not there.\n"
           "  /D             Ends the drive's join.\n\n"
           "JOIN alone lists the drives joined.\n");
}

/** True for "X:" alone; @p drive gets 1 for A:. */
static bool drive_letter(const char *text, int *drive)
{
    if(!isalpha((unsigned char)text[0]) || text[1] != ':' || text[2]) return false;

    *drive = toupper((unsigned char)text[0]) - 'A' + 1;
    return true;
}

/** Lists the drives joined as "D: => C:\MNT". */
static int list(void)
{
    char path[1024], shown[1040];

    // Each name the code page does not spell by its alias, as DIR lists it.
    for(int drive = 1; drive <= 26; drive++)
        if(dos64_join_path(drive, path, sizeof(path)) >= 0)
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

    // JOIN drive1: /D, or JOIN drive1: [drive2:]path.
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
        if(dos64_unjoin(drive) < 0)
        {
            printf("Invalid parameter - %s\n", names[0]);
            return 1;
        }

        return 0;
    }

    // A directory that is not there is made, as MS-DOS's JOIN did; one that is there must be empty.
    int64_t status = dos64_join(drive, names[1]);

    if(status == -DOS64_E_PATH_NOT_FOUND && dos64_mkdir(names[1]) >= 0)
    {
        status = dos64_join(drive, names[1]);

        // Nothing is left behind when the join fails all the same.
        if(status < 0) dos64_rmdir(names[1]);
    }

    if(status == -DOS64_E_ACCESS_DENIED)
    {
        printf("Directory not empty - %s\n", names[1]);
        return 1;
    }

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
        // A drive that cannot be joined (current, SUBST, joined, assigned), or a directory on one, or a root.
        printf("Invalid parameter - %s\n", names[0]);
        return 1;
    }

    return 0;
}