// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file screen.c
 * @brief The text-mode user interface: the screen, events, drawing and the colour themes.
 */

#include <string.h>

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
                                 .progress             = 0x1E,
                                 .progress_done        = 0x1E,
                                 .status               = 0x30,
                                 .status_hotkey        = 0x3F,
                                 .shadow               = 0x08,
                                 .error                = 0x4F,
                                 .error_hotkey         = 0x4E,
                                 .tab                  = 0x70,
                                 .tab_hotkey           = 0x7F,
                                 .tab_selected         = 0x1F,
                                 .heading              = 0x71};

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
                                  .progress             = 0x07,
                                  .progress_done        = 0x0F,
                                  .status               = 0x70,
                                  .status_hotkey        = 0x70,
                                  .shadow               = 0x07,
                                  .error                = 0x70,
                                  .error_hotkey         = 0x70,
                                  .tab                  = 0x70,
                                  .tab_hotkey           = 0x70,
                                  .tab_selected         = 0x0F,
                                  .heading              = 0x0F};

// EDIT's and RBASIC's syntax (D329), on the blue of their text: what is read most is brightest.
const uint8_t tui_syntax_colours[TUI_SYNTAX_COUNT] = {
    [TUI_SYNTAX_NAME] = 0x17,     [TUI_SYNTAX_KEYWORD] = 0x1F,  [TUI_SYNTAX_TYPE] = 0x13,
    [TUI_SYNTAX_FUNCTION] = 0x1B, [TUI_SYNTAX_OPERATOR] = 0x17, [TUI_SYNTAX_NUMBER] = 0x1A,
    [TUI_SYNTAX_STRING] = 0x1E,   [TUI_SYNTAX_COMMENT] = 0x18,  [TUI_SYNTAX_DIRECTIVE] = 0x16,
    [TUI_SYNTAX_LABEL] = 0x1D,    [TUI_SYNTAX_ERROR] = 0x1C};

const char *const tui_syntax_names[TUI_SYNTAX_COUNT] = {
    [TUI_SYNTAX_NAME] = "Names",         [TUI_SYNTAX_KEYWORD] = "Keywords",   [TUI_SYNTAX_TYPE] = "Types",
    [TUI_SYNTAX_FUNCTION] = "Functions", [TUI_SYNTAX_OPERATOR] = "Operators", [TUI_SYNTAX_NUMBER] = "Numbers",
    [TUI_SYNTAX_STRING] = "Strings",     [TUI_SYNTAX_COMMENT] = "Comments",   [TUI_SYNTAX_DIRECTIVE] = "Directives",
    [TUI_SYNTAX_LABEL] = "Labels",       [TUI_SYNTAX_ERROR] = "Errors"};

bool tui_open(tui_screen *screen, unsigned columns, unsigned rows, const tui_backend *backend, const tui_theme *theme)
{
    memset(screen, 0, sizeof(*screen));

    screen->columns = columns;
    screen->rows    = rows;
    screen->backend = *backend;
    screen->theme   = theme ? theme : &tui_theme_dos;
    screen->cells   = backend->allocate((size_t)columns * rows * sizeof(uint16_t));

    // Nothing to show without cells: tui_flush() keeps away from them.
    screen->dirty_top    = 1;
    screen->dirty_bottom = 0;

    if(!screen->cells) return false;

    for(size_t i = 0; i < (size_t)columns * rows; i++) screen->cells[i] = ' ' | 0x07 << 8;

    screen->dirty_top    = 0;
    screen->dirty_bottom = (int)rows - 1;
    return true;
}

void tui_close(tui_screen *screen)
{
    if(screen->cells) screen->backend.free(screen->cells);

    screen->cells        = NULL;
    screen->dirty_top    = 1;
    screen->dirty_bottom = 0;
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
    if(!screen->cells || screen->dirty_top > screen->dirty_bottom) return;

    screen->backend.present(screen->backend.context, screen->cells, screen->columns, (unsigned)screen->dirty_top,
                            (unsigned)(screen->dirty_bottom - screen->dirty_top + 1));
    screen->dirty_top    = 1;
    screen->dirty_bottom = 0;
}

bool tui_event_next(tui_screen *screen, tui_event *event, bool wait)
{
    tui_flush(screen);

    memset(event, 0, sizeof(*event));
    return screen->backend.next_event(screen->backend.context, event, wait);
}

