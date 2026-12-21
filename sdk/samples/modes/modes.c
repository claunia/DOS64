// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file modes.c
 * @brief The video modes DOS64 has: each with its number, kind, size and colours, as VBE's mode list gave them, and
 * the mode the screen is in.
 *
 * MODES lists them; MODES /T sets each graphics mode in turn, draws a frame and a cross in it, and goes on at a key.
 */

#include <stdio.h>
#include <string.h>

#include <dos64.h>

/** Draws a frame and a cross in the graphics mode set, through its mapped screen. */
static void draw(void)
{
    dos64_video_map map;

    if(dos64_video_map_screen(&map) < 0) return;

    for(int y = 0; y < map.height; y++)
        for(int x = 0; x < map.width; x++)
        {
            int      edge   = x == 0 || y == 0 || x == map.width - 1 || y == map.height - 1;
            int      cross  = x * map.height / map.width == y || (map.width - 1 - x) * map.height / map.width == y;
            uint32_t colour = edge ? 0xFFFFFF : cross ? 0x00FF00 : 0;
            uint8_t *row    = (uint8_t *)map.address + (size_t)y * map.pitch;

            // 32-bit modes take the colour as it is. The others take a byte a pixel, whatever their bits a pixel: an
            // index of the palette, 15 white and 2 green in the default one, as far as the mode has colours.
            if(map.bits_per_pixel == 32)
                ((uint32_t *)row)[x] = colour;
            else
                row[x] = (uint8_t)((edge ? 15 : cross ? 2 : 0) & ((1u << map.bits_per_pixel) - 1));
        }

    dos64_video_present(NULL);
}

int main(int argc, char **argv)
{
    int              test = argc > 1 && !dos64_stricmp(argv[1], "/T");
    dos64_video_mode current;

    dos64_video_get_mode(&current);
    printf("Mode   Kind      Size         Cells   Colours     Pages\n");

    // dos64_video_next_mode() steps through the modes, from -1 for the first; it ends with a negative number.
    for(int64_t number = dos64_video_next_mode(-1); number >= 0; number = dos64_video_next_mode(number))
    {
        dos64_video_mode mode;

        memset(&mode, 0, sizeof(mode));

        if(dos64_video_mode_info((unsigned)number, &mode) < 0) continue;

        char size[16], colours[16];

        snprintf(size, sizeof(size), "%ux%u", mode.width, mode.height);

        if(mode.bits_per_pixel == 32)
            snprintf(colours, sizeof(colours), "16.7 million");
        else
            snprintf(colours, sizeof(colours), "%u", mode.colours);

        printf("%04llXh  %-8s  %-11s  %3ux%-3u %-12s  %u%s%s\n", (unsigned long long)number,
               mode.graphics ? "graphics" : "text", size, mode.columns, mode.rows, colours, mode.pages,
               mode.native ? "  the display's own" : "", number == current.number ? "  (now)" : "");

        if(test && mode.graphics)
        {
            fflush(stdout);

            if(dos64_video_set_mode((unsigned)number, 0) >= 0)
            {
                draw();
                dos64_console_read(0);
                dos64_video_set_mode(current.number, 0);
            }
        }
    }

    return 0;
}