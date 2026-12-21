// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file textui.c
 * @brief The text screen as a full-screen program draws it, as with INT 10h: cells written with their colours, the 16
 * background colours with blinking off, a window scrolled, the cursor's shape and place, and 25, 43 and 50 rows.
 *
 * TEXTUI goes from one screen to the next at each key, and puts the screen back as it found it at the end.
 */

#include <stdio.h>
#include <string.h>

#include <dos64.h>

static unsigned rows = 25;

/** Writes @p text at @p row and @p column in @p attribute: background << 4 | foreground. */
static void put(unsigned row, unsigned column, const char *text, unsigned attribute)
{ dos64_video_write_string(row, column, text, strlen(text), attribute, 0); }

static void clear(unsigned attribute)
{
    dos64_rect all = {0, 0, (uint16_t)(rows - 1), 79};

    dos64_video_scroll(&all, 0, attribute);
}

static void wait_key(const char *what)
{
    put(rows - 1, 0, what, 0x70);
    dos64_console_read(0);
}

int main(void)
{
    // The state to put back: the mode, with its rows, and the cursor.
    dos64_video_mode mode;
    unsigned         cursor_row, cursor_column, shape;

    dos64_video_get_mode(&mode);
    dos64_video_get_cursor(0, &cursor_row, &cursor_column, &shape);
    rows = mode.rows;

    // Every foreground on every background, as cells: the character in the low byte, its attribute in the high one.
    // With blinking off, bit 7 of the attribute gives the 8 bright backgrounds instead.
    dos64_video_blink(0);
    clear(0x07);
    put(0, 0, "The 16 foreground colours on the 16 backgrounds, blinking off:", 0x0F);

    for(unsigned background = 0; background < 16; background++)
    {
        uint16_t cells[64];

        for(unsigned foreground = 0; foreground < 16; foreground++)
        {
            const char *sample = " Ab ";

            for(int i = 0; i < 4; i++)
                cells[foreground * 4 + i] = (uint16_t)((background << 4 | foreground) << 8 | (uint8_t)sample[i]);
        }

        dos64_video_write_cells(2 + background, 8, cells, 64);
    }

    wait_key("Press a key for a window that scrolls.");

    // A window: a part of the screen scrolled by itself, up with positive lines and down with negative ones.
    dos64_video_blink(1);
    clear(0x17);

    dos64_rect window = {4, 20, 14, 59};

    dos64_video_scroll(&window, 0, 0x2F);

    for(int line = 1; line <= 30; line++)
    {
        char text[41];

        snprintf(text, sizeof(text), " Line %2d of the scrolling window", line);
        dos64_video_scroll(&window, 1, 0x2F);
        put(window.bottom, window.left, text, 0x2F);
        dos64_sleep(60);
    }

    // The cursor: placed, then given a block shape, scan lines 0 to 15 of the 16-line font.
    put(17, 20, "The cursor is a block now, here:", 0x1F);
    dos64_video_set_cursor(17, 53, 0);
    dos64_video_cursor_shape(0, 15, 0);
    wait_key("Press a key for 43 rows, then 50.");

    // More rows of the 80-column text mode, with smaller fonts, as MODE CON LINES= gives them.
    for(unsigned more = 43; more <= 50; more += 7)
    {
        char text[40];

        if(dos64_video_text_rows(more) < 0) continue;

        rows = more;
        clear(0x1E);
        snprintf(text, sizeof(text), "%u rows: this is the last one.", more);
        put(0, 0, "The first row.", 0x1E);
        wait_key(text);
    }

    // Everything put back.
    dos64_video_set_mode(mode.number, 0);

    if(mode.rows != 25) dos64_video_text_rows(mode.rows);

    dos64_video_cursor_shape(shape >> 8, shape & 0xFF, 0);

    return 0;
}