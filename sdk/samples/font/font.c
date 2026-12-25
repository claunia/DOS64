// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file font.c
 * @brief The text mode's font, as INT 10h AH=11h changed it: the font read, a bold font of the program's own made from
 * it and loaded, characters redrawn into a picture, and the original font put back.
 *
 * FONT goes from one screen to the next at each key. A character is a bitmap of one byte a scan line, its leftmost
 * pixel in bit 7, of as many scan lines as the font is high: 16 in 25 rows, 8 in 43 and 50.
 */

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include <dos64.h>

#define FIRST_PICTURE 0x80  ///< The first of the 8 characters the picture is drawn into: Ç to å in code page 437.
#define PICTURE_CELLS 4     ///< The picture's width in characters; it is two characters high.

static unsigned rows = 25;

/** Writes @p text at @p row and @p column in @p attribute. */
static void put(unsigned row, unsigned column, const char *text, unsigned attribute)
{ dos64_video_write_string(row, column, text, strlen(text), attribute, 0); }

static void wait_key(const char *what)
{
    put(rows - 1, 0, what, 0x70);
    dos64_console_read(0);
}

/** The 256 characters in 16 rows of 16 from @p row, and the 8 that hold the picture, as they are drawn now. */
static void show(unsigned row, const char *title)
{
    dos64_rect all = {0, 0, (uint16_t)(rows - 1), 79};

    dos64_video_scroll(&all, 0, 0x17);
    put(0, 0, title, 0x1F);

    for(unsigned character = 0; character < 256; character++)
    {
        uint16_t cell = (uint16_t)(0x1E00 | character);

        dos64_video_write_cells(row + character / 16, 4 + (character % 16) * 2, &cell, 1);
    }

    // The picture's characters, in their two rows: the top four, then the bottom four.
    put(row, 44, "The characters 80h to 87h, as", 0x1F);
    put(row + 1, 44, "a picture four by two:", 0x1F);

    for(unsigned half = 0; half < 2; half++)
        for(unsigned i = 0; i < PICTURE_CELLS; i++)
        {
            uint16_t cell = (uint16_t)(0x1E00 | (FIRST_PICTURE + half * PICTURE_CELLS + i));

            dos64_video_write_cells(row + 3 + half, 50 + i, &cell, 1);
        }

    put(row + 6, 44, "The quick brown fox jumps", 0x1F);
    put(row + 7, 44, "over the lazy dog: 0123456789.", 0x1F);
}

/**
 * Draws a smiling face into the picture's 8 characters of @p height scan lines: 32 pixels across, 4 characters, and
 * 2 * @p height down, 2 characters. Each pixel is tested against the circles and the arc that make the face.
 */
static void draw_picture(uint8_t *font, unsigned height)
{
    int width = PICTURE_CELLS * 8, tall = 2 * (int)height;

    for(int y = 0; y < tall; y++)
        for(int x = 0; x < width; x++)
        {
            // The pixel's place from the centre, in 32ths of the picture's size across and down.
            int  px = (2 * x + 1 - width) * 16 / width, py = (2 * y + 1 - tall) * 16 / tall;
            int  r2 = px * px + py * py;
            bool on = r2 >= 13 * 13 && r2 <= 16 * 16;  // The face's edge.
            on |= (px + 6) * (px + 6) + (py + 5) * (py + 5) <= 6 || (px - 6) * (px - 6) + (py + 5) * (py + 5) <= 6;
            on |= py > 2 && r2 >= 8 * 8 && r2 <= 10 * 10;  // The smile.

            if(!on) continue;

            unsigned character = FIRST_PICTURE + (unsigned)(y / (int)height) * PICTURE_CELLS + (unsigned)(x / 8);

            font[character * height + (unsigned)(y % (int)height)] |= (uint8_t)(0x80 >> (x % 8));
        }
}

int main(void)
{
    dos64_video_mode mode;

    dos64_video_get_mode(&mode);
    rows = mode.rows;

    // The font in use, 8 or 16 scan lines a character, read before it is changed, to be put back at the end.
    static uint8_t original[256 * 16], own[256 * 16];
    unsigned       height = mode.font_height;

    if((height != 8 && height != 16) || dos64_video_get_font(height, original) < 0)
    {
        printf("FONT needs a text mode of 8 or 16 scan lines a character.\n");
        return 1;
    }

    show(2, "FONT: the font as it was, read with dos64_video_get_font:");
    wait_key("Press a key for a font of FONT's own.");

    // A font of the program's own: every character made bold, each pixel doubled into the one at its right, and all
    // 256 loaded at once.
    for(unsigned i = 0; i < 256 * height; i++) own[i] = original[i] | original[i] >> 1;

    dos64_video_load_font(height, 0, 256, own);
    show(2, "FONT: a bold font of its own, all 256 characters loaded with dos64_video_load_font:");
    wait_key("Press a key for characters redrawn.");

    // Characters redrawn: only the 8 that hold the picture are loaded, starting at FIRST_PICTURE; the others stay.
    uint8_t *picture = own + FIRST_PICTURE * height;

    memset(picture, 0, 2 * PICTURE_CELLS * height);
    draw_picture(own, height);
    dos64_video_load_font(height, FIRST_PICTURE, 2 * PICTURE_CELLS, picture);
    show(2, "FONT: 8 characters redrawn into a picture, the others left as they were:");
    wait_key("Press a key for the original font.");

    // The original back: the program leaves the font as it found it.
    dos64_video_load_font(height, 0, 256, original);
    show(2, "FONT: the original font, put back:");
    wait_key("Press a key to end.");

    dos64_rect all = {0, 0, (uint16_t)(rows - 1), 79};

    dos64_video_scroll(&all, 0, 0x07);
    dos64_video_set_cursor(0, 0, 0);

    return 0;
}