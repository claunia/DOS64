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
 * @file layout.c
 * @brief A help topic laid out for a window: its lines wrapped, its links between ◄ and ► (D333).
 *
 * A line of the body (internal.h) becomes cells, a link's ◄, text and ► cells that share the link, and the cells are
 * wrapped at blanks into rows of the window's width. A link is never broken at its blanks; a word or a link wider than
 * the row is cut where the row ends. As QBasic 1.1 lays its topics out (measured): the bar of links on the first row,
 * two blanks before each link, a rule across the second, the text from the first column.
 */

#include "help/internal.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#define MARK_LEFT  0x11  ///< ◄ in code page 437.
#define MARK_RIGHT 0x10  ///< ►.
#define BULLET     0xFE  ///< ■.
#define RULE       0xC4  ///< ─.

typedef struct
{
    uint8_t ch;
    uint8_t cls;
    int     link;  ///< Which link of the line, -1 for none.
} cell;

typedef struct
{
    rbh_page *p;
    int       cap;       ///< Rows allocated.
    int       link_cap;  ///< Links allocated.
    bool      failed;
    int       targets[64];  ///< The current line's links' targets.
    int       ntargets;
    int       last_link;  ///< The current line's link the page's last link was made from, -1 for none.
} builder;

static int new_row(builder *b)
{
    rbh_page *p = b->p;
    if(p->rows == b->cap)
    {
        int      cap  = b->cap ? b->cap * 2 : 64;
        uint8_t *text = realloc(p->text, (size_t)cap * (size_t)p->width);
        if(!text)
        {
            b->failed = true;
            return p->rows - 1;
        }
        p->text      = text;
        uint8_t *cls = realloc(p->cls, (size_t)cap * (size_t)p->width);
        if(!cls)
        {
            b->failed = true;
            return p->rows - 1;
        }
        p->cls = cls;
        b->cap = cap;
    }
    memset(p->text + (size_t)p->rows * (size_t)p->width, ' ', (size_t)p->width);
    memset(p->cls + (size_t)p->rows * (size_t)p->width, RBH_C_TEXT, (size_t)p->width);
    b->last_link = -1;
    return p->rows++;
}

/** Puts a cell at a row and column, extending the page's last link or starting one. */
static void put(builder *b, int row, int col, const cell *c)
{
    rbh_page *p = b->p;
    if(row < 0 || col < 0 || col >= p->width) return;
    p->text[(size_t)row * (size_t)p->width + (size_t)col] = c->ch;
    p->cls[(size_t)row * (size_t)p->width + (size_t)col]  = c->cls;
    if(c->link < 0) return;
    rbh_link *last = p->links ? &p->link[p->links - 1] : NULL;
    if(last && b->last_link == c->link && last->row == row && last->col + last->width == col)
    {
        last->width++;
        return;
    }
    if(p->links == b->link_cap)
    {
        int       cap = b->link_cap ? b->link_cap * 2 : 32;
        rbh_link *l   = realloc(p->link, (size_t)cap * sizeof *l);
        if(!l)
        {
            b->failed = true;
            return;
        }
        p->link     = l;
        b->link_cap = cap;
    }
    p->link[p->links++] = (rbh_link){row, col, 1, b->targets[c->link]};
    b->last_link        = c->link;
}

/** A body line's text as cells, its links' targets kept in the builder; returns how many, at most max. */
static int decode(builder *b, const uint8_t *s, const uint8_t *end, uint8_t cls, cell *out, int max)
{
    int n       = 0;
    int link    = -1;
    b->ntargets = 0;
    while(s < end && n < max - 1)
    {
        uint8_t ch = *s++;
        if(ch == 0x01)
        {
            int target = 0;
            while(s < end && isdigit(*s)) target = target * 10 + (*s++ - '0');
            if(s < end && *s == 0x02) s++;
            if(b->ntargets < (int)(sizeof b->targets / sizeof b->targets[0]))
            {
                link                      = b->ntargets;
                b->targets[b->ntargets++] = target;
            }
            out[n++] = (cell){MARK_LEFT, RBH_C_MARKER, link};
            continue;
        }
        if(ch == 0x03)
        {
            out[n++] = (cell){MARK_RIGHT, RBH_C_MARKER, link};
            link     = -1;
            continue;
        }
        if(ch == 0x1B && s < end) ch = (uint8_t)(*s++ - 64);
        out[n++] = (cell){ch, link >= 0 ? (uint8_t)RBH_C_LINK : cls, link};
    }
    return n;
}

