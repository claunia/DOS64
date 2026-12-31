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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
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
 * and runs the programs, which reach them through the sap_host_api function table (D343). Started alone, it runs
 * MAXVIEW, as GEM.EXE ran its Desktop; started with a program, `SAPPHIRE NAME.APP`, it runs that program besides
 * MAXVIEW, the desktop always loaded under it.
 *
 * A .APP is a PE32+ image of the sapphire subsystem (5341h, D343), which COMMAND.COM does not run. SAPPHIRE maps it
 * into its own address space with DOS64_SYS_LOAD_MODULE (D403), fills the sap_host_api table with the host's
 * functions, and starts a coroutine at the entry point (D253). One address space, no pipes.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#include <sapphire/sapphire.h>

#include "host.h"
#include "accessories.h"
#include "input.h"

#define DEFAULT_SAPPHIRE_DIR "C:\\DOS64\\SAPPHIRE"

static void usage(void)
{
    printf("Starts SAPPHIRE, the host of Sapphire, DOS64's library for graphical programs.\n\n"
           "SAPPHIRE [program.APP]\n\n"
           "Started alone, SAPPHIRE runs MAXVIEW, the Desktop. Started with a program, it runs that program\n"
           "besides MAXVIEW, which is always loaded as the desktop under it.\n"
           "Sapphire's programs are .APP files and its accessories .ACC files, which COMMAND.COM does not run:\n"
           "they are started from MAXVIEW or with SAPPHIRE NAME.APP.\n");
}

/** Reads SAPPHIRE.INI and returns the directory Sapphire's programs are in, into @p dir of @p size, and the scale
 *  into @p scale. The `Directory` key names the directory (default C:\\DOS64\\SAPPHIRE); the `Scale` key the display
 *  pixels per Sapphire pixel (0, the default, chooses it from the display's size and EDID, D269). */
static void sapphire_settings(char *dir, size_t size, int *scale)
{
    snprintf(dir, size, "%s", DEFAULT_SAPPHIRE_DIR);
    *scale = 0;

    FILE *f = fopen(SAPPHIRE_INI, "rb");

    if(!f) return;

    char line[512];

    while(fgets(line, sizeof(line), f))
    {
        /* Strips the line ending and leading spaces. */
        char *p = line;

        while(*p == ' ' || *p == '\t') p++;

        size_t len = strlen(p);

        while(len && (p[len - 1] == '\r' || p[len - 1] == '\n' || p[len - 1] == ' ' || p[len - 1] == '\t'))
            p[--len] = 0;

        /* Skips comments and empty lines. */
        if(!*p || *p == ';' || *p == '#') continue;

        /* Looks for Directory=... */
        if(strncmp(p, "Directory=", 10) == 0 || strncmp(p, "directory=", 10) == 0)
        {
            const char *value = p + 10;

            while(*value == ' ' || *value == '\t') value++;

            if(*value) snprintf(dir, size, "%s", value);
        }
        /* Looks for Scale=... */
        else if(strncmp(p, "Scale=", 6) == 0 || strncmp(p, "scale=", 6) == 0)
        {
            const char *value = p + 6;

            while(*value == ' ' || *value == '\t') value++;

            if(*value) *scale = atoi(value);
        }
    }

    fclose(f);
}

/** Chooses the scale: display pixels per Sapphire pixel (D269). A `Scale` key in SAPPHIRE.INI overrides; otherwise
 *  the display's physical size from EDID gives the dots per inch, and the scale brings them near 96; without EDID,
 *  the scale gives at least 640 Sapphire pixels across. */
static int sapphire_scale(int configured, int width, int height)
{
    if(configured > 0) return configured;

    /* Tries EDID for the physical size: bytes 21 and 22 are the width and height in centimetres. */
    uint8_t edid[128];

    if(dos64_video_edid(edid, sizeof(edid)) >= 128 && edid[21] && edid[22])
    {
        /* Dots per inch horizontally, then the scale that brings them near 96. */
        int dpi_x = width * 254 / ((int)edid[21] * 10);
        int dpi_y = height * 254 / ((int)edid[22] * 10);
        int dpi   = dpi_x < dpi_y ? dpi_x : dpi_y;
        int scale = (dpi + 48) / 96;

        if(scale >= 1 && scale <= 4) return scale;
    }

    /* Without EDID: the largest scale that still leaves at least 640 Sapphire pixels across, and 400 down. */
    int scale_x = width / 640;
    int scale_y = height / 400;
    int scale   = scale_x < scale_y ? scale_x : scale_y;

    if(scale < 1) return 1;

    return scale <= 4 ? scale : 4;
}

