// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file screen.c
 * @brief The text screen: a grid of character cells drawn on the framebuffer.
 *
 * The cells are drawn at the largest integer scale that fits, centred, with a black border. A copy of what is on the
 * framebuffer lets screen_flush() redraw only the cells that changed.
 */

#include <base/string.h>

#include "arch/cpu.h"
#include "console/screen.h"
#include "core/work.h"
#include "dev/font.h"
#include "dev/framebuffer.h"
#include "dev/timer.h"

#define FLUSH_INTERVAL 16  ///< Milliseconds between batched redraws.
#define CELL_WIDTH     8
#define MAX_SCALE      8
#define NOT_DRAWN      0xFFFFFFFFU
#define CURSOR_BLINK   229  ///< Milliseconds between cursor blinks, as on VGA.
#define TEXT_BLINK     457  ///< Milliseconds between blinking text phases, as on VGA.

/// Bits of a cell's appearance above the character and attribute.
#define LOOK_CURSOR 0x10000U  ///< The cursor is drawn over the cell.
#define LOOK_HIDDEN 0x20000U  ///< Blinking text in its off phase: only the background shows.

/// VGA's 16 text colours.
static const uint32_t palette[16] = {0x000000, 0x0000AA, 0x00AA00, 0x00AAAA, 0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
                                     0x555555, 0x5555FF, 0x55FF55, 0x55FFFF, 0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF};

static struct
{
    bool           ready;
    uint32_t       rows;
    uint32_t       cell_height;
    const uint8_t *font;  ///< 256 glyphs of cell_height rows.
    uint32_t       scale;
    uint32_t       origin_x;
    uint32_t       origin_y;
    uint32_t       colors[16];  ///< The palette in the framebuffer's pixel format.
    uint8_t        attribute;
    uint32_t       cursor_column;
    uint32_t       cursor_row;
    uint8_t        cursor_start;
    uint8_t        cursor_end;
    bool           cursor_hidden;
    bool           blink;
    volatile bool  cursor_phase;  ///< True while the blinking cursor is shown.
    volatile bool  text_phase;    ///< True while blinking text is shown.
    volatile bool  dirty;
    volatile bool  flush_queued;
} screen;

static uint16_t cells[SCREEN_MAX_ROWS * SCREEN_COLUMNS];
static uint32_t drawn[SCREEN_MAX_ROWS * SCREEN_COLUMNS];  ///< What each cell on the framebuffer shows, or NOT_DRAWN.

uint32_t screen_columns(void) { return SCREEN_COLUMNS; }

uint32_t screen_rows(void) { return screen.rows; }

/** Chooses the scale and position of the text area for the current number of rows, and blanks the border. */
static void layout(void)
{
    uint32_t width  = SCREEN_COLUMNS * CELL_WIDTH;
    uint32_t height = screen.rows * screen.cell_height;
    uint32_t sx     = framebuffer_width() / width;
    uint32_t sy     = framebuffer_height() / height;

    screen.scale = sx < sy ? sx : sy;

    if(screen.scale < 1) screen.scale = 1;
    if(screen.scale > MAX_SCALE) screen.scale = MAX_SCALE;

    screen.origin_x = framebuffer_width() > width * screen.scale ? (framebuffer_width() - width * screen.scale) / 2 : 0;
    screen.origin_y =
        framebuffer_height() > height * screen.scale ? (framebuffer_height() - height * screen.scale) / 2 : 0;

    framebuffer_fill(0, 0, framebuffer_width(), framebuffer_height(), 0x000000);

    for(uint32_t i = 0; i < SCREEN_MAX_ROWS * SCREEN_COLUMNS; i++) drawn[i] = NOT_DRAWN;
}

static void mark_dirty(void) { screen.dirty = true; }

static void flush_work(void *argument)
{
    (void)argument;
    screen.flush_queued = false;
    screen_flush();
}

static void on_tick(uint64_t ticks)
{
    if(ticks % CURSOR_BLINK == 0)
    {
        screen.cursor_phase = !screen.cursor_phase;
        screen.dirty        = true;
    }

    if(ticks % TEXT_BLINK == 0)
    {
        screen.text_phase = !screen.text_phase;
        screen.dirty      = screen.dirty || screen.blink;
    }

    if(ticks % FLUSH_INTERVAL || !screen.dirty || screen.flush_queued) return;

    screen.flush_queued = work_defer(flush_work, NULL);
}

