// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file charts.c
 * @brief A table of figures as a bar chart, a line chart and a pie chart, in VGA's 640 by 480 mode of 16 colours,
 * after the presentation graphics demonstration of Open Watcom.
 *
 * The table is a year's sales of three products, by quarter. The bar chart shows each quarter's three figures side by
 * side, the line chart each product across the year, and the pie chart the products' shares of the year. CHARTS draws
 * them, then waits for a key and goes back to the text mode it was started in.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#define PRODUCTS 3
#define QUARTERS 4
#define PI       3.14159265358979323846

static const char *const products[PRODUCTS]        = {"Disks", "Modems", "Mice"};
static const char *const quarters[QUARTERS]        = {"Q1", "Q2", "Q3", "Q4"};
static const int         sales[PRODUCTS][QUARTERS] = {
    {120, 150,  90, 180},
    { 60,  95, 140, 110},
    { 45,  70,  80, 130},
};
static const uint8_t colours[PRODUCTS] = {12, 10, 9};  ///< Light red, light green and light blue, of the palette.

static uint8_t *screen;  ///< The mapped screen: a byte a pixel, whatever the mode's bits a pixel.
static uint32_t pitch;

static void point(int x, int y, uint8_t colour)
{
    if(x >= 0 && y >= 0 && x < 640 && y < 480) screen[y * pitch + x] = colour;
}

static void box(int x0, int y0, int x1, int y1, uint8_t colour)
{
    for(int y = y0; y <= y1; y++)
        for(int x = x0; x <= x1; x++) point(x, y, colour);
}

/** A line of the given thickness, from one point to another, a dot of it at each step along the longer axis. */
static void line(int x0, int y0, int x1, int y1, int thickness, uint8_t colour)
{
    int steps = abs(x1 - x0) > abs(y1 - y0) ? abs(x1 - x0) : abs(y1 - y0);

    for(int i = 0; i <= steps; i++)
    {
        int x = steps ? x0 + (x1 - x0) * i / steps : x0, y = steps ? y0 + (y1 - y0) * i / steps : y0;

        box(x - thickness / 2, y - thickness / 2, x + (thickness - 1) / 2, y + (thickness - 1) / 2, colour);
    }
}

/** Text at a pixel position, which the mode's 8 by 16 character cells round down to. */
static void text(int x, int y, const char *string, uint8_t colour)
{ dos64_video_write_string((unsigned)y / 16, (unsigned)x / 8, string, strlen(string), colour, 0); }

/** A chart's frame and its title: the area it is drawn in, inside. */
static void frame(int x0, int y0, int x1, int y1, const char *title)
{
    line(x0, y0, x1, y0, 1, 7);
    line(x0, y1, x1, y1, 1, 7);
    line(x0, y0, x0, y1, 1, 7);
    line(x1, y0, x1, y1, 1, 7);
    text(x0 + (x1 - x0) / 2 - (int)strlen(title) * 4, y0 + 8, title, 15);
}

/** The axes of a chart whose values go from 0 to @p top, with a scale line and its figure every @p step. */
static void axes(int x0, int y0, int x1, int y1, int top, int step)
{
    for(int value = step; value <= top; value += step)
    {
        int  y = y1 - (y1 - y0) * value / top;
        char figure[8];

        line(x0, y, x1, y, 1, 8);
        snprintf(figure, sizeof(figure), "%3d", value);
        text(x0 - 32, y - 8, figure, 7);
    }

    line(x0, y0, x0, y1, 1, 15);
    line(x0, y1, x1, y1, 1, 15);
}

/** Each quarter's three figures as bars side by side, on a common scale. */
static void bar_chart(int x0, int y0, int x1, int y1)
{
    frame(x0, y0, x1, y1, "Sales by quarter");

    int left = x0 + 48, right = x1 - 16, top = y0 + 48, bottom = y1 - 32;
    int group = (right - left) / QUARTERS, bar = group / (PRODUCTS + 1);

    axes(left, top, right, bottom, 200, 50);

    for(int q = 0; q < QUARTERS; q++)
    {
        int x = left + q * group + bar / 2;

        for(int p = 0; p < PRODUCTS; p++)
        {
            int height = (bottom - top) * sales[p][q] / 200;

            box(x + p * bar, bottom - height, x + (p + 1) * bar - 2, bottom - 1, colours[p]);
        }

        text(x + bar, bottom + 8, quarters[q], 15);
    }
}

