// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file text.c
 * @brief The console's screen: SCREEN, WIDTH, COLOR, CLS, LOCATE, VIEW PRINT, the SCREEN function and PRINT (D324).
 *
 * The rules are QBasic 1.1's, measured on it: a program starts with VIEW PRINT 1 TO 24, which VIEW PRINT alone makes
 * every row; the last row can always be reached with LOCATE while the function keys' line is off; a line feed on the
 * view's last row, or below it, scrolls the view; a character in the last column leaves the cursor past it, and only
 * what is written next starts the next line, so that a line that fills the width and ends the PRINT takes one line,
 * not two, and one at the bottom of the view does not scroll it until something follows. CSRLIN and POS show such a
 * cursor where the next line will start.
 */

#include <string.h>

#include "screen/internal.h"

/** Whether a mode shows rows text rows: SCREEN 0 25, 43 or 50, SCREEN 9 and 10 25 or 43, 11 and 12 30 or 60. */
static bool rows_valid(int mode, int rows)
{
    switch(mode)
    {
        case 0:
            return rows == 25 || rows == 43 || rows == 50;
        case 9:
        case 10:
            return rows == 25 || rows == 43;
        case 11:
        case 12:
            return rows == 30 || rows == 60;
        default:
            return rows == 25;
    }
}

static void shown_cursor(const rbs_console *c, int page, int *row, int *col);

int rbs_text_color(const rbs_console *c) { return c->mode == 0 ? c->attribute : c->gfx->foreground; }

static uint8_t *text_page(rbs_console *c, int page) { return c->vram + (size_t)page * c->page_size; }

void rbs_cell_set(rbs_console *c, int row, int col, uint8_t ch, int color)
{
    if(c->mode != 0)
    {
        rbs_glyph(c, row, col, ch, color);
        return;
    }
    uint8_t *p = text_page(c, c->active_page) + ((size_t)(row - 1) * (size_t)c->cols + (size_t)(col - 1)) * 2;
    p[0]       = ch;
    p[1]       = (uint8_t)color;
}

void rbs_clear_rows(rbs_console *c, int top, int bottom)
{
    if(c->mode != 0)
    {
        rbs_gfx_clear_rows(c, top, bottom);
        return;
    }
    uint8_t *p = text_page(c, c->active_page) + (size_t)(top - 1) * (size_t)c->cols * 2;
    for(size_t i = 0; i < (size_t)(bottom - top + 1) * (size_t)c->cols; i++)
    {
        p[i * 2]     = ' ';
        p[i * 2 + 1] = c->attribute;
    }
}

void rbs_scroll(rbs_console *c)
{
    c->scrolls++;
    if(c->mode != 0)
    {
        rbs_gfx_scroll(c, c->view_top, c->view_bottom);
        return;
    }
    size_t   row = (size_t)c->cols * 2;
    uint8_t *p   = text_page(c, c->active_page) + (size_t)(c->view_top - 1) * row;
    memmove(p, p + row, (size_t)(c->view_bottom - c->view_top) * row);
    rbs_clear_rows(c, c->view_bottom, c->view_bottom);
}

void rbs_line_feed(rbs_console *c)
{
    if(RBS_ROW(c) >= c->view_bottom)
    {
        rbs_scroll(c);
        RBS_ROW(c) = c->view_bottom;
    }
    else
        RBS_ROW(c)++;
    RBS_COL(c) = 1;
}

void rbs_put(rbs_console *c, uint8_t ch)
{
    if(RBS_COL(c) > c->cols) rbs_line_feed(c);
    rbs_cell_set(c, RBS_ROW(c), RBS_COL(c), ch, rbs_text_color(c));
    RBS_COL(c)++;
}

/** Puts every page's cursor at the top left of the view. */
static void home_all(rbs_console *c)
{
    for(int i = 0; i < RBS_MAX_PAGES; i++)
    {
        c->cursor_row[i] = 1;
        c->cursor_col[i] = 1;
    }
}

static void home(rbs_console *c)
{
    RBS_ROW(c) = c->view_top;
    RBS_COL(c) = 1;
}

/** A text page's size: its cells, in whole 2 KB, as the VGA BIOS lays pages out (40 by 25's 2 KB apart). */
static size_t page_size(int cols, int rows) { return ((size_t)cols * (size_t)rows * 2 + 2047) & ~(size_t)2047; }

