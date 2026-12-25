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
 * @brief SAPPHIRE: the host of Sapphire, DOS64's library for graphical programs (D343, D402).
 *
 * SAPPHIRE.EXE holds Sapphire's components (drawing, windows and events, controls and resources, from lib/sapphire)
 * and runs the programs, which reach them through Sapphire's bindings (sdk/sapphire) over in-process pipes (D253).
 * Started alone, it runs MAXVIEW, as GEM.EXE ran its Desktop; started with a program, `SAPPHIRE NAME.APP`, it runs
 * that program.
 *
 * The host links the components, never the bindings: the bindings are what programs link, and they define the same
 * public symbols (sap_draw_*, sap_window_*), marshaling calls over the pipe instead of drawing directly. The two
 * are in separate binaries that communicate through the protocol of sdk/sapphire/sap_protocol.h.
 *
 * .APP loading (PE subsystem 5341h, D343) is a separate milestone task; for now the host loop is driven by the
 * integration test in tests/unit/sapphire/.
 */

#include <stdio.h>
#include <string.h>

#include <dos64.h>

static void usage(void)
{
    printf("Starts SAPPHIRE, the host of Sapphire, DOS64's library for graphical programs.\n\n"
           "SAPPHIRE [program.APP]\n\n"
           "Started alone, SAPPHIRE runs MAXVIEW, the Desktop. Started with a program, it runs that program.\n"
           "Sapphire's programs are .APP files and its accessories .ACC files, which COMMAND.COM does not run:\n"
           "they are started from MAXVIEW or with SAPPHIRE NAME.APP.\n");
}

int main(int argc, char **argv)
{
    for(int i = 1; i < argc; i++)
        if(!strcmp(argv[i], "/?"))
        {
            usage();
            return 0;
        }

    /* TODO(D343): set up the display, load .APP files as coroutines (D084 threads), run the host message loop.
     * The components are in lib/sapphire; the host dispatches protocol messages from sdk/sapphire/sap_protocol.h
     * to them. Programs link the bindings (sdk/sapphire), never the components. */
    printf("SAPPHIRE: not yet implemented (.APP loading is a separate task, D343).\n");
    return 1;
}
