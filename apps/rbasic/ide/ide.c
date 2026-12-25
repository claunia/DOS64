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
 * @file ide.c
 * @brief The IDE's screen, its windows and its keys, as QBasic 1.1 shows and takes them (D330).
 *
 * Measured on QBasic 1.1 with screen dumps: on 25 rows, the View window from row 2 to row 21 (its title on row 2, its
 * horizontal scroll bar on row 21 while it is active), the Immediate window's title on row 22 and its two lines on 23
 * and 24, the status line on 25; Split makes two View windows of ten rows each; Ctrl+F10 makes the active window take
 * every row from 2 to 24. A title is centred, highlighted in the active window; the View windows have the maximize
 * arrow near their right end. The active View window has the scroll bars: the vertical one in the last column, its
 * arrows and thumb, the horizontal one in its last row. The status line shows the keys, and from column 63 the cursor's
 * line and column, "00001:001".
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <shell/listing.h>
#include <tui/dos64.h>

#include "ide/ide.h"

/** An attribute with its colours swapped: the selection's and the titles' look in QBasic. */
static uint8_t inverse(uint8_t a) { return (uint8_t)((a & 0x07) << 4 | (a >> 4 & 0x07)); }

/** What /NOHI leaves of an attribute: no bright foreground. */
static uint8_t shown(const ide *e, uint8_t a) { return e->nohi ? (uint8_t)(a & 0xF7) : a; }

ide_window *ide_window_active(ide *e)
{
    if(e->active == 3) return &e->help_window;

    return e->active == 2 ? &e->immediate : &e->views[e->active];
}

ide_window *ide_view_window(ide *e) { return &e->views[e->active < 2 ? e->active : 0]; }

/** The active View window's scroll bars, where it has rows for them (QBasic hides them beside the help window). */
static bool has_scroll_bars(const ide *e, const ide_window *w)
{ return e->options.scroll_bars && e->active < 2 && w == &e->views[e->active] && w->rows >= 4; }

/** The rows of text a window shows. */
static int text_rows(const ide *e, const ide_window *w) { return w->rows - 1 - (has_scroll_bars(e, w) ? 1 : 0); }

static int text_columns(const ide *e) { return (int)e->screen.columns - 2; }

void ide_layout(ide *e)
{
    int rows = (int)e->screen.rows;

    // Zoomed, the active window alone, from the menu bar to the status line.
    if(e->zoomed)
    {
        ide_window *w = ide_window_active(e);

        w->top  = 1;
        w->rows = rows - 2;

        if(w == &e->help_window) e->help.rows = w->rows - 1;

        return;
    }

    // With the help open, measured on QBasic 1.1: the help window on top, each View window its title and one row,
    // the Immediate window its title alone.
    if(e->help_open)
    {
        e->help_window.top  = 1;
        e->help_window.rows = rows - 3 - 2 * e->nviews;

        for(int i = 0; i < e->nviews; i++)
        {
            e->views[i].top  = 1 + e->help_window.rows + 2 * i;
            e->views[i].rows = 2;
        }

        e->immediate.top  = rows - 2;
        e->immediate.rows = 1;
        e->help.rows      = e->help_window.rows - 1;
        return;
    }

    e->immediate.rows = e->wins.immediate + 1;
    e->immediate.top  = rows - 1 - e->immediate.rows;
    e->views[0].top   = 1;
    e->views[0].rows  = e->wins.view[0] + 1;
    e->views[1].top   = 1 + e->views[0].rows;
    e->views[1].rows  = e->wins.view[1] + 1;
}

/** Keeps the cursor of window @p w in sight. */
static void keep_visible(ide *e, ide_window *w)
{
    rbe_view *v    = &w->view;
    int       rows = text_rows(e, w), cols = text_columns(e);

    if(rows < 1) rows = 1;

    if(v->cursor.line < v->top) v->top = v->cursor.line;
    if(v->cursor.line >= v->top + (uint32_t)rows) v->top = v->cursor.line - (uint32_t)rows + 1;
    if(v->cursor.col < v->left) v->left = v->cursor.col;
    if(v->cursor.col >= v->left + (uint32_t)cols) v->left = v->cursor.col - (uint32_t)cols + 1;
}

const char *ide_title(const ide *e, const rbf_proc *proc, char *out, size_t size)
{
    const char *base = e->path;

    for(const char *p = e->path; *p; p++)
        if(*p == '\\' || *p == '/' || *p == ':') base = p + 1;

    if(!e->path[0]) base = "Untitled";

    // The file's name in the screen's code page, by its alias where the code page does not spell it.
    char listed[IDE_PATH * 4], name[IDE_PATH * 2];

    if(e->path[0])
    {
        const char *last = shell_list_path(e->path, listed, sizeof(listed));

        for(const char *p = listed; *p; p++)
            if(*p == '\\' || *p == '/' || *p == ':') last = p + 1;

        base = last;
    }

    ide_screen_text(base, name, sizeof(name));

    if(proc && proc->name != RBF_NO_NAME)
        snprintf(out, size, "%s:%s", name, rbf_names_text(e->doc.prog->names, proc->name));
    else
        snprintf(out, size, "%s", name);

    return out;
}

/* ---- Drawing ---------------------------------------------------------------------------------------------------- */

void ide_status(ide *e, const char *keys)
{
    tui_screen *s   = &e->screen;
    int         row = (int)s->rows - 1;
    int         len = (int)strlen(keys);

    uint8_t keys_colour = e->mono ? 0x70 : shown(e, 0x3F), place_colour = e->mono ? 0x70 : 0x30;

    tui_fill(s, (tui_rect){row, 0, 1, (int)s->columns}, ' ', keys_colour);
    tui_text(s, row, 0, (int)s->columns, keys, keys_colour, false);

    // The cursor's place, unless the keys need the row.
    if(len > 62 || strstr(keys, "Next Field")) return;

    const ide_window *w = ide_window_active(e);
    char              place[24];

    tui_fill(s, (tui_rect){row, 62, 1, (int)s->columns - 62}, ' ', place_colour);
    tui_put(s, row, 62, tui_line(s, 0xB3), place_colour);
    snprintf(place, sizeof(place), "%05u:%03u", (unsigned)(w->view.cursor.line + 1) % 100000,
             (unsigned)(w->view.cursor.col + 1) % 1000);
    tui_text(s, row, 70, 9, place, place_colour, false);
}

