// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file views.c
 * @brief The views: tabs, tables, trees, gauges and graphs, and the scroll bar they share.
 *
 * A view is drawn where the program says and takes the events it gives it; it keeps nothing but what its structure
 * holds, so the program decides the layout and which view has the focus. The scroll bars look and work as the
 * dialogs' lists': arrows that scroll a line, a track that scrolls a page, and the wheel three lines.
 */

#include <string.h>

#include <tui/tui.h>

#define WHEEL_LINES 3

static int clamp(int value, int low, int high) { return value < low ? low : value > high ? high : value; }

static bool inside(tui_rect r, int row, int column)
{ return row >= r.row && row < r.row + r.rows && column >= r.column && column < r.column + r.columns; }

/** Where a scroll bar's thumb is on its track. */
static int thumb_of(int height, int top, int total, int shown)
{
    int track = height - 2;

    if(track < 1 || total <= shown) return 0;

    return clamp(top * (track - 1) / (total - shown), 0, track - 1);
}

void tui_scroll_bar(tui_screen *screen, int row, int column, int height, int top, int total, int shown,
                    uint8_t attribute)
{
    if(height < 3) return;

    int thumb = thumb_of(height, top, total, shown);

    tui_put(screen, row, column, 0x18, attribute);
    tui_put(screen, row + height - 1, column, 0x19, attribute);

    for(int r = 0; r < height - 2; r++)
        tui_put(screen, row + 1 + r, column, tui_line(screen, r == thumb ? 0xDB : 0xB0), attribute);
}

/** How a click on a scroll bar at line @p line of it moves the first line shown: by a line, a page, or to the thumb. */
static int scroll_click(int line, int height, int top, int total, int shown)
{
    if(line <= 0) return top - 1;

    if(line >= height - 1) return top + 1;

    int thumb = thumb_of(height, top, total, shown);

    return line - 1 < thumb ? top - shown : line - 1 > thumb ? top + shown : top;
}

// ----- Tabs

/** The cells a tab takes: its label with a blank each side. */
static int tab_width(const char *label) { return tui_label_width(label) + 2; }

void tui_tabs_draw(tui_screen *screen, int row, int column, int width, const tui_tabs *tabs, bool focused)
{
    const tui_theme *t  = screen->theme;
    int              at = column;

    tui_fill(screen, (tui_rect){row, column, 1, width}, ' ', t->tab);

    for(unsigned i = 0; i < tabs->count && at < column + width; i++)
    {
        bool    selected = (int)i == tabs->selected;
        uint8_t normal = selected ? t->tab_selected : t->tab, hot = selected ? t->tab_selected : t->tab_hotkey;

        if(at + tab_width(tabs->labels[i]) > column + width) break;

        tui_put(screen, row, at, selected && focused ? 0x10 : ' ', normal);
        at++;
        at += tui_label(screen, row, at, tabs->labels[i], normal, hot);
        tui_put(screen, row, at, selected && focused ? 0x11 : ' ', normal);
        at++;
    }
}

bool tui_tabs_event(tui_tabs *tabs, int row, int column, int width, const tui_event *e, bool focused)
{
    int old = tabs->selected, count = (int)tabs->count;

    if(!count) return false;

    if(e->kind == TUI_EVENT_KEY)
    {
        bool ctrl = e->modifiers & TUI_MOD_CTRL;

        if((ctrl && e->key == TUI_KEY_PAGE_DOWN) || (focused && e->key == TUI_KEY_RIGHT))
            tabs->selected = (tabs->selected + 1) % count;
        else if((ctrl && e->key == TUI_KEY_PAGE_UP) || (focused && e->key == TUI_KEY_LEFT))
            tabs->selected = (tabs->selected + count - 1) % count;
        else if(e->modifiers & TUI_MOD_ALT)
            for(int i = 0; i < count; i++)
                if(tui_label_hotkey(tabs->labels[i]) == (char)e->key) tabs->selected = i;
    }
    else if(e->kind == TUI_EVENT_MOUSE && (e->pressed & TUI_MOUSE_LEFT) && e->row == row)
        // The tabs drawn: those that fit whole.
        for(int i = 0, at = column; i < count && at + tab_width(tabs->labels[i]) <= column + width;
            at += tab_width(tabs->labels[i]), i++)
            if(e->column >= at && e->column < at + tab_width(tabs->labels[i])) tabs->selected = i;

    return tabs->selected != old;
}

