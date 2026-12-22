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
 * @file display.c
 * @brief RBASIC's console shown on DOS64's screen: text pages as text, graphics pages on surfaces (D328).
 *
 * The console (screen/text.h) and the graphics (graphics/gfx.h) keep the screen in memory, as QBasic kept it in the
 * VGA's. Showing it copies the visible page onto DOS64's mapped screen: in SCREEN 0, the cells, a character and an
 * attribute each as at B800h, in DOS64's text mode of the console's columns and rows, blinking on, the cursor where
 * and as LOCATE put it; in the graphics modes, the attributes, a byte a pixel (D021), in DOS64's mode of the same
 * resolution, whose palette registers are made to name the DAC's first entries and the DAC to hold rbg_rgb()'s
 * colours. SCREEN 10's blinking colours change phase twice a second. SCREEN 0's attributes take their colours in the
 * same way, so that PALETTE changes them.
 */

#include "dos64/host.h"

#include <dos64.h>
#include <string.h>

#define SHOW_MS  16   ///< A sixtieth of a second, about: how often a running program's screen is shown again.
#define BLINK_MS 500  ///< SCREEN 10's blinking phase.

/** DOS64's mode for a QBasic graphics mode: its resolution, its bits a pixel. */
static unsigned dos64_mode(int screen)
{
    switch(screen)
    {
        case 1:
            return DOS64_VIDEO_CGA_320X200;
        case 2:
            return DOS64_VIDEO_CGA_640X200;
        case 7:
            return DOS64_VIDEO_EGA_320X200;
        case 8:
            return DOS64_VIDEO_EGA_640X200;
        case 9:
        case 10:
            return DOS64_VIDEO_EGA_640X350;
        case 11:
            return DOS64_VIDEO_VGA_640X480X2;
        case 12:
            return DOS64_VIDEO_VGA_640X480;
        default:
            return DOS64_VIDEO_VGA_320X200;
    }
}

/** Makes the 16 palette registers name the DAC's first entries, which then take rbg_rgb()'s colours. */
static void name_dac_entries(rbd_host *h)
{
    uint8_t registers[17];

    for(int i = 0; i < 16; i++) registers[i] = (uint8_t)i;

    registers[16] = 0;
    dos64_video_set_palette(registers);
    memset(h->rgb, 0xFF, sizeof(h->rgb));
}