/** Each product's figures across the year as a line, a square at each quarter. */
static void line_chart(int x0, int y0, int x1, int y1)
{
    frame(x0, y0, x1, y1, "Sales across the year");

    int left = x0 + 48, right = x1 - 16, top = y0 + 48, bottom = y1 - 32;
    int step = (right - left) / QUARTERS;

    axes(left, top, right, bottom, 200, 50);

    for(int q = 0; q < QUARTERS; q++) text(left + step / 2 + q * step - 8, bottom + 8, quarters[q], 15);

    for(int p = 0; p < PRODUCTS; p++)
        for(int q = 0; q < QUARTERS; q++)
        {
            int x = left + step / 2 + q * step, y = bottom - (bottom - top) * sales[p][q] / 200;

            if(q > 0)
                line(left + step / 2 + (q - 1) * step, bottom - (bottom - top) * sales[p][q - 1] / 200, x, y, 2,
                     colours[p]);

            box(x - 3, y - 3, x + 3, y + 3, colours[p]);
        }
}

/** The products' shares of the year as slices of a pie, each with its percentage, and the chart's legend. */
static void pie_chart(int x0, int y0, int x1, int y1)
{
    frame(x0, y0, x1, y1, "Shares of the year's sales");

    int    total = 0, year[PRODUCTS];
    double start[PRODUCTS + 1];

    for(int p = 0; p < PRODUCTS; p++)
    {
        year[p] = 0;

        for(int q = 0; q < QUARTERS; q++) year[p] += sales[p][q];

        total += year[p];
    }

    // Each slice's angle, from the top going clockwise, in proportion to its share.
    start[0] = 0;

    for(int p = 0; p < PRODUCTS; p++) start[p + 1] = start[p] + 2 * PI * year[p] / total;

    int cx = x0 + (x1 - x0) / 3, cy = y0 + (y1 - y0) / 2 + 12, radius = (y1 - y0) / 2 - 40;

    // A pixel belongs to the slice its angle about the centre falls in, when it is inside the circle.
    for(int y = cy - radius; y <= cy + radius; y++)
        for(int x = cx - radius; x <= cx + radius; x++)
        {
            int dx = x - cx, dy = y - cy;

            if(dx * dx + dy * dy > radius * radius) continue;

            double angle = atan2(dx, -dy);

            if(angle < 0) angle += 2 * PI;

            for(int p = 0; p < PRODUCTS; p++)
                if(angle >= start[p] && angle < start[p + 1]) point(x, y, colours[p]);
        }

    // The slices' edges, and each slice's percentage halfway along its arc, outside it.
    for(int p = 0; p < PRODUCTS; p++)
    {
        double middle = (start[p] + start[p + 1]) / 2;
        char   label[32];

        line(cx, cy, cx + (int)(radius * sin(start[p])), cy - (int)(radius * cos(start[p])), 1, 0);
        snprintf(label, sizeof(label), "%d%%", (year[p] * 100 + total / 2) / total);
        text(cx + (int)((radius + 20) * sin(middle)) - 12, cy - (int)((radius + 20) * cos(middle)) - 8, label, 15);

        // The legend: the product's colour, its name and its year's figure.
        int ly = y0 + 64 + p * 32;

        box(x1 - 200, ly, x1 - 184, ly + 15, colours[p]);
        snprintf(label, sizeof(label), "%-7s %4d", products[p], year[p]);
        text(x1 - 176, ly, label, 15);
    }
}

int main(void)
{
    dos64_video_mode old;

    dos64_video_get_mode(&old);

    if(dos64_video_set_mode(DOS64_VIDEO_VGA_640X480, 0) < 0)
    {
        printf("VGA's 640x480 mode cannot be set.\n");
        return 1;
    }

    dos64_video_map map;

    dos64_video_map_screen(&map);
    screen = map.address;
    pitch  = map.pitch;

    // The legend of the two charts of figures by product, on the top row.
    text(8, 0, "CHARTS: a year's sales of three products - press a key", 14);

    for(int p = 0; p < PRODUCTS; p++)
    {
        box(472 + p * 56, 2, 480 + p * 56, 12, colours[p]);
        text(488 + p * 56, 0, products[p], 7);
    }

    bar_chart(0, 16, 319, 239);
    line_chart(320, 16, 639, 239);
    pie_chart(0, 240, 639, 479);

    dos64_video_present(NULL);
    dos64_console_read(0);
    dos64_video_set_mode(old.number, 0);

    return 0;
}