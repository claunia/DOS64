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
 * @brief The text-mode user interface: the screen, events, drawing and the colour themes.
 */

#include <base/string.h>

#include <tui/tui.h>

// MS-DOS 6's EDIT and ScanDisk: grey menus and dialogs, a blue desktop, a cyan status bar.
const tui_theme tui_theme_dos = {.desktop              = 0x17,
                                 .menu_bar             = 0x70,
                                 .menu_hotkey          = 0x7F,
                                 .menu_selected        = 0x07,
                                 .menu_selected_hotkey = 0x0F,
                                 .menu_disabled        = 0x78,
                                 .dialog               = 0x70,
                                 .dialog_hotkey        = 0x7F,
                                 .dialog_title         = 0x70,
                                 .button               = 0x70,
                                 .button_hotkey        = 0x7F,
                                 .button_focused       = 0x7F,
                                 .field                = 0x07,
                                 .field_focused        = 0x0F,
                                 .list                 = 0x70,
                                 .list_selected        = 0x07,
                                 .progress             = 0x78,
                                 .progress_done        = 0x71,
                                 .status               = 0x30,
                                 .status_hotkey        = 0x3F,
                                 .shadow               = 0x08,
                                 .error                = 0x4F,
                                 .error_hotkey         = 0x4E};

const tui_theme tui_theme_mono = {.desktop              = 0x07,
                                  .menu_bar             = 0x70,
                                  .menu_hotkey          = 0x70,
                                  .menu_selected        = 0x07,
                                  .menu_selected_hotkey = 0x0F,
                                  .menu_disabled        = 0x70,
                                  .dialog               = 0x70,
                                  .dialog_hotkey        = 0x70,
                                  .dialog_title         = 0x70,
                                  .button               = 0x70,
                                  .button_hotkey        = 0x70,
                                  .button_focused       = 0x07,
                                  .field                = 0x07,
                                  .field_focused        = 0x0F,
                                  .list                 = 0x70,
                                  .list_selected        = 0x07,
                                  .progress             = 0x70,
                                  .progress_done        = 0x07,
                                  .status               = 0x70,
                                  .status_hotkey        = 0x70,
                                  .shadow               = 0x07,
                                  .error                = 0x70,
                                  .error_hotkey         = 0x70};

bool tui_open(tui_screen *screen, unsigned columns, unsigned rows, const tui_backend *backend, const tui_theme *theme)
{
    base_memset(screen, 0, sizeof(*screen));

    screen->columns = columns;
    screen->rows    = rows;
    screen->backend = *backend;
    screen->theme   = theme ? theme : &tui_theme_dos;
    screen->cells   = backend->allocate((size_t)columns * rows * sizeof(uint16_t));

    if(!screen->cells) return false;

    for(size_t i = 0; i < (size_t)columns * rows; i++) screen->cells[i] = ' ' | 0x07 << 8;

    screen->dirty_top    = 0;
    screen->dirty_bottom = (int)rows - 1;
    return true;
}

void tui_close(tui_screen *screen)
{
    if(screen->cells) screen->backend.free(screen->cells);

    screen->cells = NULL;
}

static void touch(tui_screen *screen, int top, int bottom)
{
    if(top < 0) top = 0;
    if(bottom >= (int)screen->rows) bottom = (int)screen->rows - 1;
    if(top > bottom) return;

    if(screen->dirty_top > screen->dirty_bottom)
    {
        screen->dirty_top    = top;
        screen->dirty_bottom = bottom;
        return;
    }

    if(top < screen->dirty_top) screen->dirty_top = top;
    if(bottom > screen->dirty_bottom) screen->dirty_bottom = bottom;
}

void tui_flush(tui_screen *screen)
{
    if(screen->dirty_top > screen->dirty_bottom) return;

    screen->backend.present(screen->backend.context, screen->cells, screen->columns, (unsigned)screen->dirty_top,
                            (unsigned)(screen->dirty_bottom - screen->dirty_top + 1));
    screen->dirty_top    = 1;
    screen->dirty_bottom = 0;
}

bool tui_event_next(tui_screen *screen, tui_event *event, bool wait)
{
    tui_flush(screen);

    base_memset(event, 0, sizeof(*event));
    return screen->backend.next_event(screen->backend.context, event, wait);
}

// ----- Drawing

void tui_put(tui_screen *screen, int row, int column, uint8_t character, uint8_t attribute)
{
    if(row < 0 || column < 0 || row >= (int)screen->rows || column >= (int)screen->columns) return;

    screen->cells[(size_t)row * screen->columns + (size_t)column] = (uint16_t)(character | attribute << 8);
    touch(screen, row, row);
}

void tui_fill(tui_screen *screen, tui_rect rect, uint8_t character, uint8_t attribute)
{
    for(int r = 0; r < rect.rows; r++)
        for(int c = 0; c < rect.columns; c++) tui_put(screen, rect.row + r, rect.column + c, character, attribute);
}

int tui_text(tui_screen *screen, int row, int column, int width, const char *text, uint8_t attribute, bool pad)
{
    int n = 0;

    for(; text[n] && n < width; n++) tui_put(screen, row, column + n, (uint8_t)text[n], attribute);

    for(int i = n; pad && i < width; i++) tui_put(screen, row, column + i, ' ', attribute);

    return n;
}

