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
 * @file view.c
 * @brief EDIT's windows: drawing documents and editing them from the keyboard and the mouse.
 *
 * Each window shows a document in a frame, its name on top, a scroll bar on the right and one at the bottom. Text is
 * drawn in the screen's code page from its UTF-8, coloured by the document's syntax, the selection reversed; in a
 * double-byte code page a character that is a pair takes two cells, and the cursor, columns and typing take it whole.
 * The keys are MS-DOS EDIT's: the arrows and their Ctrl forms, Shift to select, Shift+Del, Ctrl+Ins and Shift+Ins for
 * the clipboard, and the WordStar keys (Ctrl+E, X, S, D, A, F, R, C, W, G, H, T, Y, N, V, P, the Ctrl+Q and Ctrl+K
 * prefixes and four bookmarks). Ctrl+Z undoes and Ctrl+Shift+Z redoes.
 *
 * With the mouse, a click puts the cursor in the text, Shift and a click or a drag selects, and dragging past the
 * window's top or bottom scrolls it; the scroll bars' arrows and tracks move a line or a page, held down they repeat,
 * and their thumbs can be dragged; the wheel scrolls the window under the pointer.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "edit.h"

// ----- Selection

bool has_selection(const pane *p) { return ed_pos_compare(p->cursor, p->anchor) != 0; }

void selection(const pane *p, ed_pos *from, ed_pos *to)
{
    if(ed_pos_compare(p->anchor, p->cursor) <= 0)
    {
        *from = p->anchor;
        *to   = p->cursor;
    }
    else
    {
        *from = p->cursor;
        *to   = p->anchor;
    }
}

// ----- Syntax states

/** Makes the syntax states known up to @p line. */
static void ensure_states(document *d, size_t line)
{
    if(!d->syntax) return;

    size_t need = d->buffer.count + 1;

    if(d->states_size < need)
    {
        unsigned *bigger = realloc(d->states, need * 2 * sizeof(unsigned));

        if(!bigger) return;

        d->states      = bigger;
        d->states_size = need * 2;
    }

    if(!d->states_valid)
    {
        d->states[0]    = 0;
        d->states_valid = 1;
    }

    static uint8_t *classes;
    static size_t   classes_size;

    while(d->states_valid <= line && d->states_valid <= d->buffer.count - 1 + 1 && d->states_valid < need)
    {
        size_t         l    = d->states_valid - 1;
        const ed_line *text = &d->buffer.lines[l];

        if(classes_size < text->length + 1)
        {
            uint8_t *bigger = realloc(classes, text->length + 1);

            if(!bigger) return;

            classes      = bigger;
            classes_size = text->length + 1;
        }

        d->states[d->states_valid] = ed_syntax_line(d->syntax, d->states[l], text->text, text->length, classes);
        d->states_valid++;
    }
}

void document_changed(editor *e, document *d, size_t from_line)
{
    (void)e;

    if(d->states_valid > from_line + 1) d->states_valid = from_line + 1;
}

// ----- Drawing

static uint8_t class_colour(const editor *e, uint8_t cls)
{
    static const uint8_t items[ED_SYN_COUNT] = {[ED_SYN_NORMAL]       = COLOUR_TEXT,
                                                [ED_SYN_KEYWORD]      = COLOUR_SYNTAX + TUI_SYNTAX_KEYWORD,
                                                [ED_SYN_TYPE]         = COLOUR_SYNTAX + TUI_SYNTAX_TYPE,
                                                [ED_SYN_COMMENT]      = COLOUR_SYNTAX + TUI_SYNTAX_COMMENT,
                                                [ED_SYN_STRING]       = COLOUR_SYNTAX + TUI_SYNTAX_STRING,
                                                [ED_SYN_NUMBER]       = COLOUR_SYNTAX + TUI_SYNTAX_NUMBER,
                                                [ED_SYN_PREPROCESSOR] = COLOUR_SYNTAX + TUI_SYNTAX_DIRECTIVE,
                                                [ED_SYN_FUNCTION]     = COLOUR_SYNTAX + TUI_SYNTAX_FUNCTION,
                                                [ED_SYN_OPERATOR]     = COLOUR_SYNTAX + TUI_SYNTAX_OPERATOR,
                                                [ED_SYN_LABEL]        = COLOUR_SYNTAX + TUI_SYNTAX_LABEL,
                                                [ED_SYN_NAME]         = COLOUR_SYNTAX + TUI_SYNTAX_NAME};

    return e->colours[cls < ED_SYN_COUNT ? items[cls] : COLOUR_TEXT];
}

/**
 * The screen's bytes for a character, one a cell: itself below 80h, else the code page's byte, or in a double-byte
 * code page its lead and trail byte, which the screen draws across two cells (D056), else '?'. Returns how many.
 */
static size_t screen_bytes(const editor *e, uint32_t c, uint8_t *bytes)
{
    size_t n;

    bytes[0] = (uint8_t)c;

    if(c < 0x80) return 1;

    n = nls_codepage_encode(e->codepage, NULL, c, (char *)bytes);

    if(n) return n;

    bytes[0] = '?';
    return 1;
}