/** The status line of the keys QBasic shows outside menus and dialogs. */
static void keys_status(ide *e)
{
    if(e->active == 3)
    {
        // The help window's keys, and the place's box, empty (measured on QBasic 1.1).
        tui_screen *s    = &e->screen;
        int         row  = (int)s->rows - 1;
        uint8_t     keys = e->mono ? 0x70 : shown(e, 0x3F), place = e->mono ? 0x70 : 0x30;

        tui_fill(s, (tui_rect){row, 0, 1, (int)s->columns}, ' ', keys);
        tui_text(s, row, 0, (int)s->columns, " <Shift+F1=Help> <F6=Window> <Esc=Cancel> <Ctrl+F1=Next> <Alt+F1=Back>",
                 keys, false);
        tui_fill(s, (tui_rect){row, 72, 1, (int)s->columns - 73}, ' ', place);
        tui_put(s, row, 72, tui_line(s, 0xB3), place);
        return;
    }

    // A program stopped: the debugger's keys, measured on QBasic 1.1.
    if(e->active != 2 && e->machine && e->resumable)
        ide_status(e, " <Shift+F1=Help> <F5=Continue> <F9=Toggle Bkpt> <F8=Step>");
    else
        ide_status(e, e->active == 2 ? " <Shift+F1=Help> <F6=Window> <Enter=Execute Line>"
                                     : " <Shift+F1=Help> <F6=Window> <F2=Subs> <F5=Run> <F8=Step>");
}

void ide_draw_title(ide *e, const ide_window *w, const char *title, bool active, bool view, uint8_t normal)
{
    tui_screen *s = &e->screen;
    int         W = (int)s->columns;
    char        text[IDE_PATH + 8];

    tui_put(s, w->top, 0, tui_line(s, w->top == 1 ? 0xDA : 0xC3), normal);

    for(int c = 1; c < W - 1; c++) tui_put(s, w->top, c, tui_line(s, 0xC4), normal);

    tui_put(s, w->top, W - 1, tui_line(s, w->top == 1 ? 0xBF : 0xB4), normal);

    snprintf(text, sizeof(text), " %s ", title);

    int len = (int)strlen(text), start = (W - len + 1) / 2 - 1;

    if(start < 1) start = 1;

    tui_text(s, w->top, start, W - 2 - start, text, active ? inverse(normal) : normal, false);

    if(view)
    {
        tui_put(s, w->top, W - 5, tui_line(s, 0xB4), normal);
        tui_put(s, w->top, W - 4, 0x18, inverse(normal));
        tui_put(s, w->top, W - 3, tui_line(s, 0xC3), normal);
    }
}

/** Whether column @p col of line @p line is marked by @p m. */
static bool marked(const ide_mark *m, const rbe_view *v, uint32_t line, uint32_t col)
{ return m->shown && m->proc == v->proc && m->line == line && col >= m->from && col < m->to; }

static void draw_text(ide *e, ide_window *w, bool active)
{
    tui_screen *s      = &e->screen;
    rbe_view   *v      = &w->view;
    uint8_t     normal = shown(e, e->options.normal);
    int         rows = text_rows(e, w), cols = text_columns(e);
    bool        colour = e->options.highlight && w != &e->immediate;
    rbe_pos     from, to;
    bool        lines    = false;
    bool        selected = active && rbe_selection(v, &from, &to, &lines);

    for(int r = 0; r < rows; r++)
    {
        uint32_t line = v->top + (uint32_t)r;
        int      row  = w->top + 1 + r;
        char     text[RBE_LINE_MAX * 2 + 2];
        uint8_t  classes[RBE_LINE_MAX * 2 + 2];
        size_t   len = line < rbe_lines(v) ? rbe_line_text(v, line, text, sizeof(text)) : 0;

        if(line < rbe_lines(v) && colour) rbe_colour(v, line, classes, len);

        // A breakpoint's line is the breakpoint colour across the window, as QBasic 1.1 shows it.
        bool breakpoint = w != &e->immediate && line < rbe_lines(v) && rbe_debug_has(&e->debug, rbe_line(v, line));

        tui_put(s, row, 0, tui_line(s, 0xB3), normal);

        for(int c = 0; c < cols; c++)
        {
            uint32_t col = v->left + (uint32_t)c;
            uint8_t  ch  = col < len ? (uint8_t)text[col] : ' ';
            uint8_t  a   = normal;

            if(colour && col < len) a = shown(e, e->options.syntax[classes[col]]);

            if(breakpoint) a = shown(e, e->options.breakpoint);

            // The current statement on a breakpoint's line: its colour on the breakpoint's background (measured).
            // With the syntax colours, whose keywords are the current statement's bright white, it keeps their
            // colours on its own background, or on dark grey when that is Normal Text's (QBasic's default).
            if(marked(&e->current, v, line, col))
            {
                uint8_t current = e->options.current;

                if(colour && col < len)
                {
                    uint8_t back = (current & 0xF0) != (e->options.normal & 0xF0) ? current & 0xF0 : 0x80;

                    current = (uint8_t)(back | (e->options.syntax[classes[col]] & 0x0F));
                }
                else if(colour)
                    current = (current & 0xF0) != (e->options.normal & 0xF0) ? current : 0x80;

                a = shown(e, breakpoint ? (uint8_t)((e->options.breakpoint & 0xF0) | (e->options.current & 0x0F))
                                        : current);
            }

            if(selected && line >= from.line && line <= to.line && (lines || (col >= from.col && col < to.col)))
                a = inverse(normal);

            if(marked(&e->error, v, line, col)) a = inverse(normal);

            tui_put(s, row, 1 + c, ch, a);
        }

        tui_put(s, row, (int)s->columns - 1, tui_line(s, 0xB3), normal);
    }
}

/** The scroll bars of the active View window: arrows, a track of shades, and the thumb, a black cell. */
static void draw_scroll_bars(ide *e, ide_window *w)
{
    tui_screen *s      = &e->screen;
    rbe_view   *v      = &w->view;
    uint8_t     normal = shown(e, e->options.normal), bar = 0x70, thumb = 0x07;
    int         W     = (int)s->columns;
    int         first = w->top + 1, last = w->top + w->rows - 2, track = last - first - 1;
    uint32_t    total = rbe_lines(v);

    tui_put(s, first, W - 1, 0x18, bar);
    tui_put(s, last, W - 1, 0x19, bar);

    // The thumb is where the cursor's line is in the view's lines, measured on QBasic.
    int at = track > 0 ? (int)((uint64_t)v->cursor.line * (uint32_t)(track - 1) / total) : 0;

    for(int r = 0; r < track; r++)
        tui_put(s, first + 1 + r, W - 1, r == at ? ' ' : tui_line(s, 0xB0), r == at ? thumb : bar);

    int row = w->top + w->rows - 1, htrack = W - 5;
    int hat = (int)((uint64_t)v->cursor.col * (uint32_t)(htrack - 1) / RBE_LINE_MAX);

    tui_put(s, row, 0, tui_line(s, 0xB3), normal);
    tui_put(s, row, 1, 0x1B, bar);

    for(int c = 0; c < htrack; c++) tui_put(s, row, 2 + c, c == hat ? ' ' : tui_line(s, 0xB0), c == hat ? thumb : bar);

    tui_put(s, row, W - 2, 0x1A, bar);
    tui_put(s, row, W - 1, tui_line(s, 0xB3), normal);
}