/** How many text pages fit: 8 of 80 by 25, 4 of 80 by 43 or 50. */
static int page_count(int cols, int rows)
{
    int pages = (int)(RBS_VRAM_SIZE / page_size(cols, rows));
    return pages > RBS_MAX_PAGES ? RBS_MAX_PAGES : pages;
}

/** SCREEN 0 in cols by rows, cleared, with its pages, COLOR 7, 0 and VIEW PRINT 1 TO rows - 1. */
static void set_text(rbs_console *c, int cols, int rows)
{
    c->mode        = 0;
    c->cols        = cols;
    c->rows        = rows;
    c->char_height = rows == 25 ? 16 : 8;
    c->page_size   = page_size(cols, rows);
    c->pages       = page_count(cols, rows);
    c->active_page = 0;
    c->visual_page = 0;
    for(size_t i = 0; i < RBS_VRAM_SIZE; i += 2)
    {
        c->vram[i]     = ' ';
        c->vram[i + 1] = 0x07;
    }
    c->view_top    = 1;
    c->view_bottom = rows - 1;
    home_all(c);
}

/** The text state of a graphics mode just set: its rows, the view, the cursors. */
static void set_graphics_text(rbs_console *c, int rows)
{
    const rbg_mode *m = c->gfx->mode;
    c->mode           = m->number;
    c->cols           = m->text_columns;
    c->rows           = rows;
    c->char_height    = m->height / rows;
    c->pages          = m->pages;
    c->active_page    = c->gfx->active_page;
    c->visual_page    = c->gfx->visual_page;
    c->view_top       = 1;
    c->view_bottom    = rows - 1;
    home_all(c);
}

void rbs_init(rbs_console *c, rbg_screen *gfx, const rbs_env *env)
{
    memset(c, 0, sizeof(*c));
    c->gfx = gfx;
    rbg_init(gfx);
    if(env != NULL) c->env = *env;
    c->foreground   = 7;
    c->attribute    = 0x07;
    c->cursor_start = 7;
    c->cursor_stop  = 7;
    set_text(c, 80, 25);
}

void rbs_free(rbs_console *c) { rbg_free(c->gfx); }

const uint8_t *rbs_visible_cells(const rbs_console *c) { return c->vram + (size_t)c->visual_page * c->page_size; }

void rbs_cursor(const rbs_console *c, int *row, int *col, bool *visible)
{
    shown_cursor(c, c->visual_page, row, col);
    *visible = c->cursor_visible || c->editing;
}

/** Changes to a graphics mode, its rows those of the screen before it when it has them. */
static int enter_graphics(rbs_console *c, int mode, long apage, long vpage, int rows)
{
    int err = rbg_screen_set(c->gfx, mode, (int)apage, (int)vpage);
    if(err) return err;
    if(!rows_valid(mode, rows)) rows = c->gfx->mode->text_rows;
    set_graphics_text(c, rows);
    rbs_key_draw(c);
    return RB_OK;
}

/**
 * Changes to SCREEN 0 in cols by rows, from any mode, or sets SCREEN 0 up again: every page cleared, COLOR 7, 0, the
 * view and the cursors reset, and the palette the text mode's.
 */
static void enter_text(rbs_console *c, int cols, int rows)
{
    if(c->mode != 0)
        rbg_screen_set(c->gfx, 0, -1, -1);
    else
        rbg_palette_reset(c->gfx);
    if(!rows_valid(0, rows)) rows = 25;
    c->foreground = 7;
    c->background = 0;
    c->border     = 0;
    c->attribute  = 0x07;
    set_text(c, cols, rows);
    rbs_key_draw(c);
}

void rbs_enter_view(rbs_console *c)
{
    if(RBS_ROW(c) <= c->view_bottom) return;
    rbs_scroll(c);
    RBS_ROW(c) = c->view_bottom;
}

int rbs_screen(rbs_console *c, long mode, long apage, long vpage)
{ return rbs_screen_switch(c, mode, -1, apage, vpage); }

