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
 * @file help.c
 * @brief The help window, as QBasic 1.1's was measured: drawn above the other windows, its keys and its mouse (D336).
 *
 * Measured on QBasic 1.1 with dumps of the text screen: on 25 rows the help window takes rows 2 to 21, its title
 * "HELP: " and the topic's title, highlighted while it is active, with the maximize arrow; each View window keeps its
 * title and one row, the Immediate window its title alone. The text is grey on black from the window's first column,
 * the links' arrows bright green, a heading bright white, and the bar's link to the topic shown (Contents in the
 * contents, Index in the index) bright white whole. While active it has a vertical scroll bar alone, its thumb where
 * the cursor's row is, and the status line shows its keys and an empty place. F1 on a keyword shows its topic and
 * leaves the cursor in the View window; Shift+F1 and the Help menu make the help window active; Esc closes it.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ide/ide.h"

#define HELP_NORMAL  0x07
#define HELP_BRIGHT  0x0F
#define HELP_MARKER  0x0A
#define HELP_INVERSE 0x70

/** Reads RBASIC.HLP from @p dir (empty: the current directory). */
static rbh_file *read_help(const char *dir, size_t len)
{
    char path[IDE_PATH + 16];

    if(len)
        snprintf(path, sizeof(path), "%.*s%sRBASIC.HLP", (int)len, dir, dir[len - 1] == '\\' ? "" : "\\");
    else
        snprintf(path, sizeof(path), "RBASIC.HLP");

    FILE *f = fopen(path, "rb");

    if(!f) return NULL;

    rbh_file *file = NULL;

    if(fseek(f, 0, SEEK_END) == 0)
    {
        long size = ftell(f);

        if(size > 0 && fseek(f, 0, SEEK_SET) == 0)
        {
            void *data = malloc((size_t)size);

            if(data && fread(data, 1, (size_t)size, f) == (size_t)size) file = rbh_open(data, (size_t)size);

            free(data);
        }
    }

    fclose(f);
    return file;
}

/**
 * Finds RBASIC.HLP: in the directories of Options, Help Path, then beside RBASIC.EXE, then in the current directory.
 * With @p loud, QBasic's message when it is nowhere, and Retry looks again.
 */
static bool load(ide *e, bool loud)
{
    while(!e->help_file)
    {
        for(const char *p = e->options.help_path; *p && !e->help_file;)
        {
            size_t n = strcspn(p, ";");

            if(n) e->help_file = read_help(p, n);

            p += n + (p[n] == ';');
        }

        if(!e->help_file && e->exe_dir[0]) e->help_file = read_help(e->exe_dir, strlen(e->exe_dir));

        if(!e->help_file) e->help_file = read_help("", 0);

        if(e->help_file)
        {
            rbe_help_init(&e->help, e->help_file, (int)e->screen.columns - 2);
            break;
        }

        if(!loud) return false;

        // QBasic 1.1's message, measured, for its own file.
        ide_redraw(e);

        if(ide_message(e,
                       "File RBASIC.HLP not found.\n"
                       "Put the floppy disk with this file into the drive and\n"
                       "Retry, or change your Help path in Options+Help Path.",
                       "Retry|Cancel") != 0)
            return false;
    }

    return true;
}

bool ide_help_show(ide *e, int topic, bool activate)
{
    if(!load(e, true)) return false;

    if(topic == IDE_HELP_CONTENTS) topic = rbh_special(e->help_file, RBH_CONTENTS);
    if(topic == IDE_HELP_INDEX) topic = rbh_special(e->help_file, RBH_INDEX);
    if(topic == IDE_HELP_USING) topic = rbh_special(e->help_file, RBH_USING_HELP);

    if(!e->help_open && e->active != 3 && e->zoomed) e->zoomed = false;

    e->help_open = true;
    ide_layout(e);

    if(!rbe_help_show(&e->help, topic))
    {
        ide_message(e, "Out of memory", "OK");
        return false;
    }

    if(activate && e->active != 3)
    {
        if(e->active < 3) rbe_commit(&ide_window_active(e)->view);

        e->help_from = e->active;
        e->active    = 3;
    }

    ide_layout(e);
    return true;
}

int ide_help_word(ide *e, char *word, size_t size)
{
    if(e->active == 3)
    {
        if(word && size) word[0] = '\0';

        return e->help_file ? rbe_help_target(&e->help) : -1;
    }

    ide_window *w = ide_window_active(e);
    char        text[RBE_LINE_MAX * 2 + 2];
    size_t      n   = rbe_line_text(&w->view, w->view.cursor.line, text, sizeof(text));
    size_t      col = w->view.cursor.col;

    // The word the cursor is on, or just past, as the Help menu's Topic: shows it.
    if(word && size)
    {
        size_t from = col < n ? col : n, to;

        while(from > 0 && (isalnum((unsigned char)text[from - 1]) || strchr("$%&!#._", text[from - 1]))) from--;

        to = from;

        while(to < n && (isalnum((unsigned char)text[to]) || strchr("$%&!#._", text[to]))) to++;

        snprintf(word, size, "%.*s", (int)(to - from), text + from);
    }

    if(!load(e, word == NULL)) return -1;

    return rbh_lookup_at(e->help_file, text, (int)n, (int)col);
}