static void draw_scroll_bars(editor *e, const pane *p, const document *d, tui_rect text)
{
    tui_screen *s      = &e->screen;
    uint8_t     colour = e->colours[COLOUR_SCROLL];
    int         right  = p->area.column + p->area.columns - 1;
    int         bottom = p->area.row + p->area.rows - 1;

    // The vertical bar, on the right edge.
    if(text.rows >= 3)
    {
        tui_put(s, text.row, right, 0x18, colour);
        tui_put(s, text.row + text.rows - 1, right, 0x19, colour);

        int    track = text.rows - 2;
        size_t lines = d->buffer.count > 1 ? d->buffer.count - 1 : 1;
        int    thumb = (int)(p->cursor.line * (size_t)(track - 1) / lines);

        for(int r = 0; r < track; r++)
            tui_put(s, text.row + 1 + r, right, tui_line(s, r == thumb ? 0xDB : 0xB0), colour);
    }

    // The horizontal one, on the bottom edge.
    if(text.columns >= 3)
    {
        tui_put(s, bottom, text.column, 0x1B, colour);
        tui_put(s, bottom, text.column + text.columns - 1, 0x1A, colour);

        int track = text.columns - 2;
        int thumb = (int)(p->left * (size_t)(track - 1) / 255);

        if(thumb >= track) thumb = track - 1;

        for(int c = 0; c < track; c++)
            tui_put(s, bottom, text.column + 1 + c, tui_line(s, c == thumb ? 0xDB : 0xB0), colour);
    }
}

/** Where a window's text goes, inside its frame. */
static tui_rect text_area(const pane *p)
{ return (tui_rect){p->area.row + 1, p->area.column + 1, p->area.rows - 2, p->area.columns - 2}; }

void draw_pane(editor *e, int index)
{
    pane       *p     = &e->panes[index];
    document   *d     = &e->documents[p->document];
    tui_screen *s     = &e->screen;
    tui_rect    t     = text_area(p);
    uint8_t     frame = e->colours[COLOUR_FRAME];
    char        title[PATH_SIZE + 8], name[PATH_SIZE];

    // The frame, with the document's name; the active window's name stands out.
    tui_frame(s, p->area, frame, false, NULL, frame);
    document_title(e, d, true, name, sizeof(name));
    snprintf(title, sizeof(title), " %s ", name);

    int width = (int)strlen(title);

    if(width > p->area.columns - 4) width = p->area.columns - 4;

    tui_text(s, p->area.row, p->area.column + (p->area.columns - width) / 2, width, title,
             index == e->active ? (uint8_t)((frame >> 4) | (frame << 4)) : frame, false);

    ensure_states(d, p->top + (size_t)t.rows);

    ed_pos   from, to;
    bool     selecting    = has_selection(p);
    uint8_t *classes      = NULL;
    size_t   classes_size = 0;

    selection(p, &from, &to);

    for(int r = 0; r < t.rows; r++)
    {
        size_t number = p->top + (size_t)r;

        tui_fill(s, (tui_rect){t.row + r, t.column, 1, t.columns}, ' ', e->colours[COLOUR_TEXT]);

        if(number >= d->buffer.count) continue;

        const ed_line *line = &d->buffer.lines[number];

        if(e->highlight && d->syntax && number + 1 < d->states_valid + 1)
        {
            if(classes_size < line->length + 1)
            {
                free(classes);
                classes      = malloc(line->length + 1);
                classes_size = classes ? line->length + 1 : 0;
            }

            if(classes && number < d->states_valid)
                ed_syntax_line(d->syntax, d->states[number], line->text, line->length, classes);
            else if(classes)
                memset(classes, 0, line->length);
        }

        size_t column = 0;

        for(size_t i = 0; i < line->length && column < p->left + (size_t)t.columns;)
        {
            uint32_t c;
            size_t   n = nls_utf8_decode(line->text + i, line->length - i, &c);

            if(!n)
            {
                c = (uint8_t)line->text[i];
                n = 1;
            }

            ed_pos  at       = {number, i};
            bool    selected = selecting && ed_pos_compare(at, from) >= 0 && ed_pos_compare(at, to) < 0;
            uint8_t colour   = selected                               ? e->colours[COLOUR_SELECTED]
                               : e->highlight && d->syntax && classes ? class_colour(e, classes[i])
                                                                      : e->colours[COLOUR_TEXT];
            uint8_t bytes[2] = {' ', ' '};
            size_t  cells    = c == '\t' ? e->tab - column % e->tab : screen_bytes(e, c, bytes);
            size_t  right    = p->left + (size_t)t.columns;

            // A wide character cut by either edge of the window shows as blanks: half a pair is not a character.
            bool pair = cells == 2 && c != '\t';

            if(pair && column >= p->left && column + 2 <= right)
            {
                tui_put_pair(s, t.row + r, t.column + (int)(column - p->left), bytes[0], bytes[1], colour);
                column += 2;
            }
            else
                for(size_t k = 0; k < cells; k++, column++)
                    if(column >= p->left && column < right)
                        tui_put(s, t.row + r, t.column + (int)(column - p->left), c == '\t' || pair ? ' ' : bytes[0],
                                colour);

            i += n;
        }

        // A selection that goes on past the line's end shows it.
        ed_pos end = {number, line->length};

        if(selecting && ed_pos_compare(end, from) >= 0 && ed_pos_compare(end, to) < 0 && column >= p->left &&
           column < p->left + (size_t)t.columns)
            tui_put(s, t.row + r, t.column + (int)(column - p->left), ' ', e->colours[COLOUR_SELECTED]);
    }

    free(classes);
    draw_scroll_bars(e, p, d, t);
}

