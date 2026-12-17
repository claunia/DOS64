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
 * @file dpms.c
 * @brief DPMS: turns DOS64's native DPMI host on or off for DOS programs.
 *
 * DR-DOS's DPMS gave drivers and programs protected mode services; DOS64's gives DPMI programs its native DPMI host
 * (D099), which [dpmi] host in VDM.INI turns on or off for the next DOS program started. With the host off, DPMI
 * programs enter protected mode their own way in the VDM's emulated CPU, which runs those that need real mode or
 * VCPI. DPMS may also be named by DEVICE= in CONFIG.SYS, which runs it as INSTALL= would.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <vdmini/vdmini.h>

static void usage(void)
{
    printf("Turns DOS64's native DPMI host on or off for DOS programs.\n\n"
           "DPMS [ON | OFF]\n\n"
           "  ON   DPMI programs, such as those of DOS/4GW, DJGPP or DOS/32A, run\n"
           "       natively, on the DPMI 1.0 host. This is what DPMS does by itself.\n"
           "  OFF  They run fully emulated, as do programs that need real mode or\n"
           "       VCPI: slower, but the way they would on a plain PC.\n\n"
           "The setting is kept in \\DOS64\\VDM\\VDM.INI and applies to the DOS programs\n"
           "started from then on; a program's own settings can say otherwise. DPMS can\n"
           "also be loaded with DEVICE= in CONFIG.SYS.\n");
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

    switch(vdmini_dpms(arguments, &changes, bad, sizeof(bad)))
    {
        case VDMINI_HELP:
            usage();
            return 0;
        case VDMINI_BAD:
            fprintf(stderr, "DPMS: invalid parameter: %s\n", bad);
            return 1;
        case VDMINI_RUN:
            break;
    }

    vdmini_state state;

    vdmini_path(argc ? argv[0] : NULL, getenv("COMSPEC"), path, sizeof(path));

    if(vdmini_update(path, &changes, &state) != VDMINI_FILE_OK)
    {
        fprintf(stderr, "DPMS: cannot change %s\n", path);
        return 1;
    }

    printf("DPMS: DOS Protected Mode Services, through DOS64's VDM\n");

    if(state.dpmi_host)
        printf("The native DPMI host is on: DPMI programs run natively, with DPMI 1.0.\n");
    else
        printf("The native DPMI host is off: DPMI programs run fully emulated.\n");

    return 0;
}