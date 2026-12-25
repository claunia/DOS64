// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file grdemo.c
 * @brief Drawing in VGA's 320 by 200 mode of 256 colours: points, lines, rectangles, circles, ellipses, a polygon,
 * filled shapes and flood fills, text and a palette of its own, drawn into the screen mapped into the program, as DOS
 * programs drew into segment A000h, after the graphics demonstrations of Microsoft C and Open Watcom.
 *
 * GRDEMO draws, then waits for a key and goes back to the text mode it was started in.
 */

#include <stdlib.h>

#include <dos64.h>

static uint8_t *screen;  ///< The mapped screen: a byte a pixel, pitch bytes a row.
static uint32_t pitch;
static int      width, height;

static void point(int x, int y, uint8_t colour)
{
    if(x >= 0 && y >= 0 && x < width && y < height) screen[y * pitch + x] = colour;
}

/** Bresenham's line: a step along the longer axis each pixel, and one along the other when the error says. */
static void line(int x0, int y0, int x1, int y1, uint8_t colour)
{
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1, dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1, error = dx + dy;

    for(;;)
    {
        point(x0, y0, colour);

        if(x0 == x1 && y0 == y1) break;

        int twice = 2 * error;

        if(twice >= dy)
        {
            error += dy;
            x0 += sx;
        }

        if(twice <= dx)
        {
            error += dx;
            y0 += sy;
        }
    }
}

static void rectangle(int x0, int y0, int x1, int y1, uint8_t colour, int filled)
{
    for(int y = y0; y <= y1; y++)
        if(filled || y == y0 || y == y1)
            line(x0, y, x1, y, colour);
        else
        {
            point(x0, y, colour);
            point(x1, y, colour);
        }
}

/** An ellipse of radii @p rx and @p ry, its edge found row by row and column by column; filled, its rows drawn across.
 */
static void ellipse(int cx, int cy, int rx, int ry, uint8_t colour, int filled)
{
    for(int y = -ry; y <= ry; y++)
    {
        // The ellipse's half width at this row: x² / rx² + y² / ry² = 1.
        int x = 0;

        while((long)(x + 1) * (x + 1) * ry * ry + (long)y * y * rx * rx <= (long)rx * rx * ry * ry) x++;

        if(filled)
            line(cx - x, cy + y, cx + x, cy + y, colour);
        else
        {
            point(cx - x, cy + y, colour);
            point(cx + x, cy + y, colour);
        }
    }

    if(!filled)
        for(int x = -rx; x <= rx; x++)
        {
            int y = 0;

            while((long)(y + 1) * (y + 1) * rx * rx + (long)x * x * ry * ry <= (long)rx * rx * ry * ry) y++;

            point(cx + x, cy - y, colour);
            point(cx + x, cy + y, colour);
        }
}

/** A closed polygon: a line from each of its @p count corners to the next, and from the last to the first. */
static void polygon(const int (*corners)[2], int count, uint8_t colour)
{
    for(int i = 0; i < count; i++)
        line(corners[i][0], corners[i][1], corners[(i + 1) % count][0], corners[(i + 1) % count][1], colour);
}

/**
 * A flood fill, as Microsoft C's _floodfill painted: every pixel of the seed's colour that is reached from it going up,
 * down, left and right turns to @p colour. Lines drawn pixel by pixel, even diagonal ones, hold it in. A run of the
 * row is filled at a time, and the rows above and below it are searched for runs still to fill.
 */
static void flood(int x, int y, uint8_t colour)
{
    static int stack[4096][2];
    int        top = 0;
    uint8_t    old = screen[y * pitch + x];

    if(old == colour) return;

    stack[top][0] = x;
    stack[top][1] = y;
    top++;

    while(top > 0)
    {
        top--;
        x = stack[top][0];
        y = stack[top][1];

        if(screen[y * pitch + x] != old) continue;

        // The run of the seed's colour through x, from its left end to its right one.
        int left = x, right = x;

        while(left > 0 && screen[y * pitch + left - 1] == old) left--;

        while(right < width - 1 && screen[y * pitch + right + 1] == old) right++;

        for(int i = left; i <= right; i++) screen[y * pitch + i] = colour;

        // A seed for each run still to fill in the rows above and below.
        for(int row = y - 1; row <= y + 1; row += 2)
        {
            if(row < 0 || row >= height) continue;

            for(int i = left; i <= right; i++)
                if(screen[row * pitch + i] == old && (i == left || screen[row * pitch + i - 1] != old) &&
                   top < (int)(sizeof(stack) / sizeof(stack[0])))
                {
                    stack[top][0] = i;
                    stack[top][1] = row;
                    top++;
                }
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
    width  = map.width;
    height = map.height;

    // Colours 32 to 95: a palette of its own, a ramp from blue to red. The DAC takes 8 bits, 0 to 255, a component.
    dos64_rgb ramp[64];

    for(int i = 0; i < 64; i++) ramp[i] = (dos64_rgb){(uint8_t)(i * 4 + 3), 0, (uint8_t)(255 - i * 4)};

    dos64_video_set_dac(32, 64, ramp);

    // Points: a scatter of them in the first box.
    rectangle(4, 4, 104, 94, 15, 0);
    srand(64);

    for(int i = 0; i < 400; i++) point(6 + rand() % 97, 6 + rand() % 87, (uint8_t)(1 + rand() % 15));

    // Lines: a fan of them, in the ramp's colours.
    rectangle(110, 4, 210, 94, 15, 0);

    for(int i = 0; i <= 16; i++) line(112, 92, 112 + i * 6, 6, (uint8_t)(32 + i * 4));

    // Rectangles, nested, and filled ones.
    rectangle(216, 4, 315, 94, 15, 0);

    for(int i = 0; i < 6; i++) rectangle(220 + i * 6, 8 + i * 6, 250 - i * 3, 90 - i * 6, (uint8_t)(9 + i), 0);

    for(int i = 0; i < 4; i++) rectangle(258 + i * 7, 10 + i * 20, 310, 24 + i * 20, (uint8_t)(40 + i * 12), 1);

    // Circles, an ellipse and a filled one.
    for(int r = 8; r <= 40; r += 8) ellipse(56, 146, r, r, (uint8_t)(32 + r), 0);

    // An ellipse with a star inside, both flood filled: the star from its centre, the ellipse around it.
    static const int star[10][2] = {
        {160, 125},
        {165, 140},
        {180, 140},
        {168, 149},
        {173, 165},
        {160, 155},
        {147, 165},
        {152, 149},
        {140, 140},
        {155, 140},
    };

    ellipse(160, 146, 48, 24, 14, 0);
    polygon(star, 10, 10);
    flood(160, 146, 13);
    flood(196, 146, 1);
    ellipse(262, 146, 44, 36, 4, 1);
    ellipse(262, 146, 30, 22, 12, 1);

    // Text, in the mode's own font, as INT 10h wrote it: a row and a column of character cells.
    static const char title[] = "DOS64 GRDEMO - press a key";

    dos64_video_write_string(24, 7, title, sizeof(title) - 1, 15, 0);

    // What was drawn shows at the next frame; dos64_video_present() shows it now.
    dos64_video_present(NULL);
    dos64_console_read(0);
    dos64_video_set_mode(old.number, 0);

    return 0;
}