// ----- Tables

/** Each column's width in @p width cells, with a blank between columns: the one of width 0 takes what is left. */
static void column_widths(const tui_table *t, int width, int *widths)
{
    int used = t->column_count ? (int)t->column_count - 1 : 0, rest = -1;

    for(unsigned c = 0; c < t->column_count; c++)
    {
        widths[c] = t->columns[c].width;

        if(!widths[c] && rest < 0)
            rest = (int)c;
        else
            used += widths[c];
    }

    if(rest >= 0) widths[rest] = width - used > 1 ? width - used : 1;
}

static int table_lines(const tui_table *t, tui_rect r) { return r.rows - (t->headings ? 1 : 0); }

static bool table_scrolls(const tui_table *t, tui_rect r)
{ return (int)t->rows > table_lines(t, r) && table_lines(t, r) >= 3; }

static void put_cell(tui_screen *screen, int row, int column, int width, const char *text, bool right,
                     uint8_t attribute)
{
    int length = (int)strlen(text ? text : "");

    if(right && length < width)
    {
        tui_fill(screen, (tui_rect){row, column, 1, width - length}, ' ', attribute);
        tui_text(screen, row, column + width - length, length, text, attribute, true);
    }
    else
        tui_text(screen, row, column, width, text ? text : "", attribute, true);
}

/** Keeps the selection, or the first row, in range and the selected row shown. */
static void table_fit(tui_table *t, int lines)
{
    int rows = (int)t->rows;

    if(t->selected >= 0)
    {
        t->selected = clamp(t->selected, 0, rows ? rows - 1 : 0);

        if(t->selected < t->top) t->top = t->selected;

        if(t->selected >= t->top + lines) t->top = t->selected - lines + 1;
    }

    t->top = clamp(t->top, 0, rows > lines ? rows - lines : 0);
}

void tui_table_draw(tui_screen *screen, tui_rect r, tui_table *t, bool focused)
{
    const tui_theme *theme = screen->theme;
    int              widths[16];
    bool             bar   = table_scrolls(t, r);
    int              width = r.columns - (bar ? 1 : 0);

    if(t->column_count > 16) return;

    column_widths(t, width, widths);
    tui_fill(screen, r, ' ', theme->list);

    int lines = table_lines(t, r);

    // A selection that the program moved, or that fewer rows left out, is brought into sight; rows scrolled away from
    // the selection, as the wheel does, stay where they are.
    if(lines >= 1)
    {
        if(t->selected >= 0 && (t->selected != t->drawn || t->selected >= (int)t->rows))
            table_fit(t, lines);
        else
            t->top = clamp(t->top, 0, (int)t->rows > lines ? (int)t->rows - lines : 0);
    }

    t->drawn = t->selected;

    int row = r.row;

    if(t->headings)
    {
        tui_fill(screen, (tui_rect){row, r.column, 1, width}, ' ', theme->heading);

        for(unsigned c = 0, at = (unsigned)r.column; c < t->column_count && (int)at < r.column + width;
            at += (unsigned)widths[c] + 1, c++)
            put_cell(screen, row, (int)at, clamp(widths[c], 0, r.column + width - (int)at), t->columns[c].heading,
                     t->columns[c].right, theme->heading);

        row++;
    }

    for(int i = 0; i < lines && t->top + i < (int)t->rows; i++)
    {
        int     index     = t->top + i;
        uint8_t attribute = index == t->selected ? (focused ? theme->list_selected : theme->field) : theme->list;

        tui_fill(screen, (tui_rect){row + i, r.column, 1, width}, ' ', attribute);

        for(unsigned c = 0, at = (unsigned)r.column; c < t->column_count && (int)at < r.column + width;
            at += (unsigned)widths[c] + 1, c++)
            put_cell(screen, row + i, (int)at, clamp(widths[c], 0, r.column + width - (int)at),
                     t->cell(t->context, (unsigned)index, c), t->columns[c].right, attribute);
    }

    if(bar) tui_scroll_bar(screen, row, r.column + r.columns - 1, lines, t->top, (int)t->rows, lines, theme->list);
}

