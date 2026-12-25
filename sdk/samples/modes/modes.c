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
 * MODES lists them; MODES /T sets each mode in turn, text and graphics, draws in it and goes on at a key: a frame and a
 * line of its description in the cells of a text mode; a frame, a cross, a bar of every colour it has and its
 * description in the pixels of a graphics mode.
 */

#include <stdio.h>
#include <string.h>

#include <dos64.h>

/** A line that describes @p mode, as the list shows it. */
static void describe(const dos64_video_mode *mode, char *text, size_t size)
{
    char colours[16];

    if(mode->bits_per_pixel == 32)
        snprintf(colours, sizeof(colours), "16.7 million");
    else
        snprintf(colours, sizeof(colours), "%u", mode->colours);

    snprintf(text, size, "%04Xh  %-8s  %4ux%-4u  %3ux%-3u  %-12s  %u", mode->number,
             !mode->graphics ? "text"
             : mode->native  ? "native"
                             : "graphics",
             mode->width, mode->height, mode->columns, mode->rows, colours, mode->pages);
}

/** Draws a frame of double lines and the mode's description into the cells of the text mode set. */
static void draw_text(const dos64_video_mode *mode, const char *description)
{
    unsigned columns = mode->columns, rows = mode->rows;
    uint16_t line[256];

    if(columns > 256) columns = 256;

    // A cell is a character of code page 437 in its low byte and its colours in the high one: yellow on blue.
    for(unsigned row = 0; row < rows; row++)
    {
        for(unsigned column = 0; column < columns; column++)
        {
            uint8_t c = ' ';

            if(row == 0 || row == rows - 1)
                c = column == 0 ? (row ? 0xC8 : 0xC9) : column == columns - 1 ? (row ? 0xBC : 0xBB) : 0xCD;
            else if(column == 0 || column == columns - 1)
                c = 0xBA;

            line[column] = (uint16_t)(0x1E00 | c);
        }

        dos64_video_write_cells(row, 0, line, columns);
    }

    size_t length = strlen(description);

    if(length > columns - 4) length = columns - 4;

    dos64_video_write_string(rows / 2, (unsigned)(columns - length) / 2, description, length, 0x1F, 0);
}

/** Colour @p index of @p colours as a pixel of the mapped screen: the index itself, or a hue in a 32-bit mode. */
static uint32_t pixel(const dos64_video_map *map, uint32_t index, uint32_t colours)
{
    if(map->bits_per_pixel != 32) return index;

    // A 32-bit mode takes red, green and blue at the shifts the map gives: a rainbow stands for its colours.
    uint32_t hue = index * 1536 / colours, part = hue % 256, r, g, b;

    switch(hue / 256)
    {
        case 0:
            r = 255, g = part, b = 0;
            break;
        case 1:
            r = 255 - part, g = 255, b = 0;
            break;
        case 2:
            r = 0, g = 255, b = part;
            break;
        case 3:
            r = 0, g = 255 - part, b = 255;
            break;
        case 4:
            r = part, g = 0, b = 255;
            break;
        default:
            r = 255, g = 0, b = 255 - part;
            break;
    }

    return r << map->red_shift | g << map->green_shift | b << map->blue_shift;
}

/** Draws a frame, a cross, a bar of every colour and the description into the pixels of the graphics mode set. */
static void draw_graphics(const dos64_video_mode *mode, const char *description)
{
    dos64_video_map map;

    if(dos64_video_map_screen(&map) < 0) return;

    // The palette's white and green, 15 and 2 in the default one, as far as the mode has colours; a 32-bit mode takes
    // them as red, green and blue.
    uint32_t colours = map.bits_per_pixel == 32 ? 256 : 1u << map.bits_per_pixel;
    uint32_t white = colours > 15 ? 15 : colours - 1, green = colours > 2 ? 2 : 1;

    if(map.bits_per_pixel == 32)
    {
        green = 0xFFu << map.green_shift;
        white = 0xFFu << map.red_shift | green | 0xFFu << map.blue_shift;
    }

    for(int y = 0; y < map.height; y++)
    {
        uint8_t *row = (uint8_t *)map.address + (size_t)y * map.pitch;

        for(int x = 0; x < map.width; x++)
        {
            int edge  = x == 0 || y == 0 || x == map.width - 1 || y == map.height - 1;
            int cross = x * map.height / map.width == y || (map.width - 1 - x) * map.height / map.width == y;
            int bar   = y >= map.height * 3 / 4 && y < map.height - 4 && x >= 4 && x < map.width - 4;

            // Every colour of the mode in a bar across the bottom quarter; a 32-bit mode's 256 hues.
            uint32_t value = edge    ? white
                             : bar   ? pixel(&map, (uint32_t)(x - 4) * colours / (uint32_t)(map.width - 8), colours)
                             : cross ? green
                                     : 0;

            // 32-bit modes take a whole pixel; the others a byte a pixel, whatever their bits a pixel.
            if(map.bits_per_pixel == 32)
                ((uint32_t *)row)[x] = value;
            else
                row[x] = (uint8_t)value;
        }
    }

    // Text goes into the pixels in the mode's own font, on the cells' grid, as INT 10h AH=13h wrote it.
    size_t length = strlen(description);

    if(length > mode->columns - 2u) length = mode->columns - 2u;

    dos64_video_write_string(2, (unsigned)(mode->columns - length) / 2, description, length, 15, 0);

    // What was drawn shows at the next frame; dos64_video_present() shows it now.
    dos64_video_present(NULL);
}

int main(int argc, char **argv)
{
    int              test = argc > 1 && !dos64_stricmp(argv[1], "/T");
    dos64_video_mode current;

    dos64_video_get_mode(&current);
    printf("Mode   Kind      Size       Cells    Colours       Pages\n");

    // dos64_video_next_mode() steps through the modes, from -1 for the first; it ends with a negative number.
    for(int64_t number = dos64_video_next_mode(-1); number >= 0; number = dos64_video_next_mode(number))
    {
        dos64_video_mode mode;
        char             text[96];

        memset(&mode, 0, sizeof(mode));

        if(dos64_video_mode_info((unsigned)number, &mode) < 0) continue;

        describe(&mode, text, sizeof(text));
        printf("%s%s\n", text, number == current.number ? "  (now)" : "");

        if(!test) continue;

        // Each mode set in turn and drawn in until a key is pressed, then the mode the program started in again.
        fflush(stdout);

        if(dos64_video_set_mode((unsigned)number, 0) < 0)
        {
            printf("       could not be set\n");
            continue;
        }

        // A shorter description on the screen, which fits the 40 columns of the narrowest modes.
        char colours[16];

        snprintf(colours, sizeof(colours), "%u", mode.colours);
        snprintf(text, sizeof(text), "%04Xh %ux%u, %s colours", mode.number, mode.width, mode.height,
                 mode.bits_per_pixel == 32 ? "16.7 million" : colours);

        if(mode.graphics)
            draw_graphics(&mode, text);
        else
            draw_text(&mode, text);

        dos64_console_read(0);
        dos64_video_set_mode(current.number, 0);
    }

    return 0;
}