void ide_help_close(ide *e)
{
    e->help_open = false;

    if(e->active == 3)
    {
        // Back to a View window, as QBasic 1.1 does even when the help was reached from the Immediate window.
        e->active = e->help_from >= 0 && e->help_from < e->nviews ? e->help_from : 0;
        e->zoomed = false;
    }

    ide_layout(e);
}

void ide_help_copy(ide *e)
{
    size_t len  = 0;
    char  *text = rbe_help_copy(&e->help, &len);

    if(!text) return;

    free(e->clip);
    e->clip     = text;
    e->clip_len = len;
}

void ide_help_for_message(ide *e, const char *message)
{
    int topic = -1;

    if(load(e, true))
    {
        // A run-time error's message is in the list of the error messages.
        for(int err = 1; err < 256 && topic < 0; err++)
            if(!strcmp(rbi_error_text(err), message)) topic = rbh_find(e->help_file, "ERRORS");
    }

    ide_help_show(e, topic >= 0 ? topic : IDE_HELP_CONTENTS, true);
}

/* ---- Drawing ---------------------------------------------------------------------------------------------------- */

/** An attribute as /NOHI leaves it. */
static uint8_t shown(const ide *e, uint8_t a) { return e->nohi ? (uint8_t)(a & 0xF7) : a; }

void ide_help_draw(ide *e)
{
    tui_screen       *s      = &e->screen;
    const ide_window *w      = &e->help_window;
    const rbe_help   *h      = &e->help;
    const rbh_page   *p      = h->page;
    bool              active = e->active == 3;
    int               W = (int)s->columns, rows = w->rows - 1;
    char              title[128];

    if(w->rows < 1 || !p) return;

    snprintf(title, sizeof(title), "HELP: %s", rbh_title(e->help_file, p->topic));
    ide_draw_title(e, w, title, active, true, HELP_NORMAL);

    for(int r = 0; r < rows; r++)
    {
        int row = w->top + 1 + r, line = h->top + r;

        tui_put(s, row, 0, tui_line(s, 0xB3), HELP_NORMAL);

        for(int c = 0; c < W - 2; c++)
        {
            uint8_t ch = ' ', a = HELP_NORMAL;

            if(line < p->rows && c < p->width)
            {
                size_t at = (size_t)line * (size_t)p->width + (size_t)c;

                ch = p->text[at];

                switch(p->cls[at])
                {
                    case RBH_C_HEADING:
                        a = HELP_BRIGHT;
                        break;
                    case RBH_C_MARKER:
                        a = e->mono ? HELP_BRIGHT : HELP_MARKER;
                        break;
                    default:
                        break;
                }

                // The bar's link to the topic shown is bright whole, as QBasic shows Index in the index.
                int link = p->cls[at] == RBH_C_MARKER || p->cls[at] == RBH_C_LINK ? rbh_page_link_at(p, line, c) : -1;

                if(link >= 0 && p->link[link].target == p->topic) a = HELP_BRIGHT;

                if(rbe_help_selected(h, line, c)) a = HELP_INVERSE;
            }

            tui_put(s, row, 1 + c, ch, shown(e, a));
        }

        tui_put(s, row, W - 1, tui_line(s, 0xB3), HELP_NORMAL);
    }

    if(!active || rows < 3) return;

    // The vertical scroll bar: its arrows on the first and the last rows, the thumb where the cursor's row is.
    int first = w->top + 1, last = w->top + rows, track = rows - 2;
    int at = track > 0 && p->rows > 1 ? (int)((long)h->row * (track - 1) / (p->rows - 1)) : 0;

    tui_put(s, first, W - 1, 0x18, HELP_INVERSE);
    tui_put(s, last, W - 1, 0x19, HELP_INVERSE);

    for(int r = 0; r < track; r++)
        tui_put(s, first + 1 + r, W - 1, r == at ? ' ' : tui_line(s, 0xB0), r == at ? HELP_NORMAL : HELP_INVERSE);
}

void ide_help_cursor(ide *e)
{
    const rbe_help *h   = &e->help;
    int             row = e->help_window.top + 1 + h->row - h->top;

    tui_cursor(&e->screen, row, 1 + h->col, row > e->help_window.top && row < e->help_window.top + e->help_window.rows);
}