bool screen_set_rows(uint32_t rows)
{
    if(rows != 25 && rows != 43 && rows != 50) return false;

    screen.rows        = rows;
    screen.cell_height = rows == 25 ? 16 : 8;
    screen.font        = rows == 25 ? &font_cp437_8x16[0][0] : &font_cp437_8x8[0][0];

    layout();
    screen_clear(screen.attribute);

    return true;
}

bool screen_init(void)
{
    if(!framebuffer_available()) return false;

    screen.rows         = 25;
    screen.cursor_start = 13;
    screen.cursor_end   = 14;
    screen.blink        = true;
    screen.cursor_phase = true;
    screen.text_phase   = true;
    screen.cell_height  = 16;
    screen.font         = &font_cp437_8x16[0][0];

    for(int i = 0; i < 16; i++) screen.colors[i] = framebuffer_color(palette[i]);

    layout();
    screen_clear(SCREEN_DEFAULT_ATTRIBUTE);
    screen.attribute = SCREEN_DEFAULT_ATTRIBUTE;
    screen.ready     = true;
    timer_on_tick(on_tick);
    screen_flush();

    return true;
}

void screen_put(uint32_t column, uint32_t row, uint8_t character, uint8_t attribute)
{
    if(column >= SCREEN_COLUMNS || row >= screen.rows) return;

    cells[row * SCREEN_COLUMNS + column] = (uint16_t)(character | attribute << 8);
    mark_dirty();
}

uint16_t screen_get(uint32_t column, uint32_t row)
{
    if(column >= SCREEN_COLUMNS || row >= screen.rows) return 0;

    return cells[row * SCREEN_COLUMNS + column];
}

void screen_clear(uint8_t attribute)
{
    for(uint32_t i = 0; i < SCREEN_MAX_ROWS * SCREEN_COLUMNS; i++) cells[i] = (uint16_t)(' ' | attribute << 8);

    screen.cursor_column = 0;
    screen.cursor_row    = 0;
    mark_dirty();
}

void screen_scroll(uint32_t left, uint32_t top, uint32_t right, uint32_t bottom, int lines, uint8_t attribute)
{
    if(right >= SCREEN_COLUMNS) right = SCREEN_COLUMNS - 1;
    if(bottom >= screen.rows) bottom = screen.rows - 1;
    if(left > right || top > bottom) return;

    uint32_t height = bottom - top + 1;
    uint32_t count  = (uint32_t)(lines < 0 ? -lines : lines);
    uint32_t width  = right - left + 1;
    uint16_t blank  = (uint16_t)(' ' | attribute << 8);

    if(count == 0 || count > height) count = height;

    for(uint32_t i = 0; i < height; i++)
    {
        // Scrolling up copies downwards through the window, scrolling down upwards, so nothing is overwritten early.
        uint32_t row    = lines < 0 ? bottom - i : top + i;
        uint32_t source = lines < 0 ? row - count : row + count;
        bool     inside = i + count < height;  // Rows near the far end are blanked

        for(uint32_t c = 0; c < width; c++)
            cells[row * SCREEN_COLUMNS + left + c] = inside ? cells[source * SCREEN_COLUMNS + left + c] : blank;
    }

    mark_dirty();
}

void screen_set_attribute(uint8_t attribute) { screen.attribute = attribute; }

uint8_t screen_attribute(void) { return screen.attribute; }

void screen_set_cursor(uint32_t column, uint32_t row)
{
    screen.cursor_column = column < SCREEN_COLUMNS ? column : SCREEN_COLUMNS - 1;
    screen.cursor_row    = row < screen.rows ? row : screen.rows - 1;
    mark_dirty();
}

void screen_get_cursor(uint32_t *column, uint32_t *row)
{
    *column = screen.cursor_column;
    *row    = screen.cursor_row;
}