/** Places cells from column first, wrapping at blanks to column hang; returns the last row used. */
static int wrap(builder *b, const cell *c, int n, int row, int first, int hang)
{
    int width = b->p->width;
    if(hang > width - 10) hang = width > 20 ? 4 : 0;
    int  col    = first;
    int  i      = 0;
    int  spaces = 0;
    bool start  = true;
    while(i < n)
    {
        if(c[i].ch == ' ' && c[i].link < 0)
        {
            spaces++;
            i++;
            continue;
        }
        int j = i;
        while(j < n && !(c[j].ch == ' ' && c[j].link < 0)) j++;
        int len = j - i;
        if(!start && col + spaces + len > width)
        {
            row    = new_row(b);
            col    = hang;
            spaces = 0;
        }
        col += start ? 0 : spaces;
        spaces = 0;
        start  = false;
        for(int k = i; k < j; k++)
        {
            if(col >= width)
            {
                row = new_row(b);
                col = hang;
            }
            put(b, row, col++, &c[k]);
        }
        i = j;
    }
    return row;
}

static void put_text(builder *b, int row, int col, const char *s, uint8_t cls)
{
    for(; *s; s++)
    {
        cell c = {(uint8_t)*s, cls, -1};
        put(b, row, col++, &c);
    }
}

static void nav_bar(builder *b, const rbh_file *f)
{
    static const char *const names[3]   = {"Contents", "Index", "Back"};
    int                      targets[3] = {f->special[RBH_CONTENTS], f->special[RBH_INDEX], RBH_TARGET_BACK};
    int                      row        = new_row(b);
    int                      col        = 2;
    for(int i = 0; i < 3; i++)
    {
        b->targets[i] = targets[i];
        cell left = {MARK_LEFT, RBH_C_MARKER, i}, right = {MARK_RIGHT, RBH_C_MARKER, i};
        put(b, row, col++, &left);
        for(const char *s = names[i]; *s; s++)
        {
            cell c = {(uint8_t)*s, RBH_C_LINK, i};
            put(b, row, col++, &c);
        }
        put(b, row, col++, &right);
        col += 2;
    }
    row = new_row(b);
    for(int col2 = 0; col2 < b->p->width; col2++)
    {
        cell c = {RULE, RBH_C_TEXT, -1};
        put(b, row, col2, &c);
    }
}

static void letter_box(builder *b, uint8_t letter)
{
    int                  width = b->p->width;
    int                  at    = width - 12;
    int                  top = new_row(b), mid = new_row(b), bottom = new_row(b);
    static const uint8_t top_box[] = {0xC9, 0xCD, 0xCD, 0xCD, 0xBB}, bottom_box[] = {0xC8, 0xCD, 0xCD, 0xCD, 0xBC};
    uint8_t              mid_box[] = {0xB9, ' ', letter, ' ', 0xBA};
    for(int i = 0; i < 5; i++)
    {
        put(b, top, at + i, &(cell){top_box[i], RBH_C_TEXT, -1});
        put(b, mid, at + i, &(cell){mid_box[i], i == 2 ? (uint8_t)RBH_C_HEADING : (uint8_t)RBH_C_TEXT, -1});
        put(b, bottom, at + i, &(cell){bottom_box[i], RBH_C_TEXT, -1});
    }
    for(int col = 0; col < at; col++) put(b, mid, col, &(cell){0xCD, RBH_C_TEXT, -1});
    if(isalpha(letter)) b->p->letter[toupper(letter) - 'A'] = mid;
}