int rbs_screen_switch(rbs_console *c, long mode, long colorswitch, long apage, long vpage)
{
    if(mode < -1 || apage < -1 || vpage < -1 || mode > 255 || apage > 255 || vpage > 255 || colorswitch < -1 ||
       colorswitch > 255)
        return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if(mode == -1) mode = c->mode;
    if(mode != 0)
    {
        if(rbg_mode_info((int)mode) == NULL) return RB_ERR_ILLEGAL_FUNCTION_CALL;
        if(mode == c->mode)
        {
            int err = rbg_screen_set(c->gfx, (int)mode, (int)apage, (int)vpage);
            if(err) return err;
            c->active_page = c->gfx->active_page;
            c->visual_page = c->gfx->visual_page;
            return RB_OK;
        }
        /* Checked before anything changes: the new mode's pages. */
        const rbg_mode *m = rbg_mode_info((int)mode);
        if(apage >= m->pages || vpage >= m->pages) return RB_ERR_ILLEGAL_FUNCTION_CALL;
        return enter_graphics(c, (int)mode, apage, vpage, c->rows);
    }
    /* A colour switch of 0 turns colour off, any other on, and so does leaving it out; SCREEN 0 in SCREEN 0 sets the
       text mode up again when it changes it, and changes only the pages otherwise. */
    bool off    = colorswitch == 0;
    bool change = c->mode != 0 || off != c->color_off;
    int  pages  = c->mode != 0 ? page_count(c->cols, rows_valid(0, c->rows) ? c->rows : 25) : c->pages;
    int  active = apage >= 0 ? (int)apage : change ? 0 : c->active_page;
    int  visual = vpage >= 0 ? (int)vpage : apage >= 0 ? active : change ? 0 : c->visual_page;
    if(active >= pages || visual >= pages) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if(change) enter_text(c, c->cols, c->rows);
    c->color_off   = off;
    c->active_page = active;
    c->visual_page = visual;
    return RB_OK;
}

int rbs_width(rbs_console *c, long cols, long rows)
{
    if(cols < -1 || rows < -1 || cols == 0 || rows == 0 || cols > 255 || rows > 255)
        return RB_ERR_ILLEGAL_FUNCTION_CALL;
    int want_cols = cols < 0 ? c->cols : (int)cols;
    int want_rows = rows < 0 ? c->rows : (int)rows;
    if(want_cols != 40 && want_cols != 80) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if(c->mode == 0)
    {
        if(!rows_valid(0, want_rows)) return RB_ERR_ILLEGAL_FUNCTION_CALL;
        if(want_cols == c->cols && want_rows == c->rows) return RB_OK;
        /* A new size sets the text mode up again, its palette too. */
        set_text(c, want_cols, want_rows);
        rbg_palette_reset(c->gfx);
        rbs_key_draw(c);
        return RB_OK;
    }
    /* SCREEN 10 has no 40 columns, and takes WIDTH 40 as 80. */
    if(c->mode == 10 && want_cols == 40) want_cols = 80;
    const rbg_mode *m = c->gfx->mode;
    if(want_cols == m->text_columns && rows_valid(c->mode, want_rows))
    {
        if(want_rows == c->rows) return RB_OK;
        int mode = c->mode;
        rbg_screen_set(c->gfx, 0, -1, -1);
        return enter_graphics(c, mode, -1, -1, want_rows);
    }
    /* The modes with the other width: SCREEN 1 and 2, 7 and 8, and SCREEN 9's 40 columns in SCREEN 7. */
    int other = 0;
    if(want_rows == 25)
    {
        if(c->mode == 1 && want_cols == 80) other = 2;
        if(c->mode == 2 && want_cols == 40) other = 1;
        if(c->mode == 7 && want_cols == 80) other = 8;
        if((c->mode == 8 || c->mode == 9) && want_cols == 40) other = 7;
    }
    if(other != 0) return enter_graphics(c, other, -1, -1, 25);
    if(!rows_valid(0, want_rows)) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    enter_text(c, want_cols, want_rows);
    return RB_OK;
}