void place_cursor(editor *e)
{
    pane     *p    = active_pane(e);
    document *d    = active_document(e);
    tui_rect  t    = text_area(p);
    size_t    col  = ed_column(&d->buffer.lines[p->cursor.line], p->cursor.offset, e->tab, e->codepage);
    int       row  = t.row + (int)(p->cursor.line - p->top);
    int       cell = t.column + (int)(col - p->left);

    tui_flush(&e->screen);

    // The wheel may have scrolled the cursor out of its window.
    bool inside = row >= t.row && row < t.row + t.rows && col >= p->left && cell < t.column + t.columns;

    tui_cursor(&e->screen, row, cell, inside);
}

// ----- Moving

void keep_visible(editor *e, pane *p)
{
    document *d   = &e->documents[p->document];
    tui_rect  t   = text_area(p);
    size_t    col = ed_column(&d->buffer.lines[p->cursor.line], p->cursor.offset, e->tab, e->codepage);

    if(p->cursor.line < p->top) p->top = p->cursor.line;
    if(t.rows > 0 && p->cursor.line >= p->top + (size_t)t.rows) p->top = p->cursor.line - (size_t)t.rows + 1;

    // The whole of a wide character the cursor is on, not only its first cell.
    const ed_line *line  = &d->buffer.lines[p->cursor.line];
    size_t         width = 1;

    if(p->cursor.offset < line->length && line->text[p->cursor.offset] != '\t')
        width = ed_column(line, ed_next_char(line, p->cursor.offset), e->tab, e->codepage) - col;

    if(col < p->left) p->left = col;
    if(t.columns > 0 && col + width > p->left + (size_t)t.columns) p->left = col + width - (size_t)t.columns;
}

/** Puts the cursor at @p at, extending the selection when @p extend, else ending it. */
static void move_to(editor *e, pane *p, ed_pos at, bool extend, bool keep_column)
{
    document *d = &e->documents[p->document];

    p->cursor = at;

    if(!extend) p->anchor = at;
    if(!keep_column) p->want_column = ed_column(&d->buffer.lines[at.line], at.offset, e->tab, e->codepage);

    ed_break_merge(&d->buffer);
    keep_visible(e, p);
}

static ed_pos line_at_column(editor *e, document *d, size_t line, size_t column)
{ return (ed_pos){line, ed_offset_at(&d->buffer.lines[line], column, e->tab, e->codepage)}; }

static void vertical(editor *e, pane *p, long lines, bool extend)
{
    document *d    = &e->documents[p->document];
    long      line = (long)p->cursor.line + lines;

    if(line < 0) line = 0;
    if(line >= (long)d->buffer.count) line = (long)d->buffer.count - 1;

    move_to(e, p, line_at_column(e, d, (size_t)line, p->want_column), extend, true);
}

void go_to_line(editor *e, size_t line)
{
    pane     *p = active_pane(e);
    document *d = active_document(e);

    if(line >= d->buffer.count) line = d->buffer.count - 1;

    move_to(e, p, (ed_pos){line, 0}, false, false);
}

// ----- Editing

/** Whether the document may change; says why not once. */
static bool writable(editor *e, document *d)
{
    if(!d->read_only) return true;

    show_message(e, "This document is read-only.", false);
    return false;
}

/** After a change from @p line on: every window on the document is kept inside it. */
static void changed(editor *e, document *d, size_t line)
{
    document_changed(e, d, line);

    for(int i = 0; i < e->pane_count; i++)
    {
        pane *p = &e->panes[i];

        if(&e->documents[p->document] != d) continue;

        if(p->cursor.line >= d->buffer.count) p->cursor = (ed_pos){d->buffer.count - 1, 0};
        if(p->anchor.line >= d->buffer.count) p->anchor = p->cursor;
        if(p->cursor.offset > d->buffer.lines[p->cursor.line].length)
            p->cursor.offset = d->buffer.lines[p->cursor.line].length;
        if(p->anchor.offset > d->buffer.lines[p->anchor.line].length)
            p->anchor.offset = d->buffer.lines[p->anchor.line].length;
    }
}

static bool delete_selection(editor *e, pane *p)
{
    document *d = &e->documents[p->document];
    ed_pos    from, to;

    if(!has_selection(p)) return false;

    selection(p, &from, &to);
    ed_delete(&d->buffer, from, to);
    p->cursor = p->anchor = from;
    changed(e, d, from.line);
    return true;
}

