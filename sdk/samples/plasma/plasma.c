// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file plasma.c
 * @brief The plasma, a classic demo effect, in VGA's 320 by 200 mode of 256 colours, a frame at each retrace.
 *
 * Each pixel's colour is a sum of sine waves of its position and of time, looked up in a table rather than computed,
 * as demos did on machines without fast floating point; a palette of smooth hues, turned a step each frame, makes it
 * flow, as many frames a second as the display shows, which its line of text gives. PLASMA runs until a key is
 * pressed.
 */

#include <math.h>
#include <stdio.h>

#include <dos64.h>

#define WIDTH  320
#define HEIGHT 200
#define PI     3.14159265358979323846

static uint8_t sine[256];  ///< A sine wave's period in 256 steps, from 0 to 255.

int main(void)
{
    dos64_video_mode old;

    dos64_video_get_mode(&old);

    if(dos64_video_set_mode(DOS64_VIDEO_VGA_320X200, 0) < 0) return 1;

    dos64_video_map map;

    dos64_video_map_screen(&map);

    uint8_t  *screen = map.address;
    dos64_rgb palette[256];

    for(int i = 0; i < 256; i++) sine[i] = (uint8_t)(127.5 + 127.5 * sin(i * 2 * PI / 256));

    // The palette: red, green and blue each a sine of the colour's index, out of phase, a loop of hues.
    for(int i = 0; i < 256; i++) palette[i] = (dos64_rgb){sine[i], sine[(i + 85) & 255], sine[(i + 170) & 255]};

    // Colour 255 stays white, out of the plasma's, for its line of text on the bottom row.
    dos64_rgb white = {255, 255, 255};

    // The display's refresh rate, in millihertz: the frames a second the plasma moves at, a step at each retrace.
    char line[41];
    int  length = snprintf(line, sizeof(line), "PLASMA %.2f Hz - press a key", dos64_video_refresh_rate(NULL) / 1000.0);

    dos64_video_set_dac(255, 1, &white);
    dos64_video_write_string(24, (unsigned)(40 - length) / 2, line, (size_t)length, 255, 0);

    unsigned t = 0;

    while(!dos64_console_status())
    {
        // Four waves: across, down, diagonally, and one whose speed differs, each moving with time.
        for(int y = 0; y < HEIGHT - 8; y++)
        {
            uint8_t *row = screen + (size_t)y * map.pitch;
            uint8_t  wy = sine[(y * 2 + t) & 255], wz = sine[(y + t * 3) & 255];

            for(int x = 0; x < WIDTH; x++)
                row[x] = (uint8_t)((sine[(x + t * 2) & 255] + wy + sine[(x + y + t) & 255] + sine[(x * 3 + wz) & 255]) /
                                   4 % 255);
        }

        // At the retrace, the colours turned one place, and the frame shown.
        dos64_video_wait_retrace();

        dos64_rgb turned[256];

        for(int i = 0; i < 256; i++) turned[i] = palette[(i + t) & 255];

        dos64_video_set_dac(0, 255, turned);
        dos64_video_present(NULL);
        t++;
    }

    dos64_console_read(0);
    dos64_video_set_mode(old.number, 0);

    return 0;
}