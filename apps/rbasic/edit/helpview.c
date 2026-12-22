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
 * @file helpview.c
 * @brief The help window's topic, cursor, selection and history, as QBasic 1.1's help window moves them (D336).
 */

#include "edit/helpview.h"

#include <stdlib.h>
#include <string.h>

void rbe_help_init(rbe_help *h, const rbh_file *file, int width)
{
    memset(h, 0, sizeof(*h));
    h->file  = file;
    h->width = width;
    h->rows  = 1;
    rbh_history_clear(&h->history);
}

void rbe_help_free(rbe_help *h)
{
    rbh_page_free(h->page);
    h->page = NULL;
}

int rbe_help_topic(const rbe_help *h) { return h->page ? h->page->topic : -1; }

/** The window follows the cursor. */
static void keep_visible(rbe_help *h)
{
    int rows = h->rows > 0 ? h->rows : 1;

    if(h->row < h->top) h->top = h->row;
    if(h->row >= h->top + rows) h->top = h->row - rows + 1;
    if(h->top < 0) h->top = 0;
}

/** Lays @p topic out and shows it from its top, the cursor on its first link. */
static bool lay_out(rbe_help *h, int topic)
{
    rbh_page *p = rbh_layout(h->file, topic, h->width);

    if(!p) return false;

    rbh_page_free(h->page);
    h->page    = p;
    h->top     = 0;
    h->marking = false;
    h->row     = 0;
    h->col     = 0;

    // On the first link's first letter, as QBasic puts the cursor on "Contents".
    if(p->links)
    {
        h->row = p->link[0].row;
        h->col = p->link[0].col + 1;
    }

    keep_visible(h);
    return true;
}

bool rbe_help_show(rbe_help *h, int topic)
{
    rbh_place left = {.topic = rbe_help_topic(h), .top = h->top, .row = h->row, .col = h->col};

    if(!lay_out(h, topic)) return false;

    if(left.topic >= 0) rbh_history_push(&h->history, left);

    return true;
}

bool rbe_help_back(rbe_help *h)
{
    rbh_place place;

    if(!rbh_history_back(&h->history, &place)) return false;

    // QBasic shows the topic gone back to from its top, not where it was left.
    return lay_out(h, place.topic);
}

void rbe_help_goto(rbe_help *h, int row, int col, bool select)
{
    if(!h->page) return;

    if(select && !h->marking)
    {
        h->marking    = true;
        h->anchor_row = h->row;
        h->anchor_col = h->col;
    }
    else if(!select)
        h->marking = false;

    if(row >= h->page->rows) row = h->page->rows - 1;
    if(row < 0) row = 0;
    if(col >= h->width) col = h->width - 1;
    if(col < 0) col = 0;

    h->row = row;
    h->col = col;
    keep_visible(h);
}

void rbe_help_move(rbe_help *h, int rows, int cols, bool select)
{ rbe_help_goto(h, h->row + rows, h->col + cols, select); }

void rbe_help_page(rbe_help *h, int pages, bool select)
{
    if(!h->page) return;

    int rows = h->rows > 0 ? h->rows : 1, at = h->row - h->top;
    int last = h->page->rows - rows;

    h->top += pages * rows;

    if(h->top > last) h->top = last;
    if(h->top < 0) h->top = 0;

    // The cursor keeps its place in the window, where the topic has rows.
    int row = h->top + at;

    if(row >= h->page->rows) row = h->page->rows - 1;

    rbe_help_goto(h, row, h->col, select);
}

void rbe_help_scroll(rbe_help *h, int rows)
{
    if(!h->page) return;

    int top = h->top + rows, last = h->page->rows - 1;

    if(top > last) top = last;
    if(top < 0) top = 0;

    h->top = top;

    int window = h->rows > 0 ? h->rows : 1;

    if(h->row < h->top) h->row = h->top;
    if(h->row >= h->top + window) h->row = h->top + window - 1;
}

static void to_link(rbe_help *h, int link)
{
    const rbh_link *l = &h->page->link[link];

    h->marking = false;
    h->row     = l->row;
    h->col     = l->col + 1;

    // A link out of sight comes to the window's sixth row, as QBasic shows the index's P under its box.
    int rows = h->rows > 0 ? h->rows : 1;

    if(h->row < h->top || h->row >= h->top + rows) h->top = h->row > 5 ? h->row - 5 : 0;

    keep_visible(h);
}

bool rbe_help_tab(rbe_help *h, bool back)
{
    int link = h->page ? rbh_page_tab(h->page, h->row, h->col, back) : -1;

    if(link < 0) return false;

    to_link(h, link);
    return true;
}

bool rbe_help_letter(rbe_help *h, char letter)
{
    int link = h->page ? rbh_page_letter(h->page, h->row, h->col, letter) : -1;

    if(link < 0) return false;

    to_link(h, link);
    return true;
}

int rbe_help_target(const rbe_help *h)
{
    if(!h->page || h->row >= h->page->rows) return -1;

    int link = rbh_page_link_at(h->page, h->row, h->col);

    if(link >= 0) return h->page->link[link].target;

    // A word of the text that names a topic, as a keyword of an example.
    const char *text = (const char *)h->page->text + (size_t)h->row * (size_t)h->page->width;

    return rbh_lookup_at(h->file, text, h->page->width, h->col);
}

bool rbe_help_follow(rbe_help *h)
{
    int target = rbe_help_target(h);

    if(target == RBH_TARGET_BACK) return rbe_help_back(h);

    return target >= 0 && rbe_help_show(h, target);
}

bool rbe_help_selection(const rbe_help *h, int *r0, int *c0, int *r1, int *c1, bool *rows)
{
    if(!h->page || !h->marking || (h->anchor_row == h->row && h->anchor_col == h->col)) return false;

    if(h->anchor_row == h->row)
    {
        *r0 = *r1 = h->row;
        *c0       = h->anchor_col < h->col ? h->anchor_col : h->col;
        *c1       = h->anchor_col < h->col ? h->col : h->anchor_col;
        *rows     = false;
        return true;
    }

    *r0   = h->anchor_row < h->row ? h->anchor_row : h->row;
    *r1   = h->anchor_row < h->row ? h->row : h->anchor_row;
    *c0   = 0;
    *c1   = h->width;
    *rows = true;
    return true;
}

bool rbe_help_selected(const rbe_help *h, int row, int col)
{
    int  r0, c0, r1, c1;
    bool rows;

    if(!rbe_help_selection(h, &r0, &c0, &r1, &c1, &rows)) return false;

    return row >= r0 && row <= r1 && (rows || (col >= c0 && col < c1));
}

char *rbe_help_copy(const rbe_help *h, size_t *len)
{
    int  r0, c0, r1, c1;
    bool rows;

    *len = 0;

    if(!rbe_help_selection(h, &r0, &c0, &r1, &c1, &rows)) return NULL;

    char *out = malloc((size_t)(r1 - r0 + 1) * (size_t)(h->width + 1) + 1);

    if(!out) return NULL;

    size_t n = 0;

    for(int r = r0; r <= r1; r++)
    {
        const uint8_t *text = h->page->text + (size_t)r * (size_t)h->page->width;
        int            end  = c1;

        // A row's trailing blanks are not copied.
        while(end > c0 && text[end - 1] == ' ') end--;

        for(int c = c0; c < end; c++)
            if(text[c] != 0x10 && text[c] != 0x11) out[n++] = (char)text[c];

        if(rows) out[n++] = '\n';
    }

    out[n] = '\0';
    *len   = n;
    return out;
}