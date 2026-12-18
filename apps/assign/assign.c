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
 * @file assign.c
 * @brief ASSIGN: sends one drive's requests to another drive, ends that, or lists the drives assigned (D177).
 *
 *     ASSIGN [x[:]=y[:] [...]]
 *     ASSIGN /STATUS
 *
 * The kernel keeps the assignments, so every program, the shell and the VDM's DOS programs see them. ASSIGN alone ends
 * every one. As MS-DOS's ASSIGN, it does not reach the disk IOCTLs, so FORMAT, DISKCOPY and the like still work on the
 * drive named.
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include <dos64/dos64.h>

static void usage(void)
{
    printf("Sends the requests for one drive to another drive.\n\n"
           "ASSIGN [x[:]=y[:] [...]]\n"
           "ASSIGN /STATUS\n\n"
           "  x        The drive whose requests are sent on.\n"
           "  y        The drive they go to.\n"
           "  /STATUS  Lists the drives assigned.\n\n"
           "ASSIGN alone ends every assignment.\n");
}

static int status(void)
{
    for(int drive = 1; drive <= 26; drive++)
    {
        int64_t to = dos64_assigned(drive);

        if(to > 0) printf("Original %c: set to %c:\n", 'A' + drive - 1, (int)('A' + to - 1));
    }

    return 0;
}

/** Reads a drive, "C" or "C:", at @p *p, moving past it: 1 for A:, or 0 when there is none. */
static int drive_at(const char **p)
{
    while(**p == ' ' || **p == '\t') (*p)++;

    if(!isalpha((unsigned char)**p)) return 0;

    int drive = toupper((unsigned char)**p) - 'A' + 1;

    (*p)++;

    if(**p == ':') (*p)++;

    return drive;
}

int main(int argc, char **argv)
{
    char line[512] = "";

    // The pairs may be written apart, as "A = C", so the arguments are read as one line.
    for(int i = 1; i < argc; i++)
    {
        if(!strcmp(argv[i], "/?"))
        {
            usage();
            return 0;
        }

        if(!dos64_stricmp(argv[i], "/STATUS") || !dos64_stricmp(argv[i], "/STA")) return status();

        if(argv[i][0] == '/')
        {
            printf("Invalid switch - %s\n", argv[i]);
            return 1;
        }

        strncat(line, " ", sizeof(line) - strlen(line) - 1);
        strncat(line, argv[i], sizeof(line) - strlen(line) - 1);
    }

    const char *p = line;

    while(*p == ' ' || *p == '\t') p++;

    // Alone, it ends every assignment.
    if(!*p)
    {
        for(int drive = 1; drive <= 26; drive++)
            if(dos64_assigned(drive) > 0) dos64_assign(drive, 0);

        return 0;
    }

    while(*p)
    {
        int from = drive_at(&p);

        while(*p == ' ' || *p == '\t') p++;

        if(!from || *p != '=')
        {
            printf("Invalid parameter - %s\n", line + 1);
            return 1;
        }

        p++;

        int to = drive_at(&p);

        if(!to)
        {
            printf("Invalid parameter - %s\n", line + 1);
            return 1;
        }

        // A drive assigned already is assigned again.
        if(dos64_assigned(from) > 0) dos64_assign(from, 0);

        if(dos64_assign(from, to) < 0)
        {
            printf("Invalid drive specification\n");
            return 1;
        }

        while(*p == ' ' || *p == '\t') p++;
    }

    return 0;
}