static void insert_text(editor *e, pane *p, const char *text, size_t length)
{
    document *d = &e->documents[p->document];
    ed_pos    end;

    if(!writable(e, d)) return;

    bool grouped = has_selection(p) || memchr(text, '\n', length);

    if(grouped) ed_group_begin(&d->buffer);

    delete_selection(e, p);

    size_t line = p->cursor.line;

    if(ed_insert(&d->buffer, p->cursor, text, length, &end)) p->cursor = p->anchor = end;

    if(grouped) ed_group_end(&d->buffer);

    changed(e, d, line);
    p->want_column = ed_column(&d->buffer.lines[p->cursor.line], p->cursor.offset, e->tab, e->codepage);
    keep_visible(e, p);
}

/** Types a character. */
static void type_char(editor *e, pane *p, uint32_t c)
{
    document *d = &e->documents[p->document];
    char      utf8[4];
    size_t    n = nls_utf8_encode(c, utf8);

    if(!n || !writable(e, d)) return;

    // Overwriting replaces the character under the cursor, but never a line's end.
    if(e->screen.overtype && !has_selection(p) && p->cursor.offset < d->buffer.lines[p->cursor.line].length)
    {
        ed_line *line = &d->buffer.lines[p->cursor.line];

        ed_group_begin(&d->buffer);
        ed_delete(&d->buffer, p->cursor, (ed_pos){p->cursor.line, ed_next_char(line, p->cursor.offset)});
        insert_text(e, p, utf8, n);
        ed_group_end(&d->buffer);
        return;
    }

    insert_text(e, p, utf8, n);
}

/**
 * Types a byte of the screen's code page. In a double-byte code page a lead byte waits for the trail byte the keyboard
 * gives after it, as CON delivers a typed pair (D056), and the two are one character.
 */
static void type_byte(editor *e, pane *p, uint8_t byte)
{
    if(nls_is_lead_byte(e->codepage, byte))
    {
        e->lead = byte;
        return;
    }

    type_char(e, p, nls_byte_to_unicode(e->codepage, byte));
}

/** A lead byte typed before and the trail byte after it. */
static void type_pair(editor *e, pane *p, uint8_t lead, uint8_t trail)
{
    char     pair[2] = {(char)lead, (char)trail};
    uint32_t c;

    if(nls_codepage_decode(e->codepage, NULL, pair, 2, &c) == 2) type_char(e, p, c);
}

/** A new line, indented as the one it leaves, as EDIT does. */
static void new_line(editor *e, pane *p, bool move)
{
    document      *d      = &e->documents[p->document];
    const ed_line *line   = &d->buffer.lines[p->cursor.line];
    size_t         indent = 0;

    while(indent < line->length && (line->text[indent] == ' ' || line->text[indent] == '\t')) indent++;

    if(indent > p->cursor.offset) indent = p->cursor.offset;

    char *text = malloc(indent + 1);

    if(!text) return;

    text[0] = '\n';
    memcpy(text + 1, line->text, indent);

    ed_pos at = p->cursor;

    insert_text(e, p, text, indent + 1);
    free(text);

    // Ctrl+N opens a line and stays.
    if(!move) move_to(e, p, at, false, false);
}

static void delete_range(editor *e, pane *p, ed_pos from, ed_pos to)
{
    document *d = &e->documents[p->document];

    if(!writable(e, d)) return;

    ed_delete(&d->buffer, from, to);
    p->cursor = p->anchor = ed_pos_compare(from, to) < 0 ? from : to;
    changed(e, d, p->cursor.line);
    keep_visible(e, p);
}

static void delete_char(editor *e, pane *p, bool backward)
{
    document      *d    = &e->documents[p->document];
    const ed_line *line = &d->buffer.lines[p->cursor.line];

    if(!writable(e, d)) return;

    if(delete_selection(e, p))
    {
        keep_visible(e, p);
        return;
    }

    ed_pos at = p->cursor, other = at;

    if(backward)
    {
        if(at.offset)
            other.offset = ed_prev_char(line, at.offset);
        else if(at.line)
            other = (ed_pos){at.line - 1, d->buffer.lines[at.line - 1].length};
    }
    else if(at.offset < line->length)
        other.offset = ed_next_char(line, at.offset);
    else if(at.line + 1 < d->buffer.count)
        other = (ed_pos){at.line + 1, 0};

    delete_range(e, p, other, at);
}

/** Tab and Shift+Tab: a tab stop's blanks or a tab; over a selection of lines, they are indented or not. */
static void tab(editor *e, pane *p, bool back)
{
    document *d = &e->documents[p->document];
    ed_pos    from, to;

    if(!writable(e, d)) return;

    selection(p, &from, &to);

    if(!back && !(has_selection(p) && from.line != to.line))
    {
        char   blanks[64];
        size_t column = ed_column(&d->buffer.lines[p->cursor.line], p->cursor.offset, e->tab, e->codepage);
        size_t n      = e->insert_tabs ? 1 : e->tab - column % e->tab;

        if(n > sizeof(blanks)) n = sizeof(blanks);

        memset(blanks, e->insert_tabs ? '\t' : ' ', n);
        insert_text(e, p, blanks, n);
        return;
    }

    // The lines of the selection; a selection ending at a line's start leaves that line out.
    size_t last = to.line > from.line && to.offset == 0 ? to.line - 1 : to.line;

    ed_group_begin(&d->buffer);

    for(size_t l = from.line; l <= last; l++)
    {
        ed_line *line = &d->buffer.lines[l];

        if(!back)
        {
            char   blanks[64];
            size_t n = e->insert_tabs ? 1 : e->tab;

            if(n > sizeof(blanks)) n = sizeof(blanks);

            memset(blanks, e->insert_tabs ? '\t' : ' ', n);
            ed_insert(&d->buffer, (ed_pos){l, 0}, blanks, n, NULL);
        }
        else
        {
            size_t n = 0;

            if(line->length && line->text[0] == '\t')
                n = 1;
            else
                while(n < line->length && n < e->tab && line->text[n] == ' ') n++;

            if(n) ed_delete(&d->buffer, (ed_pos){l, 0}, (ed_pos){l, n});
        }
    }

    ed_group_end(&d->buffer);
    p->anchor = (ed_pos){from.line, 0};
    p->cursor = (ed_pos){last, d->buffer.lines[last].length};
    changed(e, d, from.line);
    keep_visible(e, p);
}