rbh_page *rbh_layout(const rbh_file *f, int topic, int width)
{
    if(topic < 0 || topic >= f->topics || width < 20) return NULL;
    rbh_page *p = calloc(1, sizeof *p);
    if(!p) return NULL;
    p->topic = topic;
    p->width = width;
    for(int i = 0; i < 26; i++) p->letter[i] = -1;
    builder b     = {.p = p, .last_link = -1};
    cell   *cells = malloc(sizeof *cells * 4096);
    if(!cells)
    {
        free(p);
        return NULL;
    }
    const rbh_topic *t = &f->topic[topic];
    if(!(t->flags & RBH_TOPIC_NONAV)) nav_bar(&b, f);
    const uint8_t *s   = f->text + t->body;
    const uint8_t *end = s + t->size;
    while(s < end && !b.failed)
    {
        const uint8_t *eol = memchr(s, '\n', (size_t)(end - s));
        if(!eol) eol = end;
        uint8_t        kind = *s;
        const uint8_t *body = s + 1;
        switch(kind)
        {
            case 'P':
            case 'H':
            {
                int n = decode(&b, body, eol, kind == 'H' ? RBH_C_HEADING : RBH_C_TEXT, cells, 4096);
                wrap(&b, cells, n, new_row(&b), 0, 0);
                break;
            }
            case 'B':
            {
                int row = new_row(&b);
                put_text(&b, row, 2, "\xFE", RBH_C_TEXT);
                int n = decode(&b, body, eol, RBH_C_TEXT, cells, 4096);
                wrap(&b, cells, n, row, 4, 4);
                break;
            }
            case 'A':
            {
                int col = 0;
                while(body < eol && isdigit(*body)) col = col * 10 + (*body++ - '0');
                if(body < eol && *body == '\t') body++;
                const uint8_t *tab = memchr(body, '\t', (size_t)(eol - body));
                if(!tab) tab = eol;
                int row = new_row(&b);
                put_text(&b, row, 4, "\xFE", RBH_C_TEXT);
                int n    = decode(&b, body, tab, RBH_C_TEXT, cells, 4096);
                int last = wrap(&b, cells, n, row, 6, 8);
                if(col > width - 20) col = 8;
                // The text beside the term when the term leaves two blanks before its column, under it otherwise.
                int start = last == row && 6 + n + 2 <= col ? row : new_row(&b);
                if(tab < eol)
                {
                    n = decode(&b, tab + 1, eol, RBH_C_TEXT, cells, 4096);
                    wrap(&b, cells, n, start, col, col);
                }
                break;
            }
            case 'L':
            {
                int row = new_row(&b);
                int n   = decode(&b, body, eol, RBH_C_TEXT, cells, 4096);
                for(int i = 0; i < n && i < width; i++) put(&b, row, i, &cells[i]);
                break;
            }
            case 'I':
                letter_box(&b, body < eol ? *body : ' ');
                break;
            case 'E':
                new_row(&b);
                break;
            default:
                break;
        }
        s = eol + 1;
    }
    free(cells);
    if(b.failed)
    {
        rbh_page_free(p);
        return NULL;
    }
    return p;
}

void rbh_page_free(rbh_page *p)
{
    if(!p) return;
    free(p->text);
    free(p->cls);
    free(p->link);
    free(p);
}

int rbh_page_link_at(const rbh_page *p, int row, int col)
{
    for(int i = 0; i < p->links; i++)
        if(p->link[i].row == row && col >= p->link[i].col && col < p->link[i].col + p->link[i].width) return i;
    return -1;
}

static bool after(const rbh_link *l, int row, int col) { return l->row > row || (l->row == row && l->col > col); }

int rbh_page_tab(const rbh_page *p, int row, int col, bool back)
{
    if(p->links == 0) return -1;
    if(!back)
    {
        for(int i = 0; i < p->links; i++)
            if(after(&p->link[i], row, col)) return i;
        return 0;
    }
    int at = rbh_page_link_at(p, row, col);
    for(int i = p->links - 1; i >= 0; i--)
        if(i != at && !after(&p->link[i], row, col)) return i;
    return p->links - 1;
}

int rbh_page_letter(const rbh_page *p, int row, int col, char letter)
{
    int up = toupper((unsigned char)letter);
    for(int pass = 0; pass < 2; pass++)
        for(int i = 0; i < p->links; i++)
        {
            const rbh_link *l = &p->link[i];
            if(pass == 0 ? !after(l, row, col) : after(l, row, col)) continue;
            if(l->width < 3) continue;
            uint8_t first = p->text[(size_t)l->row * (size_t)p->width + (size_t)l->col + 1];
            if(toupper(first) == up) return i;
        }
    return -1;
}