static void draw_window(ide *e, ide_window *w)
{
    bool active = w == ide_window_active(e);
    char title[IDE_PATH + 64];

    if(w->rows < 1) return;

    if(w == &e->immediate)
        ide_draw_title(e, w, "Immediate", active, false, shown(e, e->options.normal));
    else
        ide_draw_title(e, w, ide_title(e, w->view.proc, title, sizeof(title)), active, true,
                       shown(e, e->options.normal));

    keep_visible(e, w);
    draw_text(e, w, active);

    if(has_scroll_bars(e, w)) draw_scroll_bars(e, w);
}

static void place_cursor(ide *e)
{
    if(e->active == 3)
    {
        ide_help_cursor(e);
        return;
    }

    ide_window *w   = ide_window_active(e);
    rbe_view   *v   = &w->view;
    int         row = w->top + 1 + (int)(v->cursor.line - v->top), col = 1 + (int)(v->cursor.col - v->left);

    tui_cursor(&e->screen, row, col, row > w->top && row < w->top + w->rows);
}

void ide_redraw(ide *e)
{
    tui_screen *s = &e->screen;

    ide_layout(e);
    tui_fill(s, (tui_rect){0, 0, (int)s->rows, (int)s->columns}, ' ', shown(e, e->options.normal));
    ide_menu_bar_draw(e, e->menu_shown, false);

    if(e->zoomed && e->active == 3)
        ide_help_draw(e);
    else if(e->zoomed)
        draw_window(e, ide_window_active(e));
    else
    {
        if(e->help_open) ide_help_draw(e);

        for(int i = 0; i < e->nviews; i++) draw_window(e, &e->views[i]);

        draw_window(e, &e->immediate);
    }

    keys_status(e);
    place_cursor(e);
}

/* ---- Lines checked, and what they make ------------------------------------------------------------------------- */

void ide_show_error(ide *e, rbf_proc *proc, uint32_t line, uint16_t col, const char *message, bool token)
{
    if(e->active == 3) e->active = 0;

    ide_window *w = ide_window_active(e);

    if(w == &e->immediate && proc != e->immediate.view.proc) w = &e->views[e->active = 0];

    if(w->view.proc != proc) { rbe_view_init(&w->view, w == &e->immediate ? &e->immediate_doc : &e->doc, proc); }

    w->view.loaded  = false;
    w->view.cursor  = (rbe_pos){line, col};
    w->view.marking = false;
    e->error.shown  = true;
    e->error.proc   = proc;
    e->error.line   = line;
    e->error.from   = col;
    e->error.to     = (uint16_t)(col + 1);

    // The token QBasic highlights: from its column to the next blank or the line's end.
    if(token && line < proc->nlines)
    {
        char   text[RBE_LINE_MAX * 2 + 2];
        size_t n = rbe_line_text(&w->view, line, text, sizeof(text)), end = col;

        while(end < n && (isalnum((unsigned char)text[end]) || strchr("$%&!#._", text[end]))) end++;

        if(end == col) end = col + 1;

        e->error.to = (uint16_t)end;
    }

    ide_redraw(e);
    ide_message(e, message, "OK|Help");
    e->error.shown = false;
}

void ide_handle_result(ide *e, rbe_result r)
{
    ide_window *w = ide_window_active(e);

    switch(r.status)
    {
        case RBE_ERROR:
            if(!e->options.syntax_checking) return;

            ide_show_error(e, w->view.proc, w->view.cursor.line, (uint16_t)r.col, r.message, false);
            break;
        case RBE_NEW_PROC:
            // No procedure is made in the Immediate window.
            if(w == &e->immediate)
            {
                rbf_program_remove_proc(e->immediate_doc.prog, r.proc);
                ide_redraw(e);
                ide_message(e, "Illegal in direct mode", "OK|Help");
                break;
            }

            ide_show_proc(e, r.proc);
            ide_window_active(e)->view.cursor = (rbe_pos){1, 0};
            break;
        case RBE_DUPLICATE:
            ide_redraw(e);
            ide_message(e, r.message, "OK|Help");
            break;
        case RBE_NO_MEMORY:
            ide_redraw(e);
            ide_message(e, "Out of memory", "OK|Help");
            break;
        default:
            break;
    }
}

bool ide_commit_all(ide *e)
{
    for(int i = 0; i < e->nviews; i++)
    {
        rbe_result r = rbe_commit(&e->views[i].view);

        if(r.status != RBE_OK)
        {
            e->active = i;
            ide_handle_result(e, r);

            if(r.status == RBE_ERROR && e->options.syntax_checking) return false;
        }
    }

    return true;
}

void ide_show_proc(ide *e, rbf_proc *proc)
{
    if(e->active >= 2) e->active = 0;

    ide_window *w = &e->views[e->active];

    rbe_commit(&w->view);
    rbe_view_init(&w->view, &e->doc, proc);
}

/* ---- Keys ------------------------------------------------------------------------------------------------------- */

/** Moves the cursor, marking with Shift and unmarking without. */
static void move(ide *e, ide_window *w, uint32_t line, uint32_t col, bool shift)
{
    if(shift)
        rbe_mark(&w->view);
    else
        rbe_unmark(&w->view);

    ide_handle_result(e, rbe_goto(&w->view, line, col));
}

static uint32_t line_length(const rbe_view *v, uint32_t line)
{
    char buf[RBE_LINE_MAX * 2 + 2];

    return (uint32_t)rbe_line_text(v, line, buf, sizeof(buf));
}

static void copy_selection(ide *e, ide_window *w)
{
    size_t len  = 0;
    char  *text = rbe_copy(&w->view, &len);

    if(!text) return;

    free(e->clip);
    e->clip     = text;
    e->clip_len = len;
}