int rbs_color(rbs_console *c, bool has_first, long first, bool has_second, long second, bool has_third, long third)
{
    if(c->mode != 0)
    {
        if(has_third && (c->mode != 1 || third < 0 || third > 255)) return RB_ERR_ILLEGAL_FUNCTION_CALL;
        return rbg_color(c->gfx, has_first, first, has_second, second);
    }
    if(!has_first && !has_second && !has_third) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if((has_first && (first < 0 || first > 31)) || (has_second && (second < 0 || second > 15)) ||
       (has_third && (third < 0 || third > 15)))
        return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if(has_first) c->foreground = (int)first;
    if(has_second) c->background = (int)second;
    if(has_third) c->border = (int)third;
    c->attribute = (uint8_t)(((c->foreground & 16) << 3) | ((c->background & 7) << 4) | (c->foreground & 15));
    return RB_OK;
}

/** Clears a graphics mode's whole page and puts the graphics cursor in the middle of the viewport. */
static void clear_graphics(rbs_console *c)
{
    const rbg_mode *m = c->gfx->mode;
    rbg_cls(c->gfx);
    memset(c->gfx->page[c->gfx->active_page], 0, (size_t)m->width * (size_t)m->height);
}

int rbs_cls(rbs_console *c, long n)
{
    if(n < -1 || n > 2) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if(c->mode == 0)
    {
        switch(n)
        {
            case 0:
                rbs_clear_rows(c, 1, c->rows);
                rbs_key_draw(c);
                break;
            case 1:
                /* The graphics viewport: SCREEN 0 has none. */
                return RB_OK;
            case 2:
                rbs_clear_rows(c, c->view_top, c->view_bottom);
                break;
            default:
                rbs_clear_rows(c, c->view_top, c->view_bottom);
                rbs_key_draw(c);
                break;
        }
        home(c);
        return RB_OK;
    }
    switch(n)
    {
        case 0:
            clear_graphics(c);
            rbs_key_draw(c);
            break;
        case 1:
            if(c->gfx->view_set)
            {
                rbg_cls(c->gfx);
                return RB_OK;
            }
            clear_graphics(c);
            rbs_key_draw(c);
            break;
        case 2:
            rbs_clear_rows(c, c->view_top, c->view_bottom);
            break;
        default:
            if(c->gfx->view_set)
            {
                rbg_cls(c->gfx);
                return RB_OK;
            }
            clear_graphics(c);
            rbs_key_draw(c);
            break;
    }
    home(c);
    return RB_OK;
}

int rbs_locate(rbs_console *c, bool has_row, long row, bool has_col, long col, bool has_cursor, long cursor,
               bool has_start, long start, bool has_stop, long stop)
{
    if(has_row && !((row >= c->view_top && row <= c->view_bottom) || (row == c->rows && !c->key_line)))
        return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if(has_col && (col < 1 || col > c->cols)) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if(has_cursor && (cursor < 0 || cursor > 1)) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if((has_start && (start < 0 || start > 31)) || (has_stop && (stop < 0 || stop > 31)))
        return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if(has_row) RBS_ROW(c) = (int)row;
    if(has_col) RBS_COL(c) = (int)col;
    if(has_cursor) c->cursor_visible = cursor != 0;
    if(has_start) c->cursor_start = (int)start;
    if(has_stop) c->cursor_stop = (int)stop;
    return RB_OK;
}

int rbs_view_print(rbs_console *c, bool set, long top, long bottom)
{
    if(!set)
    {
        top    = 1;
        bottom = c->rows;
    }
    else if(top < 1 || bottom > c->rows || top > bottom)
        return RB_ERR_ILLEGAL_FUNCTION_CALL;
    c->view_top    = (int)top;
    c->view_bottom = (int)bottom;
    home(c);
    return RB_OK;
}

int rbs_pcopy(rbs_console *c, long source, long destination)
{
    if(c->mode != 0)
    {
        if(source < 0 || destination < 0 || source > 255 || destination > 255) return RB_ERR_ILLEGAL_FUNCTION_CALL;
        return rbg_pcopy(c->gfx, (int)source, (int)destination);
    }
    if(source < 0 || destination < 0 || source >= c->pages || destination >= c->pages)
        return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if(source != destination)
        memcpy(text_page(c, (int)destination), text_page(c, (int)source), (size_t)c->cols * (size_t)c->rows * 2);
    return RB_OK;
}

