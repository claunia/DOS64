// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file life.c
 * @brief Conway's game of life in VGA's 320 by 200 mode of 256 colours, its cells set with the mouse, after the game of
 * life that CodeView's tutorial debugged.
 *
 * The board is 80 by 46 cells of 4 by 4 pixels, its edges joined. Each generation, a live cell with two or three live
 * neighbours lives on, a dead one with exactly three comes alive, and every other cell dies or stays dead. It starts
 * with gliders and an R-pentomino. The left button sets cells and the right one clears them, dragged across the board;
 * Space stops and starts the generations, N steps one while stopped, C clears the board, R fills it at random, and Esc
 * ends.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#define COLUMNS 80
#define ROWS    46
#define CELL    4   ///< Pixels a cell takes each way, the cell itself one less.
#define TOP     16  ///< The board's first pixel row, below two rows of text.

static uint8_t *screen;  ///< The mapped screen: a byte a pixel, pitch bytes a row.
static uint32_t pitch;
static uint8_t  board[ROWS][COLUMNS], next[ROWS][COLUMNS];

/** Draws cell @p row, @p column: green when alive, dark grey when dead. */
static void draw_cell(int row, int column)
{
    uint8_t colour = board[row][column] ? 10 : 19;

    for(int y = 0; y < CELL - 1; y++)
        memset(screen + (size_t)(TOP + row * CELL + y) * pitch + column * CELL, colour, CELL - 1);
}

static void draw_board(void)
{
    for(int row = 0; row < ROWS; row++)
        for(int column = 0; column < COLUMNS; column++) draw_cell(row, column);
}

/** Live neighbours of a cell, the board's edges joined to the opposite ones. */
static int neighbours(int row, int column)
{
    int count = 0;

    for(int dy = -1; dy <= 1; dy++)
        for(int dx = -1; dx <= 1; dx++)
            if(dx || dy) count += board[(row + dy + ROWS) % ROWS][(column + dx + COLUMNS) % COLUMNS];

    return count;
}

/** The next generation, worked out in a second board and copied back; only the cells that changed are drawn. */
static int generation(void)
{
    int alive = 0;

    for(int row = 0; row < ROWS; row++)
        for(int column = 0; column < COLUMNS; column++)
        {
            int n = neighbours(row, column);

            next[row][column] = (uint8_t)(n == 3 || (n == 2 && board[row][column]));
            alive += next[row][column];
        }

    for(int row = 0; row < ROWS; row++)
        for(int column = 0; column < COLUMNS; column++)
            if(next[row][column] != board[row][column])
            {
                board[row][column] = next[row][column];
                draw_cell(row, column);
            }

    return alive;
}

/** Sets the cells of a pattern given as rows of text, 'O' for a live cell, from @p row, @p column. */
static void pattern(int row, int column, const char *const *lines, int count)
{
    for(int y = 0; y < count; y++)
        for(int x = 0; lines[y][x]; x++)
            if(lines[y][x] == 'O') board[(row + y) % ROWS][(column + x) % COLUMNS] = 1;
}

/** The two rows of text above the board: what the keys do, and the generation with its live cells. */
static void status(unsigned generations, int alive, int running)
{
    char line[41];

    static const char keys[] = " LIFE  Space N C R  Esc ends; mouse sets";

    dos64_video_write_string(0, 0, keys, sizeof(keys) - 1, 15, 0);
    snprintf(line, sizeof(line), " Generation %-6u live %-5d %-8s", generations, alive,
             running ? "running" : "stopped");
    dos64_video_write_string(1, 0, line, strlen(line), 14, 0);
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

    static const char *const glider[]    = {".O.", "..O", "OOO"};
    static const char *const pentomino[] = {".OO", "OO.", ".O."};

    pattern(4, 4, glider, 3);
    pattern(4, 20, glider, 3);
    pattern(30, 8, glider, 3);
    pattern(20, 50, pentomino, 3);
    draw_board();

    // The mouse's pointer, which the console draws over the mode's pixels; in 320-pixel modes it counts 640 across.
    int mouse = dos64_mouse_reset() > 0;

    if(mouse) dos64_mouse_show();

    unsigned generations = 0;
    int      running = 1, alive = 0, step = 0;

    for(int row = 0; row < ROWS; row++)
        for(int column = 0; column < COLUMNS; column++) alive += board[row][column];

    for(;;)
    {
        status(generations, alive, running);

        int64_t key = dos64_keyboard_read();

        if(key >= 0)
        {
            int c = key & 0xFF;

            if(c == 27) break;

            if(c == ' ') running = !running;

            if(c == 'n' || c == 'N') step = 1;

            if(c == 'c' || c == 'C' || c == 'r' || c == 'R')
            {
                alive = 0;

                for(int row = 0; row < ROWS; row++)
                    for(int column = 0; column < COLUMNS; column++)
                    {
                        board[row][column] = (uint8_t)((c == 'r' || c == 'R') && rand() % 4 == 0);
                        alive += board[row][column];
                    }

                generations = 0;
                draw_board();
            }
        }

        // A button held over the board sets (left) or clears (right) the cell under the pointer.
        dos64_mouse_status mouse_at;

        if(mouse && dos64_mouse_get_status(&mouse_at) >= 0 && mouse_at.buttons & (DOS64_MOUSE_LEFT | DOS64_MOUSE_RIGHT))
        {
            int row = (mouse_at.y - TOP) / CELL, column = mouse_at.x / 2 / CELL;

            if(mouse_at.y >= TOP && row < ROWS && column < COLUMNS)
            {
                uint8_t value = mouse_at.buttons & DOS64_MOUSE_LEFT ? 1 : 0;

                if(board[row][column] != value)
                {
                    board[row][column] = value;
                    alive += value ? 1 : -1;
                    dos64_mouse_hide();
                    draw_cell(row, column);
                    dos64_mouse_show();
                }
            }
        }

        if(running || step)
        {
            if(mouse) dos64_mouse_hide();

            alive = generation();
            generations++;
            step = 0;

            if(mouse) dos64_mouse_show();
        }

        // A generation a frame, at most: the retrace paces the game.
        dos64_video_wait_retrace();
    }

    if(mouse) dos64_mouse_reset();

    dos64_video_set_mode(old.number, 0);

    return 0;
}