// ----- The clipboard

void copy(editor *e)
{
    pane     *p = active_pane(e);
    document *d = active_document(e);
    ed_pos    from, to;
    size_t    length;

    if(!has_selection(p)) return;

    selection(p, &from, &to);

    char *text = ed_text(&d->buffer, from, to, &length);

    if(!text) return;

    free(e->clipboard);
    e->clipboard        = text;
    e->clipboard_length = length;
}

void cut(editor *e)
{
    pane *p = active_pane(e);

    if(!has_selection(p) || !writable(e, active_document(e))) return;

    copy(e);
    delete_selection(e, p);
    keep_visible(e, p);
}

void paste(editor *e)
{
    if(e->clipboard) insert_text(e, active_pane(e), e->clipboard, e->clipboard_length);
}

void clear(editor *e)
{
    pane *p = active_pane(e);

    if(has_selection(p) && writable(e, active_document(e)))
    {
        delete_selection(e, p);
        keep_visible(e, p);
    }
}

void select_all(editor *e)
{
    pane     *p = active_pane(e);
    document *d = active_document(e);

    p->anchor = (ed_pos){0, 0};
    p->cursor = (ed_pos){d->buffer.count - 1, d->buffer.lines[d->buffer.count - 1].length};
    keep_visible(e, p);
}

void undo(editor *e, bool redo)
{
    pane     *p = active_pane(e);
    document *d = active_document(e);
    ed_pos    cursor;

    if(!(redo ? ed_redo(&d->buffer, &cursor) : ed_undo(&d->buffer, &cursor))) return;

    // Where the change was; the syntax is coloured again from the top, as an undo may have spanned lines.
    document_changed(e, d, 0);
    changed(e, d, 0);
    move_to(e, p, cursor, false, false);
}

/** Ctrl+Y: deletes the line, keeping it on the clipboard as EDIT does. */
static void delete_line(editor *e, pane *p)
{
    document *d    = &e->documents[p->document];
    ed_pos    from = {p->cursor.line, 0}, to;

    if(!writable(e, d)) return;

    to = p->cursor.line + 1 < d->buffer.count ? (ed_pos){p->cursor.line + 1, 0}
                                              : (ed_pos){p->cursor.line, d->buffer.lines[p->cursor.line].length};

    size_t length;
    char  *text = ed_text(&d->buffer, from, to, &length);

    if(text)
    {
        free(e->clipboard);
        e->clipboard        = text;
        e->clipboard_length = length;
    }

    delete_range(e, p, from, to);
}

// ----- Search

bool find_next(editor *e, bool repeat)
{
    pane     *p = active_pane(e);
    document *d = active_document(e);
    ed_pos    start, end, from = p->cursor;

    if(!e->find_text[0]) return false;

    // Repeating starts after the match the cursor is on.
    if(repeat && has_selection(p))
    {
        ed_pos a, b;

        selection(p, &a, &b);
        from = (e->find_flags & ED_FIND_BACKWARD) ? a : b;
    }

    if(!ed_find(&d->buffer, e->find_text, from, e->find_flags | ED_FIND_WRAP, &start, &end))
    {
        show_message(e, "Match not found.", false);
        return false;
    }

    p->anchor = start;
    p->cursor = end;
    keep_visible(e, p);
    return true;
}

// ----- Keys