/** Deletes the selection, if any, before typing over it. */
static bool replace_selection(ide_window *w)
{
    rbe_pos from, to;
    bool    lines;

    if(!rbe_selection(&w->view, &from, &to, &lines)) return false;

    rbe_clear(&w->view);
    return true;
}

static void scroll(ide *e, ide_window *w, int lines)
{
    rbe_view *v = &w->view;

    if(lines < 0 && v->top < (uint32_t)-lines)
        v->top = 0;
    else
        v->top = (uint32_t)((int64_t)v->top + lines);

    if(v->top >= rbe_lines(v)) v->top = rbe_lines(v) - 1;

    // The cursor stays in the window.
    int rows = text_rows(e, w);

    if(v->cursor.line < v->top) move(e, w, v->top, v->cursor.col, false);
    if(v->cursor.line >= v->top + (uint32_t)rows) move(e, w, v->top + (uint32_t)rows - 1, v->cursor.col, false);
}

/** F6 and Shift+F6: the View windows, the Immediate window, then the help window, as QBasic 1.1 goes round. */
static void window_next(ide *e, int step)
{
    int count = e->nviews + 1 + (e->help_open ? 1 : 0);
    int at    = e->active == 3 ? e->nviews + 1 : e->active == 2 ? e->nviews : e->active;

    int from = e->active;

    if(from != 3) rbe_commit(&ide_window_active(e)->view);

    at        = (at + step + count) % count;
    e->active = at == e->nviews + 1 ? 3 : at == e->nviews ? 2 : at;

    if(e->active == 3) e->help_from = from;

    if(e->zoomed) ide_layout(e);
}

static void split(ide *e)
{
    if(e->nviews == 2)
    {
        rbe_commit(&e->views[1].view);

        if(e->active == 1) e->views[0] = e->views[1];

        e->nviews = 1;
        rbe_layout_split(&e->wins, false);

        if(e->active == 1) e->active = 0;

        return;
    }

    rbe_commit(&e->views[0].view);
    e->views[1] = e->views[0];
    e->nviews   = 2;
    rbe_layout_split(&e->wins, true);
    e->zoomed = false;
}

/** Ctrl+Q's second key, as WordStar's. */
static void wordstar_q(ide *e, ide_window *w, uint16_t key)
{
    rbe_view *v      = &w->view;
    char      letter = (char)toupper(key < 32 ? key + 64 : key);

    switch(letter)
    {
        case 'Y':
            rbe_delete_to_end(v);
            break;
        case 'S':
            move(e, w, v->cursor.line, 0, false);
            break;
        case 'D':
            move(e, w, v->cursor.line, line_length(v, v->cursor.line), false);
            break;
        case 'R':
            move(e, w, 0, 0, false);
            break;
        case 'C':
            move(e, w, rbe_lines(v) - 1, 0, false);
            break;
        case 'E':
            move(e, w, v->top, v->cursor.col, false);
            break;
        case 'X':
            move(e, w, v->top + (uint32_t)text_rows(e, w) - 1, v->cursor.col, false);
            break;
        case 'F':
            ide_find(e, false);
            break;
        case 'A':
            ide_find(e, true);
            break;
        default:
            break;
    }
}

/** A key for the active window, its own editing keys and WordStar's. */
static void editor_key(ide *e, const tui_event *ev)
{
    ide_window *w     = ide_window_active(e);
    rbe_view   *v     = &w->view;
    bool        shift = ev->modifiers & TUI_MOD_SHIFT, ctrl = ev->modifiers & TUI_MOD_CTRL;
    uint16_t    key  = ev->key;
    int         page = text_rows(e, w) > 1 ? text_rows(e, w) - 1 : 1;

    e->error.shown = false;

    if(e->wordstar_q)
    {
        e->wordstar_q = false;
        wordstar_q(e, w, key);
        return;
    }

    if(e->wordstar_k)
    {
        e->wordstar_k = false;
        return;
    }

    // WordStar's control keys, as QBasic takes them.
    if(key >= 1 && key < 27 && key != 8 && key != 9 && key != 13)
    {
        switch(key + 64)
        {
            case 'Q':
                e->wordstar_q = true;
                return;
            case 'K':
                e->wordstar_k = true;
                return;
            case 'Y':
            {
                size_t len  = 0;
                char  *text = rbe_delete_line(v, &len);

                if(text)
                {
                    free(e->clip);
                    e->clip     = text;
                    e->clip_len = len;
                }

                return;
            }
            case 'N':
                ide_handle_result(e, rbe_insert_line(v));
                return;
            case 'T':
                rbe_delete_word(v);
                return;
            case 'S':
                key = TUI_KEY_LEFT;
                break;
            case 'D':
                key = TUI_KEY_RIGHT;
                break;
            case 'E':
                key = TUI_KEY_UP;
                break;
            case 'X':
                key = TUI_KEY_DOWN;
                break;
            case 'A':
                key  = TUI_KEY_LEFT;
                ctrl = true;
                break;
            case 'F':
                key  = TUI_KEY_RIGHT;
                ctrl = true;
                break;
            case 'R':
                key = TUI_KEY_PAGE_UP;
                break;
            case 'C':
                key = TUI_KEY_PAGE_DOWN;
                break;
            case 'G':
                key = TUI_KEY_DELETE;
                break;
            case 'V':
                key = TUI_KEY_INSERT;
                break;
            case 'W':
                scroll(e, w, -1);
                return;
            case 'Z':
                scroll(e, w, 1);
                return;
            default:
                return;
        }

        shift = false;
    }

    switch(key)
    {
        case TUI_KEY_UP:
            if(ctrl)
                scroll(e, w, -1);
            else if(v->cursor.line > 0)
                move(e, w, v->cursor.line - 1, v->want, shift);
            return;
        case TUI_KEY_DOWN:
            if(ctrl)
                scroll(e, w, 1);
            else if(v->cursor.line + 1 < rbe_lines(v))
                move(e, w, v->cursor.line + 1, v->want, shift);
            return;
        case TUI_KEY_LEFT:
            if(ctrl)
            {
                if(shift)
                    rbe_mark(v);
                else
                    rbe_unmark(v);

                ide_handle_result(e, rbe_word_left(v));
            }
            else if(v->cursor.col > 0)
                move(e, w, v->cursor.line, v->cursor.col - 1, shift);

            v->want = v->cursor.col;
            return;
        case TUI_KEY_RIGHT:
            if(ctrl)
            {
                if(shift)
                    rbe_mark(v);
                else
                    rbe_unmark(v);

                ide_handle_result(e, rbe_word_right(v));
            }
            else if(v->cursor.col < RBE_LINE_MAX)
                move(e, w, v->cursor.line, v->cursor.col + 1, shift);

            v->want = v->cursor.col;
            return;
        case TUI_KEY_HOME:
            if(ctrl)
                move(e, w, 0, 0, shift);
            else
                move(e, w, v->cursor.line, rbe_first_column(v, v->cursor.line), shift);

            v->want = v->cursor.col;
            return;
        case TUI_KEY_END:
            if(ctrl)
                move(e, w, rbe_lines(v) - 1, 0, shift);
            else
                move(e, w, v->cursor.line, line_length(v, v->cursor.line), shift);

            v->want = v->cursor.col;
            return;
        case TUI_KEY_PAGE_UP:
            move(e, w, v->cursor.line > (uint32_t)page ? v->cursor.line - (uint32_t)page : 0, v->want, shift);
            v->top = v->top > (uint32_t)page ? v->top - (uint32_t)page : 0;
            return;
        case TUI_KEY_PAGE_DOWN:
        {
            uint32_t line = v->cursor.line + (uint32_t)page;

            move(e, w, line < rbe_lines(v) ? line : rbe_lines(v) - 1, v->want, shift);
            v->top += (uint32_t)page;

            if(v->top > v->cursor.line) v->top = v->cursor.line;

            return;
        }
        case TUI_KEY_INSERT:
            if(shift)
            {
                if(e->clip) ide_handle_result(e, rbe_paste(v, e->clip, e->clip_len));
            }
            else if(ctrl)
                copy_selection(e, w);
            else
                e->screen.overtype = !e->screen.overtype;
            return;
        case TUI_KEY_DELETE:
            if(shift)
            {
                copy_selection(e, w);
                rbe_clear(v);
            }
            else if(!replace_selection(w))
                rbe_delete(v);
            return;
        case 8:
            if(!replace_selection(w)) rbe_backspace(v);
            return;
        case '\t':
            // Lines selected: indented, or unindented with Shift, as QBasic 1.1 does; otherwise a tab at the cursor.
            if(rbe_indent(v, e->options.tab_stops, false)) return;

            rbe_unmark(v);
            rbe_tab(v, e->options.tab_stops, e->screen.overtype);
            return;
        case TUI_KEY_BACKTAB:
            rbe_indent(v, e->options.tab_stops, true);
            return;
        case 27:
            rbe_unmark(v);
            return;
        case '\r':
            rbe_unmark(v);

            if(w == &e->immediate)
            {
                ide_execute_immediate(e, NULL, 0);
                return;
            }

            ide_handle_result(e, rbe_enter(v));
            return;
        default:
            break;
    }

    if(key >= 32 && key < 256 && !(ev->modifiers & (TUI_MOD_CTRL | TUI_MOD_ALT)))
    {
        replace_selection(w);
        rbe_unmark(v);
        rbe_type(v, (char)key, e->screen.overtype);
    }
}