static void new_line(void)
{
    screen.cursor_column = 0;

    if(++screen.cursor_row >= screen.rows)
    {
        screen.cursor_row = screen.rows - 1;
        screen_scroll(0, 0, SCREEN_COLUMNS - 1, screen.rows - 1, 1, screen.attribute);
    }
}

void screen_write(const char *text, size_t length)
{
    for(size_t i = 0; i < length; i++)
    {
        unsigned char c = (unsigned char)text[i];

        switch(c)
        {
            case '\r':
                screen.cursor_column = 0;
                break;
            case '\n':
                if(++screen.cursor_row >= screen.rows)
                {
                    screen.cursor_row = screen.rows - 1;
                    screen_scroll(0, 0, SCREEN_COLUMNS - 1, screen.rows - 1, 1, screen.attribute);
                }
                break;
            case '\b':
                if(screen.cursor_column) screen.cursor_column--;
                break;
            case '\a':
                break;
            default:
                screen_put(screen.cursor_column, screen.cursor_row, c, screen.attribute);

                if(++screen.cursor_column >= SCREEN_COLUMNS) new_line();
        }
    }

    mark_dirty();
}

void screen_set_cursor_shape(uint8_t start, uint8_t end)
{
    screen.cursor_hidden = start & 0x20;
    screen.cursor_start  = start & 0x1F;
    screen.cursor_end    = end & 0x1F;
    mark_dirty();
}

void screen_set_blink(bool enabled)
{
    screen.blink = enabled;
    mark_dirty();
}

/** What a cell looks like on the framebuffer: its character and attribute, the cursor and the blink phase. */
static uint32_t appearance(uint32_t column, uint32_t row)
{
    uint32_t look = cells[row * SCREEN_COLUMNS + column];

    if(screen.blink && (look & 0x8000))
    {
        look &= ~0x8000U;  // Blink bit: background colours 0 to 7 only.

        if(!screen.text_phase) look |= LOOK_HIDDEN;
    }

    if(column == screen.cursor_column && row == screen.cursor_row && !screen.cursor_hidden && screen.cursor_phase)
        look |= LOOK_CURSOR;

    return look;
}

static void draw_cell(uint32_t column, uint32_t row, uint32_t look)
{
    uint32_t       pixels[CELL_WIDTH * MAX_SCALE];
    uint8_t        character = look & 0xFF;
    uint8_t        attribute = (look >> 8) & 0xFF;
    uint32_t       fg        = screen.colors[attribute & 0x0F];
    uint32_t       bg        = screen.colors[(attribute >> 4) & 0x0F];
    const uint8_t *glyph     = screen.font + character * screen.cell_height;
    uint32_t       x         = screen.origin_x + column * CELL_WIDTH * screen.scale;
    uint32_t       y         = screen.origin_y + row * screen.cell_height * screen.scale;
    uint32_t       width     = CELL_WIDTH * screen.scale;

    // The cursor shape is given for 16-line cells.
    uint32_t cursor_from = screen.cursor_start * screen.cell_height / 16;
    uint32_t cursor_to   = screen.cursor_end * screen.cell_height / 16;

    for(uint32_t line = 0; line < screen.cell_height; line++)
    {
        uint8_t bits = look & LOOK_HIDDEN ? 0 : glyph[line];

        if((look & LOOK_CURSOR) && line >= cursor_from && line <= cursor_to) bits = 0xFF;

        for(uint32_t bit = 0; bit < CELL_WIDTH; bit++)
            for(uint32_t s = 0; s < screen.scale; s++) pixels[bit * screen.scale + s] = bits & (0x80 >> bit) ? fg : bg;

        for(uint32_t s = 0; s < screen.scale; s++)
            framebuffer_write_span(x, y + line * screen.scale + s, pixels, width);
    }
}

void screen_flush(void)
{
    if(!screen.ready) return;

    screen.dirty = false;

    for(uint32_t row = 0; row < screen.rows; row++)
        for(uint32_t column = 0; column < SCREEN_COLUMNS; column++)
        {
            uint32_t look = appearance(column, row);
            uint32_t at   = row * SCREEN_COLUMNS + column;

            if(drawn[at] == look) continue;

            draw_cell(column, row, look);
            drawn[at] = look;
        }
}