static void wordstar(editor *e, pane *p, uint16_t key)
{
    document *d     = &e->documents[p->document];
    char      upper = (char)(key < 0x20 ? key + 0x40 : key >= 'a' && key <= 'z' ? key - 32 : key);

    if(e->wordstar_q)
    {
        e->wordstar_q = false;

        switch(upper)
        {
            case 'S':
                move_to(e, p, (ed_pos){p->cursor.line, 0}, false, false);
                break;
            case 'D':
                move_to(e, p, (ed_pos){p->cursor.line, d->buffer.lines[p->cursor.line].length}, false, false);
                break;
            case 'R':
                move_to(e, p, (ed_pos){0, 0}, false, false);
                break;
            case 'C':
                move_to(e, p, (ed_pos){d->buffer.count - 1, d->buffer.lines[d->buffer.count - 1].length}, false, false);
                break;
            case 'E':
                move_to(e, p, (ed_pos){p->top, 0}, false, false);
                break;
            case 'X':
            {
                size_t rows = (size_t)text_area(p).rows;
                size_t last = p->top + rows - 1 < d->buffer.count ? p->top + rows - 1 : d->buffer.count - 1;

                move_to(e, p, (ed_pos){last, 0}, false, false);
                break;
            }
            case 'F':
                dialog_find(e);
                break;
            case 'A':
                dialog_replace(e);
                break;
            case 'Y':
                delete_range(e, p, p->cursor, (ed_pos){p->cursor.line, d->buffer.lines[p->cursor.line].length});
                break;
            default:
                // Ctrl+Q 0 to 3: to a bookmark.
                if(upper >= '0' && upper <= '3' && e->bookmark_set[upper - '0'])
                {
                    ed_pos at = e->bookmarks[upper - '0'];

                    if(at.line < d->buffer.count)
                    {
                        if(at.offset > d->buffer.lines[at.line].length) at.offset = d->buffer.lines[at.line].length;

                        move_to(e, p, at, false, false);
                    }
                }

                break;
        }

        return;
    }

    if(e->wordstar_k)
    {
        e->wordstar_k = false;

        // Ctrl+K 0 to 3: sets a bookmark.
        if(upper >= '0' && upper <= '3')
        {
            e->bookmarks[upper - '0']    = p->cursor;
            e->bookmark_set[upper - '0'] = true;
        }
    }
}

