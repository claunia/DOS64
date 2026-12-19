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
 * @file append.c
 * @brief APPEND: the directories where programs find the data files that are not where they open them (D179).
 *
 *     APPEND [[drive:]path[;...]] [/X[:ON|:OFF]] [/PATH:ON|/PATH:OFF] [/E]
 *     APPEND ;
 *
 * The kernel keeps the list and opens through it. With /X, searching for files and running programs use it too; with
 * /PATH:OFF, a name given with a drive or a directory does not. With /E the list is each program's APPEND variable,
 * which APPEND sets in the shell's environment, as MS-DOS's set COMMAND.COM's (D224). APPEND alone shows the list.
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>

static void usage(void)
{
    printf("Gives the directories where programs find the data files they open.\n\n"
           "APPEND [[drive:]path[;...]] [/X[:ON | :OFF]] [/PATH:ON | /PATH:OFF] [/E]\n"
           "APPEND ;\n\n"
           "  [drive:]path  A directory to look in, after the one a file is opened in.\n"
           "  /X:ON         Searching for files and running programs look there too.\n"
           "  /X:OFF        Only opening files looks there (the default).\n"
           "  /PATH:ON      Names given with a drive or a directory are looked for there\n"
           "                too\n"
           "                (the default).\n"
           "  /PATH:OFF     Only names without a drive or a directory are.\n"
           "  /E            The list is the APPEND environment variable.\n\n"
           "APPEND ; empties the list. APPEND alone shows it.\n");
}

static int show(unsigned flags)
{
    char list[1024] = "";

    if(flags & DOS64_APPEND_ENVIRONMENT)
    {
        const char *value = getenv("APPEND");

        snprintf(list, sizeof(list), "%s", value ? value : "");
    }
    else
        dos64_get_append(list, sizeof(list));

    if(list[0])
        printf("APPEND=%s\n", list);
    else
        printf("No Append\n");

    return 0;
}

int main(int argc, char **argv)
{
    int64_t got = dos64_get_append(NULL, 0);

    if(got < 0)
    {
        printf("APPEND: the kernel does not keep a list\n");
        return 1;
    }

    unsigned    flags = (unsigned)got;
    const char *list  = NULL;
    bool        given = false;

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(!strcmp(a, "/?"))
        {
            usage();
            return 0;
        }

        if(a[0] == '/')
        {
            if(!dos64_stricmp(a, "/X") || !dos64_stricmp(a, "/X:ON"))
                flags |= DOS64_APPEND_SEARCH;
            else if(!dos64_stricmp(a, "/X:OFF"))
                flags &= ~(unsigned)DOS64_APPEND_SEARCH;
            else if(!dos64_stricmp(a, "/PATH:ON"))
                flags |= DOS64_APPEND_PATH;
            else if(!dos64_stricmp(a, "/PATH:OFF"))
                flags &= ~(unsigned)DOS64_APPEND_PATH;
            else if(!dos64_stricmp(a, "/E"))
                flags |= DOS64_APPEND_ENVIRONMENT;
            else
            {
                printf("Invalid switch - %s\n", a);
                return 1;
            }

            given = true;
            continue;
        }

        if(list)
        {
            printf("Too many parameters - %s\n", a);
            return 1;
        }

        list  = a;
        given = true;
    }

    if(!given) return show(flags);

    // ";" alone empties the list.
    if(list && !strcmp(list, ";")) list = "";

    // With /E the list goes to the shell's APPEND variable, which it sets when APPEND ends; empty, it removes it.
    if(list && (flags & DOS64_APPEND_ENVIRONMENT))
    {
        if(dos64_parent_setenv("APPEND", list) < 0)
        {
            printf("Out of environment space\n");
            return 1;
        }

        list = NULL;
    }

    if(dos64_set_append(list, flags) < 0)
    {
        printf("Invalid parameter\n");
        return 1;
    }

    return 0;
}