/* ---- The mouse -------------------------------------------------------------------------------------------------- */

/** The window at screen row @p row, or NULL. */
static ide_window *window_at(ide *e, int row)
{
    if(e->zoomed)
    {
        ide_window *w = ide_window_active(e);

        return row >= w->top && row < w->top + w->rows ? w : NULL;
    }

    if(e->help_open && row >= e->help_window.top && row < e->help_window.top + e->help_window.rows)
        return &e->help_window;

    for(int i = 0; i < e->nviews; i++)
        if(row >= e->views[i].top && row < e->views[i].top + e->views[i].rows) return &e->views[i];

    if(row >= e->immediate.top && row < e->immediate.top + e->immediate.rows) return &e->immediate;

    return NULL;
}

static void activate(ide *e, ide_window *w)
{
    int index = w == &e->help_window ? 3 : w == &e->immediate ? 2 : (int)(w - e->views);

    if(index == e->active) return;

    if(e->active != 3) rbe_commit(&ide_window_active(e)->view);

    if(index == 3) e->help_from = e->active;

    e->active = index;
}

static void mouse(ide *e, const tui_event *ev)
{
    int W = (int)e->screen.columns;

    if(ev->wheel)
    {
        ide_window *w = window_at(e, ev->row);

        if(w) scroll(e, w, ev->wheel * 3);

        return;
    }

    if(ev->released & TUI_MOUSE_LEFT)
    {
        e->dragging = 0;
        return;
    }

    // The help window's own, while it is active or the pointer is on it.
    if((e->active == 3 && (e->dragging || !ev->pressed)) ||
       (ev->pressed && e->help_open && window_at(e, ev->row) == &e->help_window))
    {
        if(ev->pressed) activate(e, &e->help_window);

        ide_help_mouse(e, ev);
        return;
    }

    // The right button on a word of the program: its help, as QBasic gives it.
    if(ev->pressed & TUI_MOUSE_RIGHT)
    {
        ide_window *at = window_at(e, ev->row);

        if(at && at != &e->help_window && ev->row > at->top && ev->column >= 1 && ev->column < W - 1)
        {
            activate(e, at);

            uint32_t line = at->view.top + (uint32_t)(ev->row - at->top - 1);

            if(line >= rbe_lines(&at->view)) line = rbe_lines(&at->view) - 1;

            move(e, at, line, at->view.left + (uint32_t)(ev->column - 1), false);

            int topic = ide_help_word(e, NULL, 0);

            if(topic >= 0) ide_help_show(e, topic, false);
        }

        return;
    }

    ide_window *w = ide_window_active(e);
    rbe_view   *v = &w->view;

    // Dragging: the selection or a thumb follows the pointer.
    if(e->dragging && (ev->buttons & TUI_MOUSE_LEFT) && !ev->pressed && !ev->repeat)
    {
        int row = ev->row, col = ev->column;

        if(e->dragging == 1)
        {
            int top = w->top + 1, rows = text_rows(e, w);

            if(row < top && v->top > 0) v->top--;
            if(row >= top + rows) v->top++;

            row = row < top ? top : row >= top + rows ? top + rows - 1 : row;

            uint32_t line = v->top + (uint32_t)(row - top), c = v->left + (uint32_t)(col > 0 ? col - 1 : 0);

            if(line >= rbe_lines(v)) line = rbe_lines(v) - 1;

            move(e, w, line, c, true);
            v->want = v->cursor.col;
        }
        else if(e->dragging == 2)
        {
            int first = w->top + 2, track = w->rows - 4;

            if(track > 1)
            {
                int at = row - first < 0 ? 0 : row - first >= track ? track - 1 : row - first;

                move(e, w, (uint32_t)((uint64_t)at * (rbe_lines(v) - 1) / (uint32_t)(track - 1)), v->want, false);
            }
        }
        else if(e->dragging == 3)
        {
            int at = col - 2 < 0 ? 0 : col - 2 > W - 6 ? W - 6 : col - 2;

            move(e, w, v->cursor.line, (uint32_t)(at * RBE_LINE_MAX / (W - 6)), false);
            v->want = v->cursor.col;
        }

        return;
    }

    if(!(ev->pressed & TUI_MOUSE_LEFT) && !(ev->repeat && (ev->buttons & TUI_MOUSE_LEFT))) return;

    // The status line's keys are buttons.
    if(ev->row == (int)e->screen.rows - 1 && ev->pressed)
    {
        typedef struct
        {
            int from, to;
            int command;
        } key;

        static const key keys[] = {
            { 1, 15, CMD_HELP_USING},
            {17, 27,             -1},
            {29, 37,       CMD_SUBS},
            {39, 46,      CMD_START},
            {48, 56,       CMD_STEP},
        };
        // A program stopped: <F5=Continue> <F9=Toggle Bkpt> <F8=Step>.
        static const key stopped[] = {
            { 1, 15, CMD_HELP_USING},
            {17, 29,      CMD_START},
            {31, 46, CMD_BREAKPOINT},
            {48, 55,       CMD_STEP},
        };
        bool       debugging = e->active != 2 && e->machine && e->resumable;
        const key *list      = debugging ? stopped : keys;
        unsigned   count     = debugging ? sizeof(stopped) / sizeof(key) : sizeof(keys) / sizeof(key);

        for(unsigned i = 0; i < count; i++)
            if(ev->column >= list[i].from && ev->column <= list[i].to)
            {
                if(list[i].command < 0)
                    window_next(e, 1);
                else if(list[i].command == CMD_SUBS)
                    ide_subs(e);
                else if(list[i].command == CMD_START)
                    ide_continue(e);
                else if(list[i].command == CMD_BREAKPOINT)
                    ide_toggle_breakpoint(e);
                else if(list[i].command == CMD_STEP)
                    ide_step(e, false);
                else if(list[i].command == CMD_HELP_USING)
                    ide_help_show(e, IDE_HELP_USING, true);
            }

        return;
    }

    ide_window *at = window_at(e, ev->row);

    if(!at) return;

    if(ev->pressed) activate(e, at);

    w = ide_window_active(e);
    v = &w->view;

    // The title row: the maximize arrow zooms.
    if(ev->row == w->top)
    {
        if(ev->pressed && w != &e->immediate && ev->column == W - 4)
        {
            e->zoomed = !e->zoomed;
            ide_layout(e);
        }

        return;
    }

    bool bars = has_scroll_bars(e, w);
    int  last = w->top + w->rows - 1;

    if(bars && ev->column == W - 1 && ev->row < last)
    {
        int first = w->top + 1, end = last - 1, rows = text_rows(e, w);

        if(ev->row == first)
            scroll(e, w, -1);
        else if(ev->row == end)
            scroll(e, w, 1);
        else if(ev->pressed && rbe_lines(v) > 1)
        {
            int track = end - first - 1;
            int thumb = (int)((uint64_t)v->cursor.line * (uint32_t)(track - 1) / rbe_lines(v)) + first + 1;

            if(ev->row == thumb)
                e->dragging = 2;
            else
                scroll(e, w, ev->row < thumb ? -rows : rows);
        }

        return;
    }

    if(bars && ev->row == last)
    {
        if(ev->column == 1 && v->left > 0)
            v->left--;
        else if(ev->column == W - 2)
            v->left++;
        else if(ev->pressed && ev->column > 1 && ev->column < W - 2)
            e->dragging = 3;

        return;
    }

    if(!ev->pressed || ev->column < 1 || ev->column >= W - 1) return;

    // A click in the text places the cursor, and starts a selection that a drag makes.
    uint32_t line = v->top + (uint32_t)(ev->row - w->top - 1), col = v->left + (uint32_t)(ev->column - 1);

    if(line >= rbe_lines(v)) line = rbe_lines(v) - 1;

    move(e, w, line, col, (ev->modifiers & TUI_MOD_SHIFT) != 0);
    v->want = v->cursor.col;

    if(!(ev->modifiers & TUI_MOD_SHIFT))
    {
        rbe_unmark(v);
        rbe_mark(v);
    }

    e->dragging = 1;
}