/** Sets up the display and maps it; gives the pixel format and the colour shifts. False when no graphics mode is
 *  there. */
static bool screen_open(void **pixels, int *width, int *height, int *pitch, int *format,
                        uint8_t *red_shift, uint8_t *green_shift, uint8_t *blue_shift,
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
        *format = 0;  /* SAP_PIXEL_RGBA */
        *red_shift   = map.red_shift;
        *green_shift = map.green_shift;
        *blue_shift  = map.blue_shift;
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
        *format = 1;  /* SAP_PIXEL_INDEXED */
        *red_shift = *green_shift = *blue_shift = 0;
        return true;
    }

    dos64_video_save_restore(saved, 0);
    return false;
}

/** Whether @p path is MAXVIEW.APP, the desktop SAPPHIRE runs alone: it is not loaded twice beside itself. */
static bool is_desktop(const char *path, const char *default_app)
{
    if(!dos64_stricmp(path, default_app)) return true;

    const char *base = strrchr(path, '\\');

    return !dos64_stricmp(base ? base + 1 : path, "MAXVIEW.APP");
}

int main(int argc, char **argv)
{
    char sapphire_dir[512];
    char default_app[1024];
    int  configured_scale;

    sapphire_settings(sapphire_dir, sizeof(sapphire_dir), &configured_scale);
    snprintf(default_app, sizeof(default_app), "%s\\MAXVIEW.APP", sapphire_dir);

    /* The accessories SAPPHIRE offers in every program's menu, found once as it starts (D402). */
    accessories_scan(sapphire_dir, &host_accessories);

    const char *app_path     = default_app;
    bool        with_desktop = false;

    for(int i = 1; i < argc; i++)
    {
        if(!strcmp(argv[i], "/?"))
        {
            usage();
            return 0;
        }

        app_path     = argv[i];
        with_desktop = true;
    }

    void             *pixels;
    int              width, height, pitch, format;
    uint8_t          red_shift, green_shift, blue_shift;
    dos64_video_state saved;

    if(!screen_open(&pixels, &width, &height, &pitch, &format, &red_shift, &green_shift, &blue_shift, &saved))
    {
        fprintf(stderr, "SAPPHIRE: no graphics mode is available.\n");
        return 1;
    }

    int scale = sapphire_scale(configured_scale, width, height);

    /* The kernel leaves the cursor to the program drawing a native mode itself (D066): the host draws it, so it
     *  asks for the cursor to show. */
    dos64_mouse_show();

    /* Ctrl+C reaches the programs as a key instead of ending the session (D411). */
    host_input_keys();

    /* The DOS programs run from Sapphire get the text screen back (D448). */
    host_set_text_screen(&saved);

    host_display display = {pixels, width, height, pitch, format, red_shift, green_shift, blue_shift};

    /* The desktop is the screen below the menu bar strip, in Sapphire pixels (D402): the background a
     * repaint covers and what a zoomed window fills. */
    host_set_desktop(0, 18, width / (scale > 1 ? scale : 1), height / (scale > 1 ? scale : 1) - 18);

    /* The desktop beside the requested program, started first so the program's windows float above it (D253). */
    if(with_desktop && !is_desktop(app_path, default_app) && !app_start(default_app, sapphire_dir, scale, &display))
        fprintf(stderr, "SAPPHIRE: cannot run %s, the desktop; continuing without it.\n", default_app);

    if(!app_start(app_path, sapphire_dir, scale, &display))
    {
        /* The message goes on the text screen, once it is back: written before, it was lost with the graphics. */
        dos64_mouse_hide();
        dos64_video_save_restore(&saved, 0);
        fprintf(stderr, "SAPPHIRE: cannot run %s.\n", app_path);
        return 1;
    }

    /* Waits until every program has ended, reaping them as they go (D253). */
    int result = app_wait_all();

    dos64_mouse_hide();
    host_restore_text_screen();

    return result;
}