bool tui_table_event(tui_table *t, tui_rect r, const tui_event *e, bool focused)
{
    int  lines = table_lines(t, r);
    int *moved = t->selected >= 0 ? &t->selected : &t->top;

    if(lines < 1) return false;

    if(e->kind == TUI_EVENT_KEY && focused)
    {
        switch(e->key)
        {
            case TUI_KEY_UP:
                (*moved)--;
                break;
            case TUI_KEY_DOWN:
                (*moved)++;
                break;
            case TUI_KEY_PAGE_UP:
                // A page: the selection and the rows with it, or the rows alone.
                *moved -= lines;
                if(moved != &t->top) t->top -= lines;
                break;
            case TUI_KEY_PAGE_DOWN:
                *moved += lines;
                if(moved != &t->top) t->top += lines;
                break;
            case TUI_KEY_HOME:
                *moved = 0;
                break;
            case TUI_KEY_END:
                *moved = (int)t->rows - 1;
                break;
            default:
                return false;
        }

        if(moved == &t->top) t->top = clamp(t->top, 0, (int)t->rows);

        table_fit(t, lines);
        return true;
    }

    if(e->kind != TUI_EVENT_MOUSE || !inside(r, e->row, e->column)) return false;

    if(e->wheel)
    {
        t->top += WHEEL_LINES * e->wheel;
        t->top = clamp(t->top, 0, (int)t->rows > lines ? (int)t->rows - lines : 0);
        return true;
    }

    int first = r.row + (t->headings ? 1 : 0);

    if(!(e->buttons & TUI_MOUSE_LEFT) || e->row < first) return true;

    if(table_scrolls(t, r) && e->column == r.column + r.columns - 1)
    {
        if(e->pressed || e->repeat)
        {
            t->top = scroll_click(e->row - first, lines, t->top, (int)t->rows, lines);
            t->top = clamp(t->top, 0, (int)t->rows - lines);
        }

        return true;
    }

    if(t->selected >= 0 && t->top + e->row - first < (int)t->rows) t->selected = t->top + e->row - first;

    table_fit(t, lines);
    return true;
}

// ----- Trees

/** Whether node @p i has children: the next node is deeper. */
static bool has_children(const tui_tree *t, unsigned i)
{ return i + 1 < t->count && t->nodes[i + 1].depth > t->nodes[i].depth; }

/** The node shown after node @p i, which is shown, or the count: a closed node's children are skipped. */
static unsigned next_shown(const tui_tree *t, unsigned i)
{
    unsigned depth = t->nodes[i].depth;

    if(t->nodes[i].open) return i + 1;

    for(i++; i < t->count && t->nodes[i].depth > depth; i++) {}

    return i;
}

/** How many nodes are shown. */
static int shown_count(const tui_tree *t)
{
    int count = 0;

    for(unsigned i = 0; i < t->count; i = next_shown(t, i)) count++;

    return count;
}

/** The node on line @p line of the nodes shown, or the count when there is none. */
static unsigned node_at(const tui_tree *t, int line)
{
    unsigned i = 0;

    for(; i < t->count && line > 0; line--) i = next_shown(t, i);

    return line < 0 ? t->count : i;
}

/** The line of node @p node among the nodes shown, or -1 when it is hidden. */
static int line_of(const tui_tree *t, unsigned node)
{
    int line = 0;

    for(unsigned i = 0; i < t->count; i = next_shown(t, i), line++)
        if(i == node) return line;

    return -1;
}

/** Whether node @p i is the last child of its parent: no later node at its depth before one shallower. */
static bool last_child(const tui_tree *t, unsigned i)
{
    for(unsigned j = i + 1; j < t->count; j++)
    {
        if(t->nodes[j].depth < t->nodes[i].depth) return true;

        if(t->nodes[j].depth == t->nodes[i].depth) return false;
    }

    return true;
}