/* ---- Commands --------------------------------------------------------------------------------------------------- */

static void not_yet(ide *e) { ide_message(e, "This part of RBASIC is not there yet.", "OK"); }

static void command(ide *e, int which)
{
    ide_window *w = ide_window_active(e);

    // In the help window, Copy copies its selection; nothing else of the Edit menu changes it.
    if(e->active == 3 && (which == CMD_CUT || which == CMD_COPY || which == CMD_PASTE || which == CMD_CLEAR))
    {
        if(which == CMD_COPY) ide_help_copy(e);

        return;
    }

    switch(which)
    {
        case CMD_NEW:
            if(ide_ask_save(e)) ide_new_program(e);
            break;
        case CMD_OPEN:
            ide_open(e);
            break;
        case CMD_SAVE:
            ide_save(e);
            break;
        case CMD_SAVE_AS:
            ide_save_as(e);
            break;
        case CMD_PRINT:
            ide_print(e);
            break;
        case CMD_EXIT:
            if(ide_ask_save(e)) e->quit = true;
            break;
        case CMD_CUT:
            copy_selection(e, w);
            rbe_clear(&w->view);
            break;
        case CMD_COPY:
            copy_selection(e, w);
            break;
        case CMD_PASTE:
            if(e->clip) ide_handle_result(e, rbe_paste(&w->view, e->clip, e->clip_len));
            break;
        case CMD_CLEAR:
            rbe_clear(&w->view);
            break;
        case CMD_NEW_SUB:
        case CMD_NEW_FUNCTION:
            ide_new_proc(e, which == CMD_NEW_FUNCTION);
            break;
        case CMD_SUBS:
            ide_subs(e);
            break;
        case CMD_SPLIT:
            split(e);
            break;
        case CMD_OUTPUT:
            ide_output_screen(e);
            break;
        case CMD_FIND:
            ide_find(e, false);
            break;
        case CMD_REPEAT:
            ide_find_next(e);
            break;
        case CMD_CHANGE:
            ide_find(e, true);
            break;
        case CMD_START:
            ide_start(e);
            break;
        case CMD_RESTART:
            ide_restart(e);
            break;
        case CMD_CONTINUE:
            ide_continue(e);
            break;
        case CMD_DISPLAY:
            ide_display(e);
            break;
        case CMD_HELP_PATH:
            ide_help_path(e);
            break;
        case CMD_SYNTAX_CHECKING:
            e->options.syntax_checking = !e->options.syntax_checking;
            ide_save_options(e);
            break;
        case CMD_ABOUT:
            ide_about(e);
            break;
        case CMD_COMMAND:
            ide_modify_command(e);
            break;
        case CMD_STEP:
        case CMD_PROCEDURE_STEP:
            ide_step(e, which == CMD_PROCEDURE_STEP);
            break;
        case CMD_TRACE:
            e->debug.trace = !e->debug.trace;
            break;
        case CMD_BREAKPOINT:
            ide_toggle_breakpoint(e);
            break;
        case CMD_CLEAR_BREAKPOINTS:
            rbe_debug_clear(&e->debug);
            break;
        case CMD_NEXT_STATEMENT:
            ide_set_next_statement(e);
            break;
        case CMD_MAKE_EXE:
            ide_make_exe(e);
            break;
        case CMD_HELP_INDEX:
            ide_help_show(e, IDE_HELP_INDEX, true);
            break;
        case CMD_HELP_CONTENTS:
            ide_help_show(e, IDE_HELP_CONTENTS, true);
            break;
        case CMD_HELP_TOPIC:
        {
            int topic = ide_help_word(e, NULL, 0);

            if(topic >= 0) ide_help_show(e, topic, true);

            break;
        }
        case CMD_HELP_USING:
            ide_help_show(e, IDE_HELP_USING, true);
            break;
        default:
            not_yet(e);
            break;
    }
}