/** Gives the DAC's first entries the colours of the screen's attributes that changed since they were last given. */
static void give_colours(rbd_host *h, const rbg_screen *g, int attributes, bool blink)
{
    for(int i = 0; i < attributes; i++)
    {
        uint32_t rgb = rbg_rgb(g, i, blink);

        if(rgb == h->rgb[i]) continue;

        dos64_rgb colour = {(uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb};

        dos64_video_set_dac((unsigned)i, 1, &colour);
        h->rgb[i] = rgb;
    }
}

/** Sets DOS64's mode for what the console shows, and maps its screen. */
static bool set_mode(rbd_host *h, const rbs_console *c)
{
    dos64_video_map map;

    h->map = NULL;

    if(c->mode == 0)
    {
        if(dos64_video_set_mode(c->cols == 40 ? DOS64_VIDEO_TEXT_40X25 : DOS64_VIDEO_TEXT_80X25, 0) < 0) return false;

        // 43 and 50 rows: DOS64 has them in 80 columns; in 40 the first 25 are shown.
        if(c->rows != 25) dos64_video_text_rows((unsigned)c->rows);

        dos64_video_blink(1);
        name_dac_entries(h);
    }
    else
    {
        if(dos64_video_set_mode(dos64_mode(c->mode), 0) < 0) return false;

        // Each attribute takes the DAC's entry of its number, which the palette gives its colour.
        if(c->gfx->mode->attributes < 256)
            name_dac_entries(h);
        else
            memset(h->rgb, 0xFF, sizeof(h->rgb));

        h->graphics_used = true;
    }

    if(dos64_video_map_screen(&map) < 0) return false;

    h->map        = map.address;
    h->pitch      = map.pitch;
    h->shown_mode = c->mode;
    h->shown_cols = c->cols;
    h->shown_rows = c->rows;
    return true;
}

/** The cursor's scan lines, in sixteenths of the cell: LOCATE's, which are a CGA's eighths when they are under 8. */
static void cursor_shape(const rbs_console *c, unsigned *first, unsigned *last)
{
    int start = c->cursor_start, stop = c->cursor_stop;

    if(c->editing && c->insert)
    {
        start = 0;
        stop  = 15;
    }
    else if(start < 8 && stop < 8)
    {
        start = start * 2;
        stop  = stop * 2 + 1;
    }

    *first = (unsigned)(start > 15 ? 15 : start);
    *last  = (unsigned)(stop > 15 ? 15 : stop);
}

static void show_text(rbd_host *h, const rbs_console *c)
{
    const uint8_t   *cells = rbs_visible_cells(c);
    int              rows  = c->rows;
    dos64_video_mode mode;

    if(dos64_video_get_mode(&mode) >= 0 && mode.rows < rows) rows = mode.rows;

    // The cells are as DOS64's text screen keeps them: character, then attribute.
    for(int r = 0; r < rows; r++)
        memcpy((uint8_t *)h->map + (size_t)r * h->pitch, cells + (size_t)r * c->cols * 2, (size_t)c->cols * 2);

    int      row, col;
    bool     visible;
    unsigned first, last;

    rbs_cursor(c, &row, &col, &visible);

    if(col > c->cols) col = c->cols;

    // SCREEN 0's 16 attributes take PALETTE's colours.
    give_colours(h, c->gfx, 16, false);

    cursor_shape(c, &first, &last);
    dos64_video_set_cursor((unsigned)(row - 1), (unsigned)(col - 1), 0);
    dos64_video_cursor_shape(first, last, !visible);
}

static void show_graphics(rbd_host *h, const rbs_console *c)
{
    const rbg_screen *g     = c->gfx;
    const rbg_mode   *m     = g->mode;
    bool              blink = m->colors == RBG_COLORS_MONO && dos64_ticks() / BLINK_MS % 2;

    give_colours(h, g, m->attributes, blink);

    const uint8_t *page = g->page[g->visual_page];

    if(!page) return;

    for(int y = 0; y < m->height; y++)
        memcpy((uint8_t *)h->map + (size_t)y * h->pitch, page + (size_t)y * m->width, (size_t)m->width);
}

void rbd_show(rbd_host *h)
{
    const rbs_console *c = h->console;

    if(!c) return;

    h->last_show = dos64_ticks();

    if((h->shown_mode != c->mode || h->shown_cols != c->cols || h->shown_rows != c->rows || !h->map) && !set_mode(h, c))
        return;

    if(c->mode == 0)
        show_text(h, c);
    else
        show_graphics(h, c);

    dos64_video_present(NULL);
}

void rbd_refresh(rbd_host *h)
{
    if(dos64_ticks() - h->last_show >= SHOW_MS) rbd_show(h);
}

void rbd_poll(rbd_host *h)
{
    // A tick is a syscall: looked at once every 64 statements, which also lets DOS64 notice Ctrl+Break.
    if(++h->polls % 64 == 0) rbd_refresh(h);
}

void rbd_attach(rbd_host *h, rbs_console *c)
{
    dos64_video_mode mode;

    h->console = c;

    if(dos64_video_get_mode(&mode) < 0 || mode.graphics || mode.columns != c->cols || mode.rows != c->rows) return;

    // QBasic's output screen starts with what DOS showed, and the cursor where it was.
    uint16_t cells[80];

    for(int r = 0; r < c->rows; r++)
    {
        if(dos64_video_read_cells((unsigned)r, 0, cells, (size_t)c->cols) < 0) return;

        for(int col = 0; col < c->cols; col++)
        {
            c->vram[((size_t)r * c->cols + col) * 2]     = (uint8_t)cells[col];
            c->vram[((size_t)r * c->cols + col) * 2 + 1] = (uint8_t)(cells[col] >> 8);
        }
    }

    unsigned row, col;

    if(dos64_video_get_cursor(0, &row, &col, NULL) >= 0)
    {
        c->cursor_row[0] = (int)row + 1;
        c->cursor_col[0] = (int)col + 1;
    }

    // DOS64's text mode is already the console's: it is only mapped.
    dos64_video_map map;

    if(dos64_video_map_screen(&map) < 0) return;

    h->map        = map.address;
    h->pitch      = map.pitch;
    h->shown_mode = 0;
    h->shown_cols = c->cols;
    h->shown_rows = c->rows;
    dos64_video_blink(1);
    name_dac_entries(h);
}

void rbd_end(rbd_host *h)
{
    const rbs_console *c = h->console;

    rbd_show(h);
    dos64_beep(0, 0);

    if(c && c->mode != 0)
        // A graphics mode gives way to the text screen DOS64 had.
        dos64_video_save_restore(h->saved, 0);
    else if(c)
        // The text screen stays as the program left it, the cursor where it was, shown as DOS shows it.
        dos64_video_cursor_shape(14, 15, 0);

    h->console = NULL;
}

_Noreturn void rbd_stop(rbd_host *h)
{
    rbd_end(h);
    dos64_exit(0);
}