void tui_cursor(tui_screen *screen, int row, int column, bool visible)
{
    if(!screen->backend.cursor) return;

    // A cell off the screen hides the cursor, as there is nowhere to show it.
    if(!visible || row < 0 || column < 0 || row >= (int)screen->rows || column >= (int)screen->columns)
    {
        screen->backend.cursor(screen->backend.context, 0, 0, TUI_CURSOR_HIDDEN);
        return;
    }

    screen->backend.cursor(screen->backend.context, (unsigned)row, (unsigned)column,
                           screen->overtype ? TUI_CURSOR_OVERTYPE : TUI_CURSOR_INSERT);
}

// ----- Drawing

bool tui_lead_byte(const tui_screen *screen, uint8_t byte)
{
    if(!screen->backend.lead_bytes) return false;

    for(const uint8_t *range = screen->backend.lead_bytes; range[0]; range += 2)
        if(byte >= range[0] && byte <= range[1]) return true;

    return false;
}

/**
 * The column where the character covering @p column of a row starts, reading the row from the left as the screen
 * does: a lead byte and a byte of 0x40 or more after it are one character in a double-byte code page (D056).
 */
static int char_start(const tui_screen *screen, const uint16_t *line, int column)
{
    int c = 0;

    while(c < column)
    {
        int length =
            tui_lead_byte(screen, (uint8_t)line[c]) && c + 1 < (int)screen->columns && (uint8_t)line[c + 1] >= 0x40 ? 2
                                                                                                                    : 1;

        if(c + length > column) return c;

        c += length;
    }

    return column;
}

/**
 * Writes @p count cells from @p column of a row. Half of a double-byte character left by the write, its other half
 * overwritten, becomes a blank, so that it does not join what was written into another character.
 */
static void put_cells(tui_screen *screen, int row, int column, const uint16_t *cells, int count)
{
    uint16_t *line = screen->cells + (size_t)row * screen->columns;
    int       last = column + count - 1;

    // Only a change of a character can split a pair: a shadow rewrites the same ones in other colours.
    if(screen->backend.lead_bytes && !(count == 1 && (uint8_t)line[column] == (uint8_t)cells[0]))
    {
        // Both from the row as it was: a trail byte that is a lead byte too must not pair with what follows.
        int  start = char_start(screen, line, column);
        bool split = char_start(screen, line, last) == last && last + 1 < (int)screen->columns &&
                     tui_lead_byte(screen, (uint8_t)line[last]) && (uint8_t)line[last + 1] >= 0x40;

        if(start < column) line[start] = (uint16_t)((line[start] & 0xFF00) | ' ');
        if(split) line[last + 1] = (uint16_t)((line[last + 1] & 0xFF00) | ' ');
    }

    for(int i = 0; i < count; i++) line[column + i] = cells[i];

    touch(screen, row, row);
}

void tui_put(tui_screen *screen, int row, int column, uint8_t character, uint8_t attribute)
{
    if(row < 0 || column < 0 || row >= (int)screen->rows || column >= (int)screen->columns) return;

    uint16_t cell = (uint16_t)(character | attribute << 8);

    put_cells(screen, row, column, &cell, 1);
}

void tui_put_pair(tui_screen *screen, int row, int column, uint8_t lead, uint8_t trail, uint8_t attribute)
{
    uint16_t pair[2] = {(uint16_t)(lead | attribute << 8), (uint16_t)(trail | attribute << 8)};

    if(row < 0 || column < 0 || row >= (int)screen->rows || column >= (int)screen->columns) return;

    // Half a character is not shown.
    if(column + 1 >= (int)screen->columns)
    {
        tui_put(screen, row, column, ' ', attribute);
        return;
    }

    put_cells(screen, row, column, pair, 2);
}

void tui_fill(tui_screen *screen, tui_rect rect, uint8_t character, uint8_t attribute)
{
    for(int r = 0; r < rect.rows; r++)
        for(int c = 0; c < rect.columns; c++) tui_put(screen, rect.row + r, rect.column + c, character, attribute);
}

int tui_text(tui_screen *screen, int row, int column, int width, const char *text, uint8_t attribute, bool pad)
{
    int n = 0;

    while(text[n] && n < width)
    {
        int length = tui_lead_byte(screen, (uint8_t)text[n]) && (uint8_t)text[n + 1] >= 0x40 ? 2 : 1;

        // Half a pair is not a character.
        if(n + length > width)
        {
            tui_put(screen, row, column + n++, ' ', attribute);
            break;
        }

        if(length == 2)
            tui_put_pair(screen, row, column + n, (uint8_t)text[n], (uint8_t)text[n + 1], attribute);
        else
            tui_put(screen, row, column + n, (uint8_t)text[n], attribute);

        n += length;
    }

    for(int i = n; pad && i < width; i++) tui_put(screen, row, column + i, ' ', attribute);

    return n;
}