/** QBasic's keys outside the menus. True when @p ev was one. */
static bool shortcut(ide *e, const tui_event *ev)
{
    bool shift = ev->modifiers & TUI_MOD_SHIFT, ctrl = ev->modifiers & TUI_MOD_CTRL;

    if(ev->kind != TUI_EVENT_KEY) return false;

    switch(ev->key)
    {
        case TUI_KEY_F1:
            if(shift)
                ide_help_show(e, IDE_HELP_USING, true);
            else if(ev->modifiers & TUI_MOD_ALT)
            {
                if(e->help_open && rbe_help_back(&e->help)) return true;
            }
            else if(ctrl)
            {
                if(e->help_open) rbe_help_show(&e->help, rbh_next(e->help_file, rbe_help_topic(&e->help)));
            }
            else
            {
                // F1 on a keyword: its help, the cursor staying where it is (measured on QBasic 1.1); on another
                // word, nothing.
                int topic = ide_help_word(e, NULL, 0);

                if(topic >= 0) ide_help_show(e, topic, false);
            }
            return true;
        case TUI_KEY_F1 + 1:
            if(shift || ctrl)
            {
                // Shift+F2 and Ctrl+F2: the next and the previous procedure.
                rbf_program *prog = e->doc.prog;
                ide_window  *w    = &e->views[e->active < 2 ? e->active : 0];
                uint32_t     at   = 0;

                for(uint32_t i = 0; i < prog->nprocs; i++)
                    if(prog->procs[i] == w->view.proc) at = i;

                at = (at + (shift ? 1 : prog->nprocs - 1)) % prog->nprocs;
                ide_show_proc(e, prog->procs[at]);
            }
            else
                ide_subs(e);
            return true;
        case TUI_KEY_F1 + 2:
            ide_find_next(e);
            return true;
        case TUI_KEY_F1 + 3:
            ide_output_screen(e);
            return true;
        case TUI_KEY_F1 + 4:
            if(shift)
                ide_start(e);
            else
                ide_continue(e);
            return true;
        case TUI_KEY_F1 + 5:
            window_next(e, shift ? -1 : 1);
            return true;
        case '+':
        case '-':
            // Alt+Plus and Alt+Minus: the active window a row taller or shorter, as QBasic's.
            if(!(ev->modifiers & TUI_MOD_ALT) || e->zoomed || e->help_open) return false;

            rbe_layout_grow(&e->wins, e->active, ev->key == '+' ? 1 : -1);
            ide_layout(e);
            return true;
        case TUI_KEY_F1 + 7:
            if(shift || ctrl) return false;
            ide_step(e, false);
            return true;
        case TUI_KEY_F1 + 8:
            if(shift || ctrl) return false;
            ide_toggle_breakpoint(e);
            return true;
        case TUI_KEY_F1 + 9:
            if(ctrl)
            {
                e->zoomed = !e->zoomed;
                ide_layout(e);
                return true;
            }
            if(shift) return false;
            ide_step(e, true);
            return true;
        default:
            return false;
    }
}

/* ---- The IDE ---------------------------------------------------------------------------------------------------- */

/** RBASIC.INI beside RBASIC.EXE, or in \DOS64 on COMSPEC's drive. */
static void ini_path(const char *program, char *out, size_t size)
{
    const char *slash = program ? strrchr(program, '\\') : NULL;

    if(slash)
    {
        snprintf(out, size, "%.*s\\RBASIC.INI", (int)(slash - program), program);
        return;
    }

    const char *comspec = getenv("COMSPEC");
    char        drive   = comspec && isalpha((unsigned char)comspec[0]) && comspec[1] == ':' ? comspec[0] : 'C';

    snprintf(out, size, "%c:\\DOS64\\RBASIC.INI", drive);
}

static void load_options(ide *e)
{
    rbe_options_default(&e->options, tui_syntax_colours, e->mono);

    FILE *f = fopen(e->ini_path, "rb");

    if(!f) return;

    char   text[4096];
    size_t n = fread(text, 1, sizeof(text), f);

    fclose(f);

    rbe_options_parse(&e->options, text, n);

    // /B keeps the black and white colours and the program in one, whatever RBASIC.INI says.
    if(e->mono)
    {
        rbe_options mono;

        rbe_options_default(&mono, tui_syntax_colours, true);
        e->options.normal     = mono.normal;
        e->options.current    = mono.current;
        e->options.breakpoint = mono.breakpoint;
        e->options.highlight  = false;
        memcpy(e->options.syntax, mono.syntax, sizeof(mono.syntax));
    }
}