/** Where the cursor shows: after the last column, where the next line will start. */
static void shown_cursor(const rbs_console *c, int page, int *row, int *col)
{
    *row = c->cursor_row[page];
    *col = c->cursor_col[page];
    if(*col <= c->cols) return;
    *row = *row >= c->view_bottom ? c->view_bottom : *row + 1;
    *col = 1;
}

int rbs_csrlin(const rbs_console *c)
{
    int row, col;
    shown_cursor(c, c->active_page, &row, &col);
    return row;
}

int rbs_pos(const rbs_console *c)
{
    int row, col;
    shown_cursor(c, c->active_page, &row, &col);
    return col;
}

int rbs_screen_fn(const rbs_console *c, long row, long col, bool has_flag, long flag, int *result)
{
    if(row < 1 || row > c->rows || col < 1 || col > c->cols) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    int ch, attribute;
    if(c->mode != 0)
        rbs_gfx_cell(c, (int)row, (int)col, &ch, &attribute);
    else
    {
        const uint8_t *p = c->vram + (size_t)c->active_page * c->page_size +
                           ((size_t)(row - 1) * (size_t)c->cols + (size_t)(col - 1)) * 2;
        /* A cell holding 0 reads as a space. */
        ch               = p[0] == 0 ? ' ' : p[0];
        attribute        = p[1];
    }
    *result = has_flag && flag != 0 ? attribute : ch;
    return RB_OK;
}

/* PRINT */

void rbs_write(rbs_console *c, const uint8_t *text, size_t length)
{
    for(size_t i = 0; i < length; i++)
    {
        uint8_t ch = text[i];
        /* Whatever comes after the last column starts the next line first. */
        if(RBS_COL(c) > c->cols) rbs_line_feed(c);
        switch(ch)
        {
            case 7:
                if(c->env.beep != NULL) c->env.beep(c->env.beep_ctx);
                break;
            case 9:
                /* To the next column after a multiple of 8, a space at least. */
                do rbs_put(c, ' ');
                while((RBS_COL(c) - 1) % 8 != 0);
                break;
            case 10:
            case 13:
                rbs_line_feed(c);
                break;
            case 11:
                home(c);
                break;
            case 12:
                rbs_cls(c, -1);
                break;
            case 28:
                /* Right: to the next row's start from the last column, but not past the view's last row. */
                if(RBS_COL(c) < c->cols)
                    RBS_COL(c)++;
                else if(RBS_ROW(c) < c->view_bottom)
                {
                    RBS_ROW(c)++;
                    RBS_COL(c) = 1;
                }
                break;
            case 29:
                /* Left: to the previous row's end from the first column, but not above the view's first row. */
                if(RBS_COL(c) > 1)
                    RBS_COL(c)--;
                else if(RBS_ROW(c) > c->view_top)
                {
                    RBS_ROW(c)--;
                    RBS_COL(c) = c->cols;
                }
                break;
            case 30:
                if(RBS_ROW(c) > c->view_top) RBS_ROW(c)--;
                break;
            case 31:
                if(RBS_ROW(c) < c->view_bottom) RBS_ROW(c)++;
                break;
            default:
                rbs_put(c, ch);
                break;
        }
    }
}

void rbs_print_item(rbs_console *c, const uint8_t *text, size_t length)
{
    if(RBS_COL(c) > 1 && (size_t)(RBS_COL(c) - 1) + length > (size_t)c->cols) rbs_line_feed(c);
    rbs_write(c, text, length);
}

void rbs_print_comma(rbs_console *c)
{
    int next = (RBS_COL(c) - 1) / 14 * 14 + 15;
    if(next + 13 > c->cols)
    {
        rbs_line_feed(c);
        return;
    }
    while(RBS_COL(c) < next) rbs_put(c, ' ');
}

void rbs_print_tab(rbs_console *c, long n)
{
    if(n < 1) n = 1;
    n = (n - 1) % c->cols + 1;
    if(n < RBS_COL(c)) rbs_line_feed(c);
    while(RBS_COL(c) < n) rbs_put(c, ' ');
}

void rbs_print_spc(rbs_console *c, long n)
{
    if(n < 0) n = 0;
    n %= c->cols;
    while(n-- > 0) rbs_put(c, ' ');
}

void rbs_print_end(rbs_console *c) { rbs_line_feed(c); }