// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file native.c
 * @brief Drawing on the display itself, in its own resolution and 32 bits a pixel, double buffered: each frame drawn
 * in memory of the program's, then copied to the display at the vertical retrace, with the frame rate shown beside
 * the display's refresh rate.
 *
 * The classic modes are surfaces the system scales onto the display; DOS64_VIDEO_NATIVE is the display's framebuffer,
 * mapped into the program, whose pixels show as they are written. Drawing straight into it would show frames half
 * drawn: a program draws each frame into a buffer of its own, the back buffer, waits for the retrace, and copies it
 * all at once. Its text is drawn with the console's font, which dos64_video_get_font() gives. NATIVE runs until a key
 * is pressed.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#define BALLS 12

static uint32_t *back;  ///< The back buffer: width pixels a row, height rows.
static int       width, height;
static uint8_t   font[256 * 16];  ///< The console's 8 by 16 font, 16 bytes a character, a bit a pixel.
static uint8_t   red_shift, green_shift, blue_shift;

/** A colour as the display's pixels take it, red, green and blue at the shifts its map gives. */
static uint32_t rgb(unsigned r, unsigned g, unsigned b)
{ return (uint32_t)r << red_shift | (uint32_t)g << green_shift | (uint32_t)b << blue_shift; }

static void box(int x0, int y0, int x1, int y1, uint32_t colour)
{
    if(x0 < 0) x0 = 0;
    if(y0 < 0) y0 = 0;
    if(x1 >= width) x1 = width - 1;
    if(y1 >= height) y1 = height - 1;

    for(int y = y0; y <= y1; y++)
        for(int x = x0; x <= x1; x++) back[(size_t)y * width + x] = colour;
}

/** Text at a pixel position, twice the font's size: each pixel of a character a 2 by 2 square. */
static void text(int x, int y, const char *string, uint32_t colour)
{
    for(; *string; string++, x += 16)
        for(int row = 0; row < 16; row++)
        {
            uint8_t bits = font[(uint8_t)*string * 16 + row];

            for(int column = 0; column < 8; column++)
                if(bits & 0x80 >> column) box(x + column * 2, y + row * 2, x + column * 2 + 1, y + row * 2 + 1, colour);
        }
}

int main(void)
{
    dos64_video_mode old;

    dos64_video_get_mode(&old);

    // The font first: the native mode draws no text of its own into the back buffer.
    if(dos64_video_get_font(16, font) < 0 || dos64_video_set_mode(DOS64_VIDEO_NATIVE, 0) < 0)
    {
        printf("The display's own mode cannot be set.\n");
        return 1;
    }

    dos64_video_map map;

    dos64_video_map_screen(&map);
    width       = map.width;
    height      = map.height;
    red_shift   = map.red_shift;
    green_shift = map.green_shift;
    blue_shift  = map.blue_shift;
    back        = malloc((size_t)width * height * sizeof(uint32_t));

    if(!back)
    {
        dos64_video_set_mode(old.number, 0);
        printf("There is no memory for a back buffer.\n");
        return 1;
    }

    // Squares that bounce off the display's edges, each its own colour and speed.
    struct
    {
        int      x, y, dx, dy, size;
        uint32_t colour;
    } balls[BALLS];

    srand(33);

    for(int i = 0; i < BALLS; i++)
    {
        balls[i].size   = height / 16 + rand() % (height / 10);
        balls[i].x      = rand() % (width - balls[i].size);
        balls[i].y      = rand() % (height - balls[i].size);
        balls[i].dx     = (rand() % 2 ? 1 : -1) * (2 + rand() % 6);
        balls[i].dy     = (rand() % 2 ? 1 : -1) * (2 + rand() % 6);
        balls[i].colour = rgb(64 + rand() % 192, 64 + rand() % 192, 64 + rand() % 192);
    }

    // The display's refresh rate, and how the system knows it: a frame at each retrace makes as many frames a second.
    unsigned    source;
    double      hertz = dos64_video_refresh_rate(&source) / 1000.0;
    const char *how   = source == DOS64_REFRESH_MEASURED  ? "measured"
                        : source == DOS64_REFRESH_DERIVED ? "from the EDID"
                                                          : "assumed";

    char     rate[64] = "";
    int64_t  second   = dos64_microseconds();
    unsigned frames = 0, frame = 0;

    while(!dos64_console_status())
    {
        // The frame, drawn in the back buffer: a background whose bands move down, the squares, and the frame rate.
        int band = height / 8 ? height / 8 : 1;

        for(int y = 0; y < height; y++)
        {
            unsigned  shade  = (unsigned)((y + frame * 2) % (2 * band)) * 48 / (2 * band);
            uint32_t  colour = rgb(0, shade / 2, 32 + shade);
            uint32_t *row    = back + (size_t)y * width;

            for(int x = 0; x < width; x++) row[x] = colour;
        }

        for(int i = 0; i < BALLS; i++)
        {
            balls[i].x += balls[i].dx;
            balls[i].y += balls[i].dy;

            if(balls[i].x < 0 || balls[i].x + balls[i].size >= width)
            {
                balls[i].dx = -balls[i].dx;
                balls[i].x += 2 * balls[i].dx;
            }

            if(balls[i].y < 0 || balls[i].y + balls[i].size >= height)
            {
                balls[i].dy = -balls[i].dy;
                balls[i].y += 2 * balls[i].dy;
            }

            box(balls[i].x, balls[i].y, balls[i].x + balls[i].size - 1, balls[i].y + balls[i].size - 1,
                balls[i].colour);
        }

        char title[64], refresh[64];

        snprintf(title, sizeof(title), "NATIVE %dx%d", width, height);
        snprintf(refresh, sizeof(refresh), "The display: %.3f Hz, %s", hertz, how);
        text(16, 16, title, rgb(255, 255, 255));
        text(16, 56, refresh, rgb(255, 255, 255));
        text(16, 96, rate, rgb(255, 255, 0));
        text(16, height - 48, "Press a key to end", rgb(192, 192, 192));

        // The retrace, then the whole frame copied to the display, a row at a time as its pitch may be wider.
        dos64_video_wait_retrace();

        for(int y = 0; y < height; y++)
            memcpy((uint8_t *)map.address + (size_t)y * map.pitch, back + (size_t)y * width, (size_t)width * 4);

        // The frames shown each second, counted by the microsecond clock.
        frames++;
        frame++;

        int64_t now = dos64_microseconds();

        if(now - second >= 1000000)
        {
            snprintf(rate, sizeof(rate), "%.1f frames a second", frames * 1e6 / (double)(now - second));
            frames = 0;
            second = now;
        }
    }

    dos64_console_read(0);
    free(back);
    dos64_video_set_mode(old.number, 0);

    return 0;
}