/** The parent of node @p i, or -1 for a top one. */
static int parent_of(const tui_tree *t, unsigned i)
{
    for(unsigned j = i; j-- > 0;)
        if(t->nodes[j].depth < t->nodes[i].depth) return (int)j;

    return -1;
}

void tui_tree_draw(tui_screen *screen, tui_rect r, tui_tree *t, bool focused)
{
    const tui_theme *theme = screen->theme;
    int              count = shown_count(t);
    bool             bar   = count > r.rows && r.rows >= 3;
    int              width = r.columns - (bar ? 1 : 0);
    unsigned         i     = node_at(t, t->top);

    tui_fill(screen, r, ' ', theme->list);

    for(int line = 0; line < r.rows && i < t->count; line++, i = next_shown(t, i))
    {
        uint8_t attribute = (int)i == t->selected ? (focused ? theme->list_selected : theme->field) : theme->list;
        int     column = r.column, depth = t->nodes[i].depth;

        tui_fill(screen, (tui_rect){r.row + line, r.column, 1, width}, ' ', theme->list);

        // The lines of its parents that have children after it, then its own.
        for(int d = 0; d < depth && column + 2 <= r.column + width; d++, column += 2)
        {
            unsigned ancestor = i;

            while(t->nodes[ancestor].depth > d + 1) ancestor = (unsigned)parent_of(t, ancestor);

            if(d < depth - 1)
                tui_put(screen, r.row + line, column, tui_line(screen, last_child(t, ancestor) ? ' ' : 0xB3),
                        theme->list);
            else
            {
                tui_put(screen, r.row + line, column, tui_line(screen, last_child(t, i) ? 0xC0 : 0xC3), theme->list);
                tui_put(screen, r.row + line, column + 1, tui_line(screen, 0xC4), theme->list);
            }
        }

        if(column < r.column + width)
            tui_put(screen, r.row + line, column++, has_children(t, i) ? (t->nodes[i].open ? '-' : '+') : ' ',
                    theme->list);

        if(column < r.column + width)
            tui_text(screen, r.row + line, column, r.column + width - column, t->nodes[i].label, attribute, false);
    }

    if(bar) tui_scroll_bar(screen, r.row, r.column + r.columns - 1, r.rows, t->top, count, r.rows, theme->list);
}

/** Keeps the selected node shown and in view, opening its parents. */
static void tree_fit(tui_tree *t, int lines)
{
    if(!t->count) return;

    t->selected = clamp(t->selected, 0, (int)t->count - 1);

    for(int p = parent_of(t, (unsigned)t->selected); p >= 0; p = parent_of(t, (unsigned)p)) t->nodes[p].open = true;

    int count = shown_count(t), line = line_of(t, (unsigned)t->selected);

    if(line < t->top) t->top = line;

    if(line >= t->top + lines) t->top = line - lines + 1;

    t->top = clamp(t->top, 0, count > lines ? count - lines : 0);
}