int tui_label(tui_screen *screen, int row, int column, const char *label, uint8_t attribute, uint8_t hot_attribute)
{
    int n = 0;

    // Each character after an '&' is marked, as a status bar's keys are; "&&" is an ampersand.
    for(const char *p = label; *p; p++)
    {
        uint8_t colour = attribute;

        if(*p == '&' && p[1])
        {
            p++;

            if(*p != '&') colour = hot_attribute;
        }

        // A double-byte code page's pair, such as in a file's name, is written whole.
        if(tui_lead_byte(screen, (uint8_t)*p) && (uint8_t)p[1] >= 0x40)
        {
            tui_put_pair(screen, row, column + n, (uint8_t)p[0], (uint8_t)p[1], colour);
            n += 2;
            p++;
            continue;
        }

        tui_put(screen, row, column + n++, (uint8_t)*p, colour);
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
{ return screen->backend.glyphs && character >= 0x80 ? screen->backend.glyphs[character - 0x80] : character; }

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

    int width = (int)strlen(title) + 2;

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

/** A cell of the screen, or 0 outside it. */
static uint16_t cell_at(const tui_screen *screen, int row, int column)
{
    return row >= 0 && column >= 0 && row < (int)screen->rows && column < (int)screen->columns
               ? screen->cells[(size_t)row * screen->columns + (size_t)column]
               : 0;
}

/*
 * A saved area keeps a cell more on each side of each row: the half outside the area of a double-byte character that
 * the area cuts, which drawing over the area blanks, to be put back with it; 0 when no character is cut there.
 */

uint16_t *tui_save(tui_screen *screen, tui_rect rect)
{
    int       width = rect.columns + 2;
    uint16_t *saved = screen->backend.allocate((size_t)rect.rows * width * sizeof(uint16_t));

    if(!saved) return NULL;

    for(int r = 0; r < rect.rows; r++)
    {
        int       row  = rect.row + r;
        uint16_t *line = saved + r * width;

        for(int c = 0; c < rect.columns; c++) line[c + 1] = cell_at(screen, row, rect.column + c);

        line[0] = line[width - 1] = 0;

        if(!screen->backend.lead_bytes || row < 0 || row >= (int)screen->rows) continue;

        const uint16_t *cells = screen->cells + (size_t)row * screen->columns;
        int             right = rect.column + rect.columns;

        if(rect.column > 0 && rect.column < (int)screen->columns &&
           char_start(screen, cells, rect.column) == rect.column - 1)
            line[0] = cells[rect.column - 1];

        if(right > 0 && right < (int)screen->columns && char_start(screen, cells, right) == right - 1)
            line[width - 1] = cells[right];
    }

    return saved;
}

void tui_restore(tui_screen *screen, tui_rect rect, uint16_t *saved)
{
    if(!saved) return;

    int width = rect.columns + 2;

    // A row at a time, so that the pairs of a double-byte code page come back whole, with the halves outside the area
    // that drawing over it blanked, when they are still blank.
    for(int r = 0; r < rect.rows; r++)
    {
        int             row  = rect.row + r;
        const uint16_t *line = saved + r * width;
        int             from = 1, to = width - 1;

        if(line[0] && (uint8_t)cell_at(screen, row, rect.column - 1) == ' ') from = 0;
        if(line[width - 1] && (uint8_t)cell_at(screen, row, rect.column + rect.columns) == ' ') to = width;

        // What lies off the screen.
        if(rect.column - 1 + from < 0) from = 1 - rect.column;
        if(rect.column - 1 + to > (int)screen->columns) to = (int)screen->columns - rect.column + 1;

        if(row >= 0 && row < (int)screen->rows && from < to)
            put_cells(screen, row, rect.column - 1 + from, line + from, to - from);
    }

    screen->backend.free(saved);
}

void tui_status(tui_screen *screen, const char *text)
{
    int row = (int)screen->rows - 1;

    tui_fill(screen, (tui_rect){row, 0, 1, (int)screen->columns}, ' ', screen->theme->status);
    tui_label(screen, row, 1, text, screen->theme->status, screen->theme->status_hotkey);
}