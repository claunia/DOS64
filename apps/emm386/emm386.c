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
 * @file emm386.c
 * @brief EMM386: turns expanded memory, VCPI and upper memory blocks on or off for DOS programs.
 *
 * DOS programs run in the VDM, whose EMS and UMBs are DOSBox's (D103). EMM386 sets [dos] ems and umb in VDM.INI,
 * which the next DOS program started gets, and shows them. It takes MS-DOS's EMM386.EXE command form (ON, OFF,
 * AUTO, W=) and its device form: NOEMS and RAM give upper memory, NOVCPI leaves VCPI out, and the options that place
 * the page frame or choose memory ranges are accepted, as the VDM lays its memory out itself. EMM386 may also be
 * named by DEVICE= in CONFIG.SYS, which runs it as INSTALL= would.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <vdmini/vdmini.h>

static void usage(void)
{
    printf("Turns expanded memory (EMS), VCPI and upper memory on or off for DOS\n"
           "programs, or shows whether they are.\n\n"
           "EMM386 [ON | OFF | AUTO] [W=ON | W=OFF]\n"
           "EMM386 [memory] [NOEMS] [NOVCPI] [RAM[=range]] [option=value...]\n\n"
           "  ON | AUTO  Turns EMS and VCPI on.\n"
           "  OFF        Turns EMS and upper memory off.\n"
           "  W=ON|OFF   Weitek coprocessor support: there is no Weitek coprocessor.\n"
           "  NOEMS      Upper memory without EMS.\n"
           "  NOVCPI     EMS without VCPI.\n"
           "  RAM        Upper memory as well as EMS.\n"
           "  memory     How much EMS, in KB, and MS-DOS's other options (MIN=, FRAME=,\n"
           "             Mx, /Pmmmm, Pn=, X=, I=, B=, L=, A=, H=, D=, ROM=, WIN=, HIGHSCAN,\n"
           "             NOHI, NOMOVEXBDA, ALTBOOT, VERBOSE) are accepted: the VDM lays\n"
           "             its memory out itself. Any of them turns EMS on.\n\n"
           "Without a parameter, EMM386 shows the state. Settings are kept in\n"
           "\\DOS64\\VDM\\VDM.INI and apply to the DOS programs started from then on.\n"
           "EMM386 can also be loaded with DEVICE= in CONFIG.SYS.\n");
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

    switch(vdmini_emm386(arguments, &changes, bad, sizeof(bad)))
    {
        case VDMINI_HELP:
            usage();
            return 0;
        case VDMINI_BAD:
            fprintf(stderr, "EMM386: invalid parameter: %s\n", bad);
            return 1;
        case VDMINI_RUN:
            break;
    }

    vdmini_state state;

    vdmini_path(argc ? argv[0] : NULL, getenv("COMSPEC"), path, sizeof(path));

    if(vdmini_update(path, &changes, &state) != VDMINI_FILE_OK)
    {
        fprintf(stderr, "EMM386: cannot change %s\n", path);
        return 1;
    }

    if(changes.weitek) printf("There is no Weitek coprocessor: W=ON is ignored.\n\n");

    printf("EMM386: expanded and upper memory for DOS programs, through DOS64's VDM\n\n");
    printf(state.ems || state.umb ? "EMM386 is active.\n\n" : "EMM386 is turned off.\n\n");

    if(state.ems)
        printf("  Expanded memory (EMS)      on, LIM EMS 4.0, page frame at segment E000h\n");
    else
        printf("  Expanded memory (EMS)      off\n");

    if(!state.ems || !state.vcpi)
        printf("  VCPI                       off\n");
    else if(state.dpmi_host)
        printf("  VCPI                       on, for programs run with the DPMI host off\n");
    else
        printf("  VCPI                       on\n");

    printf("  Upper memory blocks (UMB)  %s\n", state.umb ? "on" : "off");
    return 0;
}