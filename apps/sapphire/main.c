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
 * @brief SAPPHIRE: the host of Sapphire, DOS64's library for graphical programs (D343, D402, D403).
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
 * A .APP is a PE32+ image of the sapphire subsystem (5341h, D343), which COMMAND.COM does not run. SAPPHIRE maps it
 * into its own address space with DOS64_SYS_LOAD_MODULE (D403), starts a C11 thread at its entry point, and runs
 * the host's message loop until the program ends.
 */

#include <stdio.h>
#include <string.h>

#include <dos64.h>

#include "sap_draw.h"

#include "app.h"

#define DEFAULT_APP "C:\\DOS64\\MAXVIEW.APP"

static void usage(void)
{
    printf("Starts SAPPHIRE, the host of Sapphire, DOS64's library for graphical programs.\n\n"
           "SAPPHIRE [program.APP]\n\n"
           "Started alone, SAPPHIRE runs MAXVIEW, the Desktop. Started with a program, it runs that program.\n"
           "Sapphire's programs are .APP files and its accessories .ACC files, which COMMAND.COM does not run:\n"
           "they are started from MAXVIEW or with SAPPHIRE NAME.APP.\n");
}

/** Sets up the display and maps it; gives the pixel format. False when no graphics mode is there. */
static bool screen_open(void **pixels, int *width, int *height, int *pitch, sap_pixel_format *format,
                        dos64_video_state *saved)
{
    dos64_video_map map;

    dos64_video_save_restore(saved, 1);

    /* The display itself, 32 bits a pixel, is best: the components draw in RGBA. */
    if(dos64_video_set_mode(DOS64_VIDEO_NATIVE, 0) >= 0 && dos64_video_map_screen(&map) >= 0 &&
       map.bits_per_pixel == 32)
    {
        *pixels = map.address;
        *width  = map.width;
        *height = map.height;
        *pitch  = (int)map.pitch;
        *format = SAP_PIXEL_RGBA;
        return true;
    }

    /* Fall back to VESA 640x480 in 256 colours, which the components draw indexed. */
    if(dos64_video_set_mode(DOS64_VIDEO_VESA_640X480, 0) >= 0 && dos64_video_map_screen(&map) >= 0 &&
       map.bits_per_pixel == 8)
    {
        *pixels = map.address;
        *width  = map.width;
        *height = map.height;
        *pitch  = (int)map.pitch;
        *format = SAP_PIXEL_INDEXED;
        return true;
    }

    dos64_video_save_restore(saved, 0);
    return false;
}

int main(int argc, char **argv)
{
    const char *app_path = DEFAULT_APP;

    for(int i = 1; i < argc; i++)
    {
        if(!strcmp(argv[i], "/?"))
        {
            usage();
            return 0;
        }

        app_path = argv[i];
    }

    void             *pixels;
    int              width, height, pitch;
    sap_pixel_format format;
    dos64_video_state saved;

    if(!screen_open(&pixels, &width, &height, &pitch, &format, &saved))
    {
        fprintf(stderr, "SAPPHIRE: no graphics mode is available.\n");
        return 1;
    }

    int result = app_run(app_path, pixels, width, height, pitch, format);

    dos64_video_save_restore(&saved, 0);

    if(result < 0)
    {
        fprintf(stderr, "SAPPHIRE: cannot run %s (error %d).\n", app_path, result);
        return 1;
    }

    return result;
}
