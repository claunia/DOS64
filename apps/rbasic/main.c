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
 * @file main.c
 * @brief RBASIC.EXE's entry: QBasic's command line, and the IDE (D318, D328, D330).
 *
 * RBASIC starts its IDE, with the program it is given; with /RUN it runs it at once and comes back to the IDE when it
 * ends, as QBasic does, unless it ends with SYSTEM. /EDITOR runs DOS64's EDIT, which is its own program (D017).
 */

#include <dos64.h>
#include <stdio.h>
#include <string.h>

#include "ide/ide.h"

/** What the command line asked for. */
typedef struct
{
    const char *file;
    bool        run;     ///< /RUN
    bool        editor;  ///< /EDITOR, /ED
    bool        mbf;     ///< /MBF: MKS$, CVS and their kin in Microsoft's binary format, for the runtime.
    bool        mono;    ///< /B
    bool        most;    ///< /H
    bool        nohi;    ///< /NOHI
} options;

static void usage(void)
{
    printf("Starts Claunia's Rapid BASIC, which runs and compiles QBasic programs.\n\n"
           "RBASIC [/B] [/EDITOR] [/G] [/H] [/MBF] [/NOHI] [[/RUN] [drive:][path]filename]\n\n"
           "  /B        Uses a monochrome screen.\n"
           "  /EDITOR   Starts EDIT, the DOS64 Editor, instead. /ED is the same.\n"
           "  /G        Accepted, for CGA screens; it changes nothing.\n"
           "  /H        Shows the most lines the screen can.\n"
           "  /MBF      Makes MKS$, MKD$, CVS and CVD use Microsoft's binary format.\n"
           "  /NOHI     For screens without high intensity.\n"
           "  /RUN      Runs the program at once.\n"
           "  filename  The program, .BAS when it has no extension.\n");
}

/** /EDITOR: DOS64's EDIT, which is its own program (D017), beside RBASIC. */
static int run_editor(const char *self, const char *file)
{
    char path[512];

    snprintf(path, sizeof(path), "%s", self);

    char *slash = strrchr(path, '\\');

    snprintf(slash ? slash + 1 : path, sizeof(path) - (size_t)(slash ? slash + 1 - path : 0), "EDIT.EXE");

    int64_t r = dos64_exec(path, file ? file : "", NULL, 0);

    if(r < 0)
    {
        printf("EDIT cannot be run.\n");
        return 1;
    }

    return (int)(r & 0xFF);
}

int main(int argc, char *argv[], char *envp[])
{
    options o = {0};

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(a[0] != '/')
        {
            if(o.file)
            {
                printf("Too many parameters - %s\n", a);
                return 1;
            }

            o.file = a;
            continue;
        }

        if(!strcmp(a, "/?"))
        {
            usage();
            return 0;
        }

        if(!dos64_stricmp(a, "/RUN"))
            o.run = true;
        else if(!dos64_stricmp(a, "/EDITOR") || !dos64_stricmp(a, "/ED"))
            o.editor = true;
        else if(!dos64_stricmp(a, "/MBF"))
            o.mbf = true;
        else if(!dos64_stricmp(a, "/B"))
            o.mono = true;
        else if(!dos64_stricmp(a, "/H"))
            o.most = true;
        else if(!dos64_stricmp(a, "/NOHI"))
            o.nohi = true;
        else if(dos64_stricmp(a, "/G"))
        {
            printf("Invalid switch - %s\n", a);
            return 1;
        }
    }

    if(o.editor) return run_editor(argc ? argv[0] : "", o.file);

    ide_args args = {
        .file    = o.file,
        .run     = o.run && o.file,
        .mono    = o.mono,
        .most    = o.most,
        .nohi    = o.nohi,
        .mbf     = o.mbf,
        .program = argc ? argv[0] : NULL,
        .envp    = envp,
    };

    return ide_main(&args);
}