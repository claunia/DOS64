// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file fire.c
 * @brief The fire, a classic demo effect, in VGA's 320 by 200 mode of 256 colours, a frame at each retrace.
 *
 * Each pixel is a heat from 0 to 255 that the palette turns into a colour, from black through red and yellow to white.
 * The bottom row is set to random heats each frame, and every other pixel takes the average of the pixels below it,
 * a little less: the heat rises and cools, and flames flicker, as many frames a second as the display shows, which its
 * line of text gives. FIRE runs until a key is pressed.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#define WIDTH  320
#define HEIGHT 200

static uint8_t heat[HEIGHT + 2][WIDTH];  ///< The heat of each pixel, with two rows below the screen that feed it.

int main(void)
{
    dos64_video_mode old;

    dos64_video_get_mode(&old);

    if(dos64_video_set_mode(DOS64_VIDEO_VGA_320X200, 0) < 0) return 1;

    dos64_video_map map;

    dos64_video_map_screen(&map);

    // The palette of heats: black to red, red to yellow, yellow to white, then white, in four quarters.
    dos64_rgb palette[256];

    for(int i = 0; i < 256; i++)
    {
        int r = i < 64 ? i * 4 : 255,
            g = i < 64    ? 0
                : i < 128 ? (i - 64) * 4
                          : 255,
            b = i < 128   ? 0
                : i < 192 ? (i - 128) * 4
                          : 255;

        palette[i] = (dos64_rgb){(uint8_t)r, (uint8_t)g, (uint8_t)b};
    }

    dos64_video_set_dac(0, 256, palette);
    srand(33);

    // The display's refresh rate, in millihertz: the frames a second the fire burns at, a step at each retrace.
    char line[41];
    int  length = snprintf(line, sizeof(line), "FIRE %.2f Hz - press a key", dos64_video_refresh_rate(NULL) / 1000.0);

    while(!dos64_console_status())
    {
        // New heat in the two rows below the screen: random sparks, mostly hot.
        for(int x = 0; x < WIDTH; x++)
            heat[HEIGHT][x] = heat[HEIGHT + 1][x] = (uint8_t)(rand() % 4 ? 160 + rand() % 96 : rand() % 64);

        // Every pixel, top to bottom, the average of the three below it and the one two rows down, cooled by two steps.
        for(int y = 0; y < HEIGHT; y++)
            for(int x = 0; x < WIDTH; x++)
            {
                int sum = heat[y + 1][(x + WIDTH - 1) % WIDTH] + heat[y + 1][x] + heat[y + 1][(x + 1) % WIDTH] +
                          heat[y + 2][x];

                heat[y][x] = (uint8_t)(sum / 4 > 2 ? sum / 4 - 2 : 0);
            }

        // At the retrace, the heats copied to the screen, a row at a time, and the frame shown.
        dos64_video_wait_retrace();

        for(int y = 0; y < HEIGHT; y++) memcpy((uint8_t *)map.address + (size_t)y * map.pitch, heat[y], WIDTH);

        dos64_video_write_string(1, (unsigned)(40 - length) / 2, line, (size_t)length, 255, 0);
        dos64_video_present(NULL);
    }

    dos64_console_read(0);
    dos64_video_set_mode(old.number, 0);

    return 0;
}