/* ---- Keys and the mouse ----------------------------------------------------------------------------------------- */

bool ide_help_key(ide *e, const tui_event *ev)
{
    rbe_help *h     = &e->help;
    bool      shift = ev->modifiers & TUI_MOD_SHIFT, ctrl = ev->modifiers & TUI_MOD_CTRL;
    bool      alt = ev->modifiers & TUI_MOD_ALT;

    if(ev->kind != TUI_EVENT_KEY) return false;

    switch(ev->key)
    {
        case 27:
            ide_help_close(e);
            return true;
        case TUI_KEY_F1:
            if(alt)
                rbe_help_back(h);
            else if(ctrl)
                rbe_help_show(h, shift ? rbh_prev(e->help_file, rbe_help_topic(h))
                                       : rbh_next(e->help_file, rbe_help_topic(h)));
            else if(shift)
                rbe_help_show(h, rbh_special(e->help_file, RBH_USING_HELP));
            else
                rbe_help_follow(h);
            return true;
        case '\r':
            rbe_help_follow(h);
            return true;
        case '\t':
            rbe_help_tab(h, shift);
            return true;
        case TUI_KEY_UP:
            if(ctrl)
                rbe_help_scroll(h, -1);
            else
                rbe_help_move(h, -1, 0, shift);
            return true;
        case TUI_KEY_DOWN:
            if(ctrl)
                rbe_help_scroll(h, 1);
            else
                rbe_help_move(h, 1, 0, shift);
            return true;
        case TUI_KEY_LEFT:
            rbe_help_move(h, 0, -1, shift);
            return true;
        case TUI_KEY_RIGHT:
            rbe_help_move(h, 0, 1, shift);
            return true;
        case TUI_KEY_HOME:
            rbe_help_goto(h, ctrl ? 0 : h->row, 0, shift);
            return true;
        case TUI_KEY_END:
            if(ctrl)
                rbe_help_goto(h, h->page ? h->page->rows - 1 : 0, 0, shift);
            else
            {
                // After the row's last character.
                int end = h->page ? h->page->width : 0;

                while(end > 0 && h->page->text[(size_t)h->row * (size_t)h->page->width + (size_t)end - 1] == ' ') end--;

                rbe_help_goto(h, h->row, end, shift);
            }
            return true;
        case TUI_KEY_PAGE_UP:
            rbe_help_page(h, -1, shift);
            return true;
        case TUI_KEY_PAGE_DOWN:
            rbe_help_page(h, 1, shift);
            return true;
        case TUI_KEY_INSERT:
            if(ctrl) ide_help_copy(e);
            return true;
        default:
            break;
    }

    // A letter goes to the next link that starts with it; other characters do nothing in the help.
    if(ev->key >= 32 && ev->key < 256 && !ctrl && !alt)
    {
        if(isalpha(ev->key)) rbe_help_letter(h, (char)ev->key);

        return true;
    }

    return false;
}

void ide_help_mouse(ide *e, const tui_event *ev)
{
    rbe_help         *h = &e->help;
    const ide_window *w = &e->help_window;
    int               W = (int)e->screen.columns;

    if(ev->wheel)
    {
        rbe_help_scroll(h, ev->wheel * 3);
        return;
    }

    if(ev->released)
    {
        e->dragging = 0;
        return;
    }

    if(!(ev->buttons & (TUI_MOUSE_LEFT | TUI_MOUSE_RIGHT))) return;

    int first = w->top + 1, last = w->top + w->rows - 1;

    // The title's maximize arrow zooms.
    if(ev->pressed && ev->row == w->top)
    {
        if(ev->column == W - 4)
        {
            e->zoomed = !e->zoomed;
            ide_layout(e);
        }

        return;
    }

    // The scroll bar's arrows and track.
    if(ev->column == W - 1 && !e->dragging)
    {
        if(ev->row == first)
            rbe_help_scroll(h, -1);
        else if(ev->row == last)
            rbe_help_scroll(h, 1);
        else if(ev->pressed && ev->row > first && ev->row < last)
            rbe_help_page(h, ev->row - first < (last - first) / 2 ? -1 : 1, false);

        return;
    }

    int row = ev->row < first ? first : ev->row > last ? last : ev->row;
    int col = ev->column < 1 ? 0 : ev->column - 1;

    rbe_help_goto(h, h->top + row - first, col, !ev->pressed || (ev->modifiers & TUI_MOD_SHIFT));
    e->dragging = 1;

    // The right button, or a double click, follows a link or looks the word up, as F1.
    if((ev->pressed & TUI_MOUSE_RIGHT) || ev->double_click)
    {
        e->dragging = 0;
        rbe_help_follow(h);
    }
}