void ide_save_options(ide *e)
{
    char        text[4096];
    rbe_options kept = e->options;

    // /B's colours are not the user's: the file keeps the colours it has.
    if(e->mono)
    {
        FILE  *old = fopen(e->ini_path, "rb");
        size_t len = old ? fread(text, 1, sizeof(text), old) : 0;

        if(old) fclose(old);

        rbe_options_default(&kept, tui_syntax_colours, false);
        rbe_options_parse(&kept, text, len);
        kept.scroll_bars     = e->options.scroll_bars;
        kept.tab_stops       = e->options.tab_stops;
        kept.syntax_checking = e->options.syntax_checking;
        memcpy(kept.help_path, e->options.help_path, sizeof(kept.help_path));
    }

    size_t n = rbe_options_format(&kept, text, sizeof(text));
    FILE  *f = fopen(e->ini_path, "wb");

    if(!f) return;

    fwrite(text, 1, n < sizeof(text) ? n : sizeof(text) - 1, f);
    fclose(f);
}

/** Reads what DOS's screen shows, the output screen before any program ran. */
void ide_capture_output(ide *e)
{
    dos64_video_mode mode;

    if(dos64_video_get_mode(&mode) < 0 || mode.graphics) return;

    int rows = (int)mode.rows, cols = (int)mode.columns;

    if(rows > 50) rows = 50;
    if(cols > 80) cols = 80;

    uint16_t *cells = realloc(e->output, (size_t)rows * cols * sizeof(uint16_t));

    if(!cells) return;

    e->output      = cells;
    e->output_rows = rows;
    e->output_cols = cols;

    for(int r = 0; r < rows; r++) dos64_video_read_cells((unsigned)r, 0, cells + (size_t)r * cols, (size_t)cols);

    dos64_video_get_cursor(0, &e->output_row, &e->output_col, NULL);
}

void ide_edit_begin(ide *e)
{
    rbe_journal_clear(&e->journal);
    e->doc.journal = e->machine && e->resumable ? &e->journal : NULL;
    e->edit_from   = e->doc.generation;
}

/** A key, a click or a menu's command. */
static void dispatch(ide *e, tui_event *ev)
{
    if(ide_menu_opens(e, ev))
    {
        int which = ide_menu_run(e, ev);

        // The menu's title stays highlighted while its command runs, as in QBasic.
        if(which) command(e, which);

        e->menu_shown = -1;
        return;
    }

    if(ev->kind == TUI_EVENT_MOUSE)
    {
        mouse(e, ev);
        return;
    }

    if(e->active == 3 && ide_help_key(e, ev)) return;

    if(!shortcut(e, ev)) editor_key(e, ev);
}

int ide_main(const ide_args *args)
{
    static ide e;

    e.menu_shown = -1;
    e.mono       = args->mono;
    e.nohi       = args->nohi;
    e.mbf        = args->mbf;
    e.envp       = args->envp;

    if(args->command) snprintf(e.command, sizeof(e.command), "%s", args->command);
    ini_path(args->program, e.ini_path, sizeof(e.ini_path));

    const char *slash = args->program ? strrchr(args->program, '\\') : NULL;

    if(slash) snprintf(e.exe_dir, sizeof(e.exe_dir), "%.*s", (int)(slash - args->program), args->program);

    load_options(&e);

    if(e.nohi) e.options.highlight = false;

    if(!rbd_init(&e.host))
    {
        printf("%s\n", "Out of memory");
        return 1;
    }

    e.host.ide = true;
    ide_capture_output(&e);

    // /H: the most lines the display has, put back on the way out.
    dos64_video_mode mode = {0};
    bool             rows_changed =
        args->most && dos64_video_get_mode(&mode) >= 0 && mode.rows < 50 && dos64_video_text_rows(50) >= 0;

    e.theme = e.mono ? tui_theme_mono : tui_theme_dos;

    // QBasic's fields are the dialog's colour, and its dialogs show their letters only with Alt.
    e.theme.field         = e.theme.dialog;
    e.theme.field_focused = e.theme.dialog;
    e.theme.dialog_hotkey = e.theme.dialog;
    e.theme.button_hotkey = e.theme.button;
    e.theme.status        = e.mono ? 0x70 : 0x3F;
    e.theme.status_hotkey = e.theme.status;

    if(!tui_dos64_open(&e.screen, &e.theme))
    {
        printf("RBASIC cannot use the screen.\n");
        return 1;
    }

    dos64_video_blink(0);
    e.rows = (int)e.screen.rows;

    e.doc.prog           = rbf_program_new();
    e.immediate_doc.prog = rbf_program_new();

    if(!e.doc.prog || !e.immediate_doc.prog)
    {
        tui_dos64_close(&e.screen);
        printf("%s\n", "Out of memory");
        return 1;
    }

    e.nviews = 1;
    rbe_layout_init(&e.wins, (int)e.screen.rows);
    rbe_view_init(&e.views[0].view, &e.doc, e.doc.prog->procs[0]);
    rbe_view_init(&e.immediate.view, &e.immediate_doc, e.immediate_doc.prog->procs[0]);
    rbe_view_init(&e.help_window.view, &e.immediate_doc, e.immediate_doc.prog->procs[0]);
    ide_layout(&e);

    if(args->file)
    {
        char        path[IDE_PATH];
        const char *base = args->file;

        for(const char *p = args->file; *p; p++)
            if(*p == '\\' || *p == '/' || *p == ':') base = p + 1;

        snprintf(path, sizeof(path), strchr(base, '.') ? "%s" : "%s.BAS", args->file);
        ide_redraw(&e);

        if(ide_load(&e, path) && args->run)
        {
            e.run_switch = true;
            ide_start(&e);
            e.run_switch = false;
        }
    }

    tui_event ev;

    while(!e.quit)
    {
        ide_redraw(&e);

        if(!tui_event_next(&e.screen, &ev, true)) continue;

        // An edit of a stopped program is checked when it is made, as QBasic does (D340).
        ide_edit_begin(&e);
        dispatch(&e, &ev);
        ide_after_edit(&e);
    }

    ide_run_end(&e);
    dos64_video_blink(1);
    tui_dos64_close(&e.screen);

    if(rows_changed) dos64_video_text_rows(mode.rows);

    // DOS's screen is the output screen, as QBasic leaves it.
    if(e.output) ide_put_output(&e);

    if(e.mouse_hidden) dos64_mouse_show();

    rbe_journal_free(&e.journal);
    rbf_program_free(e.doc.prog);
    rbf_program_free(e.immediate_doc.prog);
    rbe_help_free(&e.help);
    rbh_close(e.help_file);
    rbe_debug_free(&e.debug);
    return 0;
}