void handle_key(editor *e, const tui_event *event)
{
    pane     *p     = active_pane(e);
    document *d     = active_document(e);
    uint16_t  key   = event->key;
    bool      shift = event->modifiers & TUI_MOD_SHIFT;
    bool      ctrl  = event->modifiers & TUI_MOD_CTRL;
    size_t    rows  = (size_t)(text_area(p).rows > 1 ? text_area(p).rows - 1 : 1);

    // The trail byte of a typed pair; any other key drops the lead byte before it.
    if(e->lead)
    {
        uint8_t lead = e->lead;

        e->lead = 0;

        if(key >= 0x40 && key < 0x100 && !(event->modifiers & TUI_MOD_ALT))
        {
            type_pair(e, p, lead, (uint8_t)key);
            return;
        }
    }

    if(e->wordstar_q || e->wordstar_k)
    {
        wordstar(e, p, key);
        return;
    }

    // Ctrl+P: the next key is typed as it is, control characters included.
    if(e->literal && key < 0x100)
    {
        e->literal = false;
        type_byte(e, p, (uint8_t)key);
        return;
    }

    switch(key)
    {
        case TUI_KEY_LEFT:
            if(ctrl)
                move_to(e, p, ed_prev_word(&d->buffer, p->cursor), shift, false);
            else if(!shift && has_selection(p))
            {
                ed_pos from, to;

                selection(p, &from, &to);
                move_to(e, p, from, false, false);
            }
            else if(p->cursor.offset)
                move_to(e, p,
                        (ed_pos){p->cursor.line, ed_prev_char(&d->buffer.lines[p->cursor.line], p->cursor.offset)},
                        shift, false);
            else if(p->cursor.line)
                move_to(e, p, (ed_pos){p->cursor.line - 1, d->buffer.lines[p->cursor.line - 1].length}, shift, false);

            return;
        case TUI_KEY_RIGHT:
            if(ctrl)
                move_to(e, p, ed_next_word(&d->buffer, p->cursor), shift, false);
            else if(!shift && has_selection(p))
            {
                ed_pos from, to;

                selection(p, &from, &to);
                move_to(e, p, to, false, false);
            }
            else if(p->cursor.offset < d->buffer.lines[p->cursor.line].length)
                move_to(e, p,
                        (ed_pos){p->cursor.line, ed_next_char(&d->buffer.lines[p->cursor.line], p->cursor.offset)},
                        shift, false);
            else if(p->cursor.line + 1 < d->buffer.count)
                move_to(e, p, (ed_pos){p->cursor.line + 1, 0}, shift, false);

            return;
        case TUI_KEY_UP:
            if(ctrl)
            {
                // Scrolls, the cursor staying in the window.
                if(p->top) p->top--;
                if(p->cursor.line >= p->top + rows + 1) vertical(e, p, -1, shift);

                return;
            }

            vertical(e, p, -1, shift);
            return;
        case TUI_KEY_DOWN:
            if(ctrl)
            {
                if(p->top + 1 < d->buffer.count) p->top++;
                if(p->cursor.line < p->top) vertical(e, p, 1, shift);

                return;
            }

            vertical(e, p, 1, shift);
            return;
        case TUI_KEY_HOME:
        {
            if(ctrl)
            {
                move_to(e, p, (ed_pos){0, 0}, shift, false);
                return;
            }

            // To the line's first text, then to its start.
            const ed_line *line   = &d->buffer.lines[p->cursor.line];
            size_t         indent = 0;

            while(indent < line->length && (line->text[indent] == ' ' || line->text[indent] == '\t')) indent++;

            move_to(e, p, (ed_pos){p->cursor.line, p->cursor.offset == indent ? 0 : indent}, shift, false);
            return;
        }
        case TUI_KEY_END:
            if(ctrl)
                move_to(e, p, (ed_pos){d->buffer.count - 1, d->buffer.lines[d->buffer.count - 1].length}, shift, false);
            else
                move_to(e, p, (ed_pos){p->cursor.line, d->buffer.lines[p->cursor.line].length}, shift, false);

            return;
        case TUI_KEY_PAGE_UP:
            if(ctrl)
            {
                p->left = p->left > (size_t)text_area(p).columns ? p->left - (size_t)text_area(p).columns : 0;
                return;
            }

            p->top = p->top > rows ? p->top - rows : 0;
            vertical(e, p, -(long)rows, shift);
            return;
        case TUI_KEY_PAGE_DOWN:
            if(ctrl)
            {
                p->left += (size_t)text_area(p).columns;
                return;
            }

            p->top = p->top + rows < d->buffer.count ? p->top + rows : p->top;
            vertical(e, p, (long)rows, shift);
            return;
        case TUI_KEY_INSERT:
            if(shift)
                paste(e);
            else if(ctrl)
                copy(e);
            else
                e->screen.overtype = !e->screen.overtype;

            return;
        case TUI_KEY_DELETE:
            if(shift)
                cut(e);
            else if(ctrl)
                delete_range(e, p, p->cursor, ed_next_word(&d->buffer, p->cursor));
            else
                delete_char(e, p, false);

            return;
        case TUI_KEY_BACKTAB:
            tab(e, p, true);
            return;
        default:
            break;
    }

    if(key >= 0x100) return;

    // Ctrl and a letter: EDIT's and WordStar's keys.
    if(key < 0x20 && key != '\r' && key != '\t' && key != 8 && key != 27)
    {
        switch(key + 0x40)
        {
            case 'E':
                vertical(e, p, -1, false);
                break;
            case 'X':
                vertical(e, p, 1, false);
                break;
            case 'S':
                handle_key(e, &(tui_event){.kind = TUI_EVENT_KEY, .key = TUI_KEY_LEFT});
                break;
            case 'D':
                handle_key(e, &(tui_event){.kind = TUI_EVENT_KEY, .key = TUI_KEY_RIGHT});
                break;
            case 'A':
                move_to(e, p, ed_prev_word(&d->buffer, p->cursor), false, false);
                break;
            case 'F':
                move_to(e, p, ed_next_word(&d->buffer, p->cursor), false, false);
                break;
            case 'R':
                handle_key(e, &(tui_event){.kind = TUI_EVENT_KEY, .key = TUI_KEY_PAGE_UP});
                break;
            case 'C':
                handle_key(e, &(tui_event){.kind = TUI_EVENT_KEY, .key = TUI_KEY_PAGE_DOWN});
                break;
            case 'W':
                handle_key(e, &(tui_event){.kind = TUI_EVENT_KEY, .key = TUI_KEY_UP, .modifiers = TUI_MOD_CTRL});
                break;
            case 'G':
                delete_char(e, p, false);
                break;
            case 'T':
                delete_range(e, p, p->cursor, ed_next_word(&d->buffer, p->cursor));
                break;
            case 'Y':
                delete_line(e, p);
                break;
            case 'N':
                new_line(e, p, false);
                break;
            case 'V':
                e->screen.overtype = !e->screen.overtype;
                break;
            case 'P':
                e->literal = true;
                break;
            case 'Q':
                e->wordstar_q = true;
                break;
            case 'K':
                e->wordstar_k = true;
                break;
            case 'L':
                find_next(e, true);
                break;
            case 'Z':
                undo(e, shift);
                break;
            default:
                break;
        }

        return;
    }

    // Alt and a key is the menus' or nobody's.
    if(event->modifiers & TUI_MOD_ALT)
    {
        if(key == 8) undo(e, shift);

        return;
    }

    switch(key)
    {
        case '\r':
            new_line(e, p, true);
            return;
        case '\t':
            tab(e, p, false);
            return;
        case 8:
            delete_char(e, p, true);
            return;
        case 27:
            return;
        default:
            type_byte(e, p, (uint8_t)key);
            return;
    }
}

// ----- The mouse

/** The window under a cell, or -1. */
static int pane_at(const editor *e, int row, int column)
{
    for(int i = 0; i < e->pane_count; i++)
    {
        const tui_rect *a = &e->panes[i].area;

        if(row >= a->row && row < a->row + a->rows && column >= a->column && column < a->column + a->columns) return i;
    }

    return -1;
}

/** The text under a cell of a window's text area, or beside it, as close as the document has. */
static ed_pos text_at(editor *e, pane *p, int row, int column)
{
    document *d     = &e->documents[p->document];
    tui_rect  t     = text_area(p);
    long      line  = (long)p->top + (row - t.row);
    long      shown = (long)p->left + (column - t.column);

    if(line < 0) line = 0;
    if(line >= (long)d->buffer.count) line = (long)d->buffer.count - 1;

    return line_at_column(e, d, (size_t)line, shown < 0 ? 0 : (size_t)shown);
}