int tui_label(tui_screen *screen, int row, int column, const char *label, uint8_t attribute, uint8_t hot_attribute)
{
    int  n   = 0;
    bool hot = false;

    for(const char *p = label; *p; p++)
    {
        if(*p == '&' && p[1] && !hot)
        {
            if(p[1] == '&')
            {
                tui_put(screen, row, column + n++, '&', attribute);
                p++;
                continue;
            }

            hot = true;
            tui_put(screen, row, column + n++, (uint8_t)p[1], hot_attribute);
            p++;
            continue;
        }

        tui_put(screen, row, column + n++, (uint8_t)*p, attribute);
    }

    return n;
}

int tui_label_width(const char *label)
{
    int n = 0;

    for(const char *p = label; *p; p++, n++)
        if(*p == '&' && p[1]) p++;

    return n;
}

char tui_label_hotkey(const char *label)
{
    for(const char *p = label; *p; p++)
        if(*p == '&' && p[1])
        {
            if(p[1] == '&')
            {
                p++;
                continue;
            }

            char c = p[1];

            return c >= 'a' && c <= 'z' ? (char)(c - 32) : c;
        }

    return 0;
}

uint8_t tui_line(const tui_screen *screen, uint8_t character)
{
    return screen->backend.lines && character >= 0xB0 && character <= 0xDF ? screen->backend.lines[character - 0xB0]
                                                                           : character;
}

void tui_frame(tui_screen *screen, tui_rect rect, uint8_t attribute, bool double_line, const char *title,
               uint8_t title_attribute)
{
    // Code page 437's line drawing characters, as the screen shows them.
    uint8_t corner_tl = tui_line(screen, double_line ? 0xC9 : 0xDA),
            corner_tr = tui_line(screen, double_line ? 0xBB : 0xBF);
    uint8_t corner_bl = tui_line(screen, double_line ? 0xC8 : 0xC0),
            corner_br = tui_line(screen, double_line ? 0xBC : 0xD9);
    uint8_t across = tui_line(screen, double_line ? 0xCD : 0xC4), down = tui_line(screen, double_line ? 0xBA : 0xB3);
    int     bottom = rect.row + rect.rows - 1, right = rect.column + rect.columns - 1;

    for(int c = rect.column + 1; c < right; c++)
    {
        tui_put(screen, rect.row, c, across, attribute);
        tui_put(screen, bottom, c, across, attribute);
    }

    for(int r = rect.row + 1; r < bottom; r++)
    {
        tui_put(screen, r, rect.column, down, attribute);
        tui_put(screen, r, right, down, attribute);
    }

    tui_put(screen, rect.row, rect.column, corner_tl, attribute);
    tui_put(screen, rect.row, right, corner_tr, attribute);
    tui_put(screen, bottom, rect.column, corner_bl, attribute);
    tui_put(screen, bottom, right, corner_br, attribute);

    if(!title || !*title) return;

    int width = (int)base_strlen(title) + 2;

    if(width > rect.columns - 2) width = rect.columns - 2;

    int at = rect.column + (rect.columns - width) / 2;

    tui_put(screen, rect.row, at, ' ', title_attribute);
    tui_text(screen, rect.row, at + 1, width - 2, title, title_attribute, false);
    tui_put(screen, rect.row, at + width - 1, ' ', title_attribute);
}

void tui_shadow(tui_screen *screen, tui_rect rect)
{
    uint8_t shade = screen->theme->shadow;

    // Two columns to the right, from the second row down, and one row below, from the third column on.
    for(int r = rect.row + 1; r <= rect.row + rect.rows; r++)
        for(int c = rect.column + rect.columns; c < rect.column + rect.columns + 2; c++)
            if(r >= 0 && c >= 0 && r < (int)screen->rows && c < (int)screen->columns)
                tui_put(screen, r, c, (uint8_t)screen->cells[(size_t)r * screen->columns + (size_t)c], shade);

    int r = rect.row + rect.rows;

    for(int c = rect.column + 2; c < rect.column + rect.columns; c++)
        if(r >= 0 && c >= 0 && r < (int)screen->rows && c < (int)screen->columns)
            tui_put(screen, r, c, (uint8_t)screen->cells[(size_t)r * screen->columns + (size_t)c], shade);
}

uint16_t *tui_save(tui_screen *screen, tui_rect rect)
{
    uint16_t *saved = screen->backend.allocate((size_t)rect.rows * rect.columns * sizeof(uint16_t));

    if(!saved) return NULL;

    for(int r = 0; r < rect.rows; r++)
        for(int c = 0; c < rect.columns; c++)
        {
            int row = rect.row + r, column = rect.column + c;

            saved[r * rect.columns + c] =
                row >= 0 && column >= 0 && row < (int)screen->rows && column < (int)screen->columns
                    ? screen->cells[(size_t)row * screen->columns + (size_t)column]
                    : 0;
        }

    return saved;
}

void tui_restore(tui_screen *screen, tui_rect rect, uint16_t *saved)
{
    if(!saved) return;

    for(int r = 0; r < rect.rows; r++)
        for(int c = 0; c < rect.columns; c++)
        {
            uint16_t cell = saved[r * rect.columns + c];

            tui_put(screen, rect.row + r, rect.column + c, (uint8_t)cell, (uint8_t)(cell >> 8));
        }

    screen->backend.free(saved);
}

void tui_status(tui_screen *screen, const char *text)
{
    int row = (int)screen->rows - 1;

    tui_fill(screen, (tui_rect){row, 0, 1, (int)screen->columns}, ' ', screen->theme->status);
    tui_label(screen, row, 1, text, screen->theme->status, screen->theme->status_hotkey);
}