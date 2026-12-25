// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file mandel.c
 * @brief The Mandelbrot set in VGA's 320 by 200 mode of 256 colours, zoomed in and out with the mouse, its colours
 * cycled through the DAC.
 *
 * A point of the plane belongs to the set when z = z² + c, from z = 0, never grows past 2; the points outside are
 * coloured by how many steps it took. The left button zooms in twice on the point clicked, the right one zooms out
 * twice, Space stops and starts the colours' cycling, and Esc ends. Changing the DAC recolours what is drawn without
 * drawing it again, which is how DOS programs animated their colours.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#define WIDTH  320
#define HEIGHT 200
#define STEPS  96  ///< Steps before a point is taken to be in the set.

static uint8_t  *screen;  ///< The mapped screen: a byte a pixel, pitch bytes a row.
static uint32_t  pitch;
static dos64_rgb palette[256];

/** Colour 0 is the set, black; 1 to 255 a smooth loop of hues, which the cycling turns. */
static void make_palette(void)
{
    palette[0] = (dos64_rgb){0, 0, 0};

    for(int i = 1; i < 256; i++)
    {
        // Three ramps, each up and down, out of phase: red, then green, then blue lead.
        int phase = (i - 1) * 6 % 255 * 6;  // 0 to 1529 around the loop, six times over the 255 colours.
        int r     = phase < 510 ? 255 - abs(phase - 255) : 0;
        int g     = phase >= 510 && phase < 1020 ? 255 - abs(phase - 765) : 0;
        int b     = phase >= 1020 ? 255 - abs(phase - 1275) : 0;

        palette[i] =
            (dos64_rgb){(uint8_t)(r / 2 + b / 4 + 32), (uint8_t)(g / 2 + r / 4 + 32), (uint8_t)(b / 2 + g / 4 + 32)};
    }

    dos64_video_set_dac(0, 256, palette);
}

/** Draws the part of the plane centred on @p cx, @p cy, @p scale units a pixel, a row at a time. */
static void draw(double cx, double cy, double scale)
{
    for(int y = 0; y < HEIGHT; y++)
    {
        double ci = cy + (y - HEIGHT / 2) * scale;

        for(int x = 0; x < WIDTH; x++)
        {
            double cr = cx + (x - WIDTH / 2) * scale, zr = 0, zi = 0;
            int    n = 0;

            while(n < STEPS && zr * zr + zi * zi <= 4)
            {
                double t = zr * zr - zi * zi + cr;

                zi = 2 * zr * zi + ci;
                zr = t;
                n++;
            }

            screen[y * pitch + x] = (uint8_t)(n == STEPS ? 0 : 1 + n * 3 % 255);
        }
    }
}

int main(void)
{
    dos64_video_mode old;

    dos64_video_get_mode(&old);

    if(dos64_video_set_mode(DOS64_VIDEO_VGA_320X200, 0) < 0) return 1;

    dos64_video_map map;

    dos64_video_map_screen(&map);
    screen = map.address;
    pitch  = map.pitch;
    make_palette();

    // The mouse's pointer, which the console draws over the mode's pixels; in 320-pixel modes it counts 640 across.
    int mouse = dos64_mouse_reset() > 0;

    double cx = -0.6, cy = 0, scale = 3.2 / WIDTH;
    int    cycling = 1, zoom = 0, redraw = 1;

    for(;;)
    {
        if(redraw)
        {
            if(mouse) dos64_mouse_hide();

            draw(cx, cy, scale);

            char status[41];

            snprintf(status, sizeof(status), " MANDEL x%-6d Esc ends", 1 << zoom);
            dos64_video_write_string(0, 0, status, strlen(status), 15, 0);
            dos64_video_present(NULL);

            if(mouse) dos64_mouse_show();

            redraw = 0;
        }

        // A click: the left button zooms in on the point clicked, the right one out from it.
        dos64_mouse_count count;

        if(mouse && dos64_mouse_releases(0, &count) >= 0 && count.count)
        {
            cx += (count.x / 2 - WIDTH / 2) * scale;
            cy += (count.y - HEIGHT / 2) * scale;
            scale /= 2;
            zoom++;
            redraw = 1;
        }
        else if(mouse && dos64_mouse_releases(1, &count) >= 0 && count.count && zoom > 0)
        {
            cx += (count.x / 2 - WIDTH / 2) * scale;
            cy += (count.y - HEIGHT / 2) * scale;
            scale *= 2;
            zoom--;
            redraw = 1;
        }

        int64_t key = dos64_keyboard_read();

        if(key >= 0 && (key & 0xFF) == 27) break;

        if(key >= 0 && (key & 0xFF) == ' ') cycling = !cycling;

        // Each frame, colours 1 to 255 move one place along the loop.
        dos64_video_wait_retrace();

        if(cycling)
        {
            dos64_rgb first = palette[1];

            for(int i = 1; i < 255; i++) palette[i] = palette[i + 1];

            palette[255] = first;
            dos64_video_set_dac(1, 255, palette + 1);
        }
    }

    if(mouse) dos64_mouse_reset();

    dos64_video_set_mode(old.number, 0);

    return 0;
}