/** A press or a held button on a window's scroll bars; true when the event was on one. */
static bool scroll_bars(editor *e, pane *p, const tui_event *event)
{
    document *d      = &e->documents[p->document];
    tui_rect  t      = text_area(p);
    int       right  = p->area.column + p->area.columns - 1;
    int       bottom = p->area.row + p->area.rows - 1;

    // The vertical bar: the arrows move a line, the track a page, the thumb is dragged.
    if(event->column == right && event->row >= t.row && event->row < t.row + t.rows && t.rows >= 3)
    {
        int    track = t.rows - 2, at = event->row - t.row - 1;
        size_t lines = d->buffer.count > 1 ? d->buffer.count - 1 : 1;
        int    thumb = (int)(p->cursor.line * (size_t)(track - 1) / lines);

        if(at < 0)
            vertical(e, p, -1, false);
        else if(at >= track)
            vertical(e, p, 1, false);
        else if(at == thumb && event->pressed)
            e->drag = DRAG_VERTICAL;
        else if(at != thumb)
            vertical(e, p, at < thumb ? -t.rows : t.rows, false);

        return true;
    }

    // The horizontal one.
    if(event->row == bottom && event->column >= t.column && event->column < t.column + t.columns && t.columns >= 3)
    {
        int track = t.columns - 2, at = event->column - t.column - 1;
        int thumb = (int)(p->left * (size_t)(track - 1) / 255);

        if(thumb >= track) thumb = track - 1;

        if(at < 0)
            p->left = p->left ? p->left - 1 : 0;
        else if(at >= track)
            p->left++;
        else if(at == thumb && event->pressed)
            e->drag = DRAG_HORIZONTAL;
        else if(at != thumb)
            p->left = at < thumb ? (p->left > (size_t)t.columns ? p->left - (size_t)t.columns : 0)
                                 : p->left + (size_t)t.columns;

        return true;
    }

    return false;
}

/** The pointer moved with the button held: the selection or a thumb follows it. */
static void drag(editor *e, pane *p, const tui_event *event)
{
    document *d = &e->documents[p->document];
    tui_rect  t = text_area(p);

    switch(e->drag)
    {
        case DRAG_TEXT:
            // Above or below the text, held or moved, it scrolls a line at a time.
            if(event->row < t.row)
                vertical(e, p, -1, true);
            else if(event->row >= t.row + t.rows)
                vertical(e, p, 1, true);
            else if(!event->repeat)
                move_to(e, p, text_at(e, p, event->row, event->column), true, false);
            break;
        case DRAG_VERTICAL:
        {
            int track = t.rows - 2, at = event->row - t.row - 1;

            if(track < 2) break;

            at = at < 0 ? 0 : at >= track ? track - 1 : at;
            move_to(e, p,
                    line_at_column(e, d, (size_t)at * (d->buffer.count - 1) / (size_t)(track - 1), p->want_column),
                    false, true);
            break;
        }
        case DRAG_HORIZONTAL:
        {
            int track = t.columns - 2, at = event->column - t.column - 1;

            if(track < 2) break;

            at      = at < 0 ? 0 : at >= track ? track - 1 : at;
            p->left = (size_t)at * 255 / (size_t)(track - 1);
            break;
        }
        default:
            break;
    }
}

void handle_mouse(editor *e, const tui_event *event)
{
    int under = pane_at(e, event->row, event->column);

    // The wheel scrolls the window under the pointer three lines a step, the cursor staying where it is.
    if(event->wheel)
    {
        if(under < 0) return;

        pane     *p    = &e->panes[under];
        document *d    = &e->documents[p->document];
        long      top  = (long)p->top + 3L * event->wheel;
        long      last = (long)d->buffer.count - 1;

        p->top = (size_t)(top < 0 ? 0 : top > last ? last : top);
        return;
    }

    if(event->released & TUI_MOUSE_LEFT)
    {
        e->drag = DRAG_NONE;
        return;
    }

    if(!(event->buttons & TUI_MOUSE_LEFT)) return;

    if(!(event->pressed & TUI_MOUSE_LEFT))
    {
        pane *p = &e->panes[e->active];

        // Held on a scroll bar's arrow or track, it repeats; dragged, the selection or the thumb follows.
        if(e->drag == DRAG_BAR && event->repeat && pane_at(e, event->row, event->column) == e->active)
            scroll_bars(e, p, event);
        else if(e->drag != DRAG_NONE && e->drag != DRAG_BAR)
            drag(e, p, event);

        return;
    }

    if(under < 0) return;

    pane *p    = &e->panes[under];
    bool  same = under == e->active;

    e->active = under;
    e->drag   = DRAG_NONE;

    if(scroll_bars(e, p, event))
    {
        if(e->drag == DRAG_NONE) e->drag = DRAG_BAR;

        return;
    }

    tui_rect t = text_area(p);

    if(event->row < t.row || event->row >= t.row + t.rows || event->column < t.column ||
       event->column >= t.column + t.columns)
        return;

    // Shift with a click extends the selection, in the window that had the cursor.
    move_to(e, p, text_at(e, p, event->row, event->column), same && (event->modifiers & TUI_MOD_SHIFT), false);
    e->drag = DRAG_TEXT;
}