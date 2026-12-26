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
 * MAXVIEW, as GEM.EXE ran its Desktop; started with a program, `SAPPHIRE NAME.APP`, it runs that program.
 *
 * A .APP is a PE32+ image of the sapphire subsystem (5341h, D343), which COMMAND.COM does not run. SAPPHIRE maps it
 * into its own address space with DOS64_SYS_LOAD_MODULE (D403), fills the sap_host_api table with the host's
 * functions, and calls the entry point on the same thread. One thread, one address space, no pipes.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#include <sapphire/sapphire.h>

#include "host.h"
#include "accessories.h"

#define DEFAULT_SAPPHIRE_DIR "C:\\DOS64\\SAPPHIRE"

/** Fills the API table with the host's functions; defined in host_api.c. */
extern void host_api_init(sap_host_api *api, void *ctx);

/** A .APP's entry point: takes the host's function table, returns the exit code. */
typedef int (*app_entry_fn)(const sap_host_api *api);

static void usage(void)
{
    printf("Starts SAPPHIRE, the host of Sapphire, DOS64's library for graphical programs.\n\n"
           "SAPPHIRE [program.APP]\n\n"
           "Started alone, SAPPHIRE runs MAXVIEW, the Desktop. Started with a program, it runs that program.\n"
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

    /* Without EDID: at least 640 Sapphire pixels across, and 400 down. */
    int scale_x = (width + 639) / 640;
    int scale_y = (height + 399) / 400;
    int scale   = scale_x > scale_y ? scale_x : scale_y;

    return scale >= 1 && scale <= 4 ? scale : 1;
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

/** Loads the .APP at @p path, runs it on this thread, and unloads it. Returns the exit code or a negated error.
 *  @p sapphire_dir is the directory Sapphire's programs and accessories are in, from SAPPHIRE.INI.
 *  @p scale is the display pixels per Sapphire pixel (D269). */
int app_run(const char *path, const char *sapphire_dir, int scale, void *screen_pixels, int width, int height,
            int pitch, int format, uint8_t red_shift, uint8_t green_shift, uint8_t blue_shift)
{
    void *entry = NULL;
    void *base  = dos64_load_module(path, &entry);

    if(DOS64_FAILED(base) || !entry) return (int)(intptr_t)base;

    host_program *prog = host_program_new(screen_pixels, width, height, pitch, format,
                                           red_shift, green_shift, blue_shift, sapphire_dir, scale, base);

    if(!prog)
    {
        dos64_unload_module(base);
        return -1;
    }

    sap_host_api api;
    host_api_init(&api, prog);

    /* Calls the .APP's entry point on this thread (D343): one thread, one address space, no pipes. */
    int result = ((app_entry_fn)entry)(&api);

    host_program_free(prog);
    dos64_unload_module(base);

    return result;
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

    const char *app_path = default_app;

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
    int              width, height, pitch, format;
    uint8_t          red_shift, green_shift, blue_shift;
    dos64_video_state saved;

    if(!screen_open(&pixels, &width, &height, &pitch, &format, &red_shift, &green_shift, &blue_shift, &saved))
    {
        fprintf(stderr, "SAPPHIRE: no graphics mode is available.\n");
        return 1;
    }

    int scale = sapphire_scale(configured_scale, width, height);

    int result = app_run(app_path, sapphire_dir, scale, pixels, width, height, pitch, format,
                         red_shift, green_shift, blue_shift);

    dos64_video_save_restore(&saved, 0);

    if(result < 0)
    {
        fprintf(stderr, "SAPPHIRE: cannot run %s (error %d).\n", app_path, result);
        return 1;
    }

    return result;
}
