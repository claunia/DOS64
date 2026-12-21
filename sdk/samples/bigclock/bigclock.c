// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file bigclock.c
 * @brief The clock: the local time in big digits, drawn again as each second turns, with the date, the time zone, UTC
 * and the time since start-up beneath them, written into the text screen's cells.
 *
 * BIGCLOCK runs until a key is pressed.
 */

#include <stdio.h>
#include <string.h>

#include <dos64.h>

#define BLOCK  0xDB  ///< The full block of code page 437.
#define COLOUR 0x1E  ///< Yellow on blue.

/** The digits 0 to 9 and the colon, 5 rows of 4 columns each, a bit a column. */
static const uint8_t font[11][5] = {
    {0xF, 0x9, 0x9, 0x9, 0xF},
    {0x2, 0x6, 0x2, 0x2, 0x7},
    {0xF, 0x1, 0xF, 0x8, 0xF},
    {0xF, 0x1, 0x7, 0x1, 0xF},
    {0x9, 0x9, 0xF, 0x1, 0x1},
    {0xF, 0x8, 0xF, 0x1, 0xF},
    {0xF, 0x8, 0xF, 0x9, 0xF},
    {0xF, 0x1, 0x2, 0x4, 0x4},
    {0xF, 0x9, 0xF, 0x9, 0xF},
    {0xF, 0x9, 0xF, 0x1, 0xF},
    {0x0, 0x2, 0x0, 0x2, 0x0},
};

/** Writes @p text centred on @p row, in cells of character and colour. */
static void centre(unsigned row, const char *text)
{
    size_t length = strlen(text);

    dos64_video_write_string(row, (unsigned)(80 - length) / 2, text, length, COLOUR, 0);
}

int main(void)
{
    dos64_rect screen = {0, 0, 24, 79};
    int        last   = -1;

    // The cursor hidden, its shape kept to put back, and the screen cleared in the clock's colours.
    unsigned cursor_row, cursor_column, shape;

    dos64_video_get_cursor(0, &cursor_row, &cursor_column, &shape);
    dos64_video_cursor_shape(0, 0, 1);
    dos64_video_scroll(&screen, 0, COLOUR);

    while(!dos64_console_status())
    {
        dos64_time now;

        dos64_get_time(&now);

        // Drawn again only when the second changes; between, the program sleeps, which lets the processor rest.
        if(now.second == last)
        {
            dos64_sleep(50);
            continue;
        }

        last = now.second;

        // HH:MM:SS, 8 characters of 5 columns each, from column 0 of a row of cells.
        int      characters[8] = {now.hour / 10,   now.hour % 10,  10, now.minute / 10, now.minute % 10, 10,
                                  now.second / 10, now.second % 10};
        uint16_t cells[5][40];

        for(int row = 0; row < 5; row++)
            for(int c = 0; c < 8; c++)
                for(int column = 0; column < 5; column++)
                {
                    int lit = column < 4 && font[characters[c]][row] & 8 >> column;

                    cells[row][c * 5 + column] = (uint16_t)(COLOUR << 8 | (lit ? BLOCK : ' '));
                }

        // Each big character is two cells wide a column, so that it looks square: 80 cells a row.
        for(int row = 0; row < 5; row++)
        {
            uint16_t wide[80];

            for(int i = 0; i < 40; i++) wide[2 * i] = wide[2 * i + 1] = cells[row][i];

            dos64_video_write_cells((unsigned)(7 + row), 0, wide, 80);
        }

        // The date, the zone and UTC, and the clock since start-up.
        dos64_time_zone zone = {.size = sizeof(zone)};
        char            text[80];
        int64_t         utc = dos64_get_utc() / 1000000;

        dos64_time_zone_info(&zone);
        snprintf(text, sizeof(text), "%04u-%02u-%02u, %s (%s, UTC%+d:%02d)", now.year, now.month, now.day, zone.name,
                 zone.abbreviation, zone.offset / 3600, (zone.offset < 0 ? -zone.offset : zone.offset) / 60 % 60);
        centre(14, text);
        snprintf(text, sizeof(text), "UTC %02lld:%02lld:%02lld, up for %lld seconds", (long long)(utc / 3600 % 24),
                 (long long)(utc / 60 % 60), (long long)(utc % 60), (long long)(dos64_ticks() / 1000));
        centre(16, text);
        centre(23, "Press a key to end");
    }

    dos64_console_read(0);
    dos64_video_scroll(&screen, 0, 0x07);
    dos64_video_cursor_shape(shape >> 8, shape & 0xFF, 0);
    dos64_video_set_cursor(0, 0, 0);

    return 0;
}