bool tui_tree_event(tui_tree *t, tui_rect r, const tui_event *e, bool focused)
{
    int count = shown_count(t);
    int line  = t->selected >= 0 && t->selected < (int)t->count ? line_of(t, (unsigned)t->selected) : -1;

    if(!count) return false;

    if(line < 0) line = 0;

    tui_tree_node *node = &t->nodes[t->selected >= 0 && t->selected < (int)t->count ? t->selected : 0];

    if(e->kind == TUI_EVENT_KEY && focused)
    {
        switch(e->key)
        {
            case TUI_KEY_UP:
                line--;
                break;
            case TUI_KEY_DOWN:
                line++;
                break;
            case TUI_KEY_PAGE_UP:
                line -= r.rows;
                break;
            case TUI_KEY_PAGE_DOWN:
                line += r.rows;
                break;
            case TUI_KEY_HOME:
                line = 0;
                break;
            case TUI_KEY_END:
                line = count - 1;
                break;
            case TUI_KEY_RIGHT:
                if(has_children(t, (unsigned)t->selected) && !node->open)
                    node->open = true;
                else if(has_children(t, (unsigned)t->selected))
                    line++;

                break;
            case TUI_KEY_LEFT:
                if(has_children(t, (unsigned)t->selected) && node->open)
                    node->open = false;
                else if(parent_of(t, (unsigned)t->selected) >= 0)
                {
                    t->selected = parent_of(t, (unsigned)t->selected);
                    tree_fit(t, r.rows);
                    return true;
                }

                break;
            case '\r':
            case ' ':
                node->open = !node->open;
                break;
            case '+':
                node->open = true;
                break;
            case '-':
                node->open = false;
                break;
            default:
                return false;
        }

        count       = shown_count(t);
        t->selected = (int)node_at(t, clamp(line, 0, count - 1));
        tree_fit(t, r.rows);
        return true;
    }

    if(e->kind != TUI_EVENT_MOUSE || !inside(r, e->row, e->column)) return false;

    if(e->wheel)
    {
        t->top = clamp(t->top + WHEEL_LINES * e->wheel, 0, count > r.rows ? count - r.rows : 0);
        return true;
    }

    if(!(e->pressed & TUI_MOUSE_LEFT) && !e->repeat) return true;

    if(count > r.rows && r.rows >= 3 && e->column == r.column + r.columns - 1)
    {
        t->top = clamp(scroll_click(e->row - r.row, r.rows, t->top, count, r.rows), 0, count - r.rows);
        return true;
    }

    if(!e->pressed || t->top + e->row - r.row >= count) return true;

    unsigned i      = node_at(t, t->top + e->row - r.row);
    int      marker = r.column + 2 * t->nodes[i].depth;

    t->selected = (int)i;

    if(has_children(t, i) && (e->column == marker || e->double_click)) t->nodes[i].open = !t->nodes[i].open;

    tree_fit(t, r.rows);
    return true;
}

// ----- Gauges and graphs

void tui_gauge(tui_screen *screen, int row, int column, int width, uint64_t value, uint64_t maximum, const char *text,
               uint8_t attribute, uint8_t done_attribute)
{
    uint64_t done   = maximum ? (value > maximum ? maximum : value) * (uint64_t)width / maximum : 0;
    int      length = text ? (int)strlen(text) : 0;
    int      start  = (width - length) / 2;

    for(int i = 0; i < width; i++)
        tui_put(screen, row, column + i, tui_line(screen, (uint64_t)i < done ? 0xDB : 0xB0),
                (uint64_t)i < done ? done_attribute : attribute);

    // The text shows over the bar in its colours, swapped where the bar is full; a double-byte code page's pair whole,
    // in the colours of its first cell, or not at all where the bar cuts it.
    for(int n = 0; n < length;)
    {
        int     at   = start + n;
        bool    pair = tui_lead_byte(screen, (uint8_t)text[n]) && (uint8_t)text[n + 1] >= 0x40;
        uint8_t a    = (uint64_t)at < done ? done_attribute : attribute;

        if((uint64_t)at < done) a = (uint8_t)((a >> 4) | (a << 4));

        if(pair && at >= 0 && at + 1 < width)
            tui_put_pair(screen, row, column + at, (uint8_t)text[n], (uint8_t)text[n + 1], a);
        else if(!pair && at >= 0 && at < width)
            tui_put(screen, row, column + at, (uint8_t)text[n], a);

        n += pair ? 2 : 1;
    }
}

void tui_graph(tui_screen *screen, tui_rect r, const uint32_t *values, unsigned count, uint32_t maximum,
               uint8_t attribute)
{
    tui_fill(screen, r, ' ', attribute);

    if(!maximum || r.rows < 1) return;

    unsigned columns = (unsigned)r.columns, first = count > columns ? count - columns : 0;

    for(unsigned i = first; i < count; i++)
    {
        uint32_t value  = values[i] > maximum ? maximum : values[i];
        uint64_t halves = (uint64_t)value * (uint64_t)(r.rows * 2) / maximum;
        int      column = r.column + (int)(i - first);

        // From the bottom: full blocks, then a lower half block for an odd half.
        for(int h = 0; h < r.rows; h++)
        {
            uint64_t level = (uint64_t)h * 2;
            uint8_t  c     = halves >= level + 2 ? 0xDB : halves == level + 1 ? 0xDC : ' ';

            tui_put(screen, r.row + r.rows - 1 - h, column, tui_line(screen, c), attribute);
        }
    }
}