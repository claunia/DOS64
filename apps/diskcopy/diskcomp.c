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
 * @file diskcomp.c
 * @brief DISKCOMP: compares two whole diskettes, or diskettes and image files, track by track (D184).
 *
 *     DISKCOMP [first [second]] [/1] [/8] [/A]
 *
 * Each is a diskette drive, "A:", or an image file, DR-DOS DISKCOPY's or the sectors alone. Each one is read whole,
 * so one drive compares with one change of diskette. The volume serial numbers are left out of the comparison, as
 * DISKCOPY gives each copy its own.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>

#include "disk.h"

static struct
{
    disk          first, second;
    bool          one_side, eight;
    disk_contents a, b;
    int           result;  ///< 0 the same, 1 different, 3 when a comparison ended early.
} c;

static void usage(void)
{
    printf("Compares the contents of two diskettes, or of diskettes and image files.\n\n"
           "DISKCOMP [drive1: | file1 [drive2: | file2]] [/1] [/8] [/A]\n\n"
           "  /1  Compares only the first side of the diskettes.\n"
           "  /8  Compares only the first 8 sectors of each track.\n"
           "  /A  Sounds an alarm when a diskette is to be changed.\n");
}

static bool same_shape(const img_geometry *x, const img_geometry *y)
{
    return x->cylinders == y->cylinders && x->heads == y->heads && x->sectors == y->sectors &&
           x->sector_size == y->sector_size;
}

/** Compares every track, saying which differ: false when one does. */
static bool compare(void)
{
    const img_geometry *g        = &c.a.geometry;
    unsigned            sides    = c.one_side ? 1 : g->heads;
    unsigned            sectors  = c.eight && g->sectors > 8 ? 8 : g->sectors;
    size_t              bytes    = (size_t)sectors * g->sector_size;
    bool                same     = true;
    bool                serial_a = c.a.data[38] == 0x29, serial_b = c.b.data[38] == 0x29;

    for(unsigned cylinder = 0; cylinder < g->cylinders; cylinder++)
        for(unsigned head = 0; head < sides; head++)
        {
            const uint8_t *x = disk_track(&c.a, cylinder, head), *y = disk_track(&c.b, cylinder, head);
            bool           differ;

            // Both boot sectors' serial numbers, which DISKCOPY changed, left out.
            if(!cylinder && !head && serial_a && serial_b)
                differ = memcmp(x, y, 39) || memcmp(x + 43, y + 43, bytes - 43);
            else
                differ = memcmp(x, y, bytes) != 0;

            if(differ)
            {
                printf("Compare error on\nside %u, track %u\n", head, cylinder);
                same = false;
            }
        }

    return same;
}

/** One comparison, from asking for the diskettes to the last track: false when it ended early. */
static bool compare_once(void)
{
    bool same_drive = disk_same(&c.first, &c.second);

    if(c.first.drive)
    {
        printf("\nInsert FIRST diskette in drive %c:\n\n", c.first.letter);

        if(c.second.drive && !same_drive) printf("Insert SECOND diskette in drive %c:\n\n", c.second.letter);

        disk_wait_key();
    }
    else if(c.second.drive)
    {
        printf("\nInsert SECOND diskette in drive %c:\n\n", c.second.letter);
        disk_wait_key();
    }

    if(!disk_load(&c.first, &c.a, c.one_side, "Comparing")) return false;

    if(same_drive)
    {
        printf("Insert SECOND diskette in drive %c:\n\n", c.second.letter);
        disk_wait_key();
    }

    // The second disk's shape has been said with the first's.
    if(!disk_load(&c.second, &c.b, c.one_side, NULL)) return false;

    if(!same_shape(&c.a.geometry, &c.b.geometry) || (c.one_side && c.a.geometry.heads != c.b.geometry.heads))
    {
        printf("Drive types or diskette types\nnot compatible\n");
        return false;
    }

    if(compare())
        printf("Compare OK\n");
    else
        c.result = 1;

    if(c.a.read_errors || c.b.read_errors) c.result = 3;

    return true;
}

int main(int argc, char **argv)
{
    const char *names[2];
    int         count = 0;

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(a[0] != '/')
        {
            if(count == 2)
            {
                printf("Too many parameters - %s\n", a);
                return 4;
            }

            names[count++] = a;
            continue;
        }

        char s = (char)toupper((unsigned char)a[1]);

        if(!strcmp(a, "/?"))
        {
            usage();
            return 0;
        }
        else if(s == '1' && !a[2])
            c.one_side = true;
        else if(s == '8' && !a[2])
            c.eight = true;
        else if(s == 'A' && !a[2])
            disk_alarm = true;
        else
        {
            printf("Invalid switch - %s\n", a);
            return 4;
        }
    }

    // A drive left out is the current one.
    if(!(count > 0 ? disk_name(names[0], &c.first) : disk_current(&c.first)) ||
       !(count > 1 ? disk_name(names[1], &c.second) : disk_current(&c.second)))
        return 4;

    bool diskettes = c.first.drive || c.second.drive;

    for(;;)
    {
        if(!compare_once())
        {
            printf("\nCompare process ended\n");
            c.result = 3;
        }

        if(!diskettes || !disk_ask("\nCompare another diskette (Y/N)? ")) break;
    }

    free(c.a.data);
    free(c.b.data);
    return c.result;
}