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
 * @file himem.c
 * @brief HIMEM: turns XMS memory and the High Memory Area on or off for DOS programs.
 *
 * DOS programs run in the VDM, whose XMS driver is DOSBox's (D103); HIMEM sets [dos] xms in VDM.INI, which the next
 * DOS program started gets. MS-DOS's HIMEM.SYS switches are accepted, as DOS64 handles the hardware they concern.
 * HIMEM may also be named by DEVICE= in CONFIG.SYS, which runs it as INSTALL= would.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <vdmini/vdmini.h>

static void usage(void)
{
    printf("Turns XMS memory and the High Memory Area on or off for DOS programs.\n\n"
           "HIMEM [/OFF] [/switch...]\n\n"
           "  /OFF     Turns them off. Without it, HIMEM turns them on.\n"
           "  /switch  MS-DOS's HIMEM.SYS switches, /A20CONTROL, /CPUCLOCK, /EISA,\n"
           "           /HMAMIN, /INT15, /MACHINE, /NUMHANDLES, /SHADOWRAM, /TESTMEM and\n"
           "           /VERBOSE, are accepted: DOS64 handles what they are about.\n\n"
           "The setting is kept in \\DOS64\\VDM\\VDM.INI and applies to the DOS programs\n"
           "started from then on. HIMEM can also be loaded with DEVICE= in CONFIG.SYS.\n");
}

int main(int argc, char **argv)
{
    char arguments[512] = "", bad[64], path[260];

    for(int i = 1; i < argc; i++)
    {
        strncat(arguments, " ", sizeof(arguments) - strlen(arguments) - 1);
        strncat(arguments, argv[i], sizeof(arguments) - strlen(arguments) - 1);
    }

    vdmini_changes changes;

    switch(vdmini_himem(arguments, &changes, bad, sizeof(bad)))
    {
        case VDMINI_HELP:
            usage();
            return 0;
        case VDMINI_BAD:
            fprintf(stderr, "HIMEM: unrecognized switch: %s\n", bad);
            return 1;
        case VDMINI_RUN:
            break;
    }

    vdmini_state state;

    vdmini_path(argc ? argv[0] : NULL, getenv("COMSPEC"), path, sizeof(path));

    if(vdmini_update(path, &changes, &state) != VDMINI_FILE_OK)
    {
        fprintf(stderr, "HIMEM: cannot change %s\n", path);
        return 1;
    }

    printf("HIMEM: XMS for DOS programs, through DOS64's VDM\n");

    if(state.xms)
        printf("XMS is on: DOS programs get XMS 3.0 memory and the 64 KB High Memory Area.\n");
    else
        printf("XMS is off: DOS programs get no XMS memory and no High Memory Area.\n");

    return 0;
}