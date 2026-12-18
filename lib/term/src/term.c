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
 * @file term.c
 * @brief The terminal emulator: control sequences, the screen and the keys.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <term/term.h>

enum
{
    GROUND,
    ESCAPE,
    ESCAPE_CHARSET,  ///< After ESC ( or ESC ): the set's letter.
    ESCAPE_HASH,     ///< After ESC #.
    ESCAPE_SKIP,     ///< After ESC % or ESC SP: one more byte.
    CSI,
    STRING,         ///< OSC, DCS, APC, PM or SOS: up to BEL or ESC \.
    STRING_ESCAPE,  ///< An ESC in a string.
};

/** DEC's line drawing characters, for 0x5F to 0x7E in the set '0'. */
static const uint16_t line_drawing[32] = {
    0x0020, 0x25C6, 0x2592, 0x2409, 0x240C, 0x240D, 0x240A, 0x00B0, 0x00B1, 0x2424, 0x240B,
    0x2518, 0x2510, 0x250C, 0x2514, 0x253C, 0x23BA, 0x23BB, 0x2500, 0x23BC, 0x23BD, 0x251C,
    0x2524, 0x2534, 0x252C, 0x2502, 0x2264, 0x2265, 0x03C0, 0x2260, 0x00A3, 0x00B7,
};

static term_cell *cell_at(term *t, int x, int y) { return &t->cells[(size_t)y * (size_t)t->columns + (size_t)x]; }

static term_cell blank(const term *t)
{
    // Erasing fills with the current colours, as xterm's "bce" says, and no other attribute.
    term_cell c = {' ', t->cursor.foreground, t->cursor.background, 0};

    return c;
}

static void mark(term *t, int from, int to)
{
    for(int y = from < 0 ? 0 : from; y <= to && y < t->rows; y++) t->dirty[y] = true;
}

static void fill(term *t, int x0, int y, int x1)
{
    term_cell c = blank(t);

    for(int x = x0 < 0 ? 0 : x0; x < x1 && x < t->columns; x++) *cell_at(t, x, y) = c;

    mark(t, y, y);
}

/** Scrolls rows @p top to @p bottom up by @p n (down when negative), filling with blanks. */
static void scroll(term *t, int top, int bottom, int n)
{
    int height = bottom - top + 1;

    if(height <= 0 || !n) return;

    size_t row = (size_t)t->columns;

    if(n > 0)
    {
        if(n > height) n = height;

        memmove(cell_at(t, 0, top), cell_at(t, 0, top + n), (size_t)(height - n) * row * sizeof(term_cell));

        for(int y = bottom - n + 1; y <= bottom; y++) fill(t, 0, y, t->columns);
    }
    else
    {
        n = -n;

        if(n > height) n = height;

        memmove(cell_at(t, 0, top + n), cell_at(t, 0, top), (size_t)(height - n) * row * sizeof(term_cell));

        for(int y = top; y < top + n; y++) fill(t, 0, y, t->columns);
    }

    mark(t, top, bottom);
}

static void index_down(term *t)
{
    if(t->cursor.y == t->bottom)
        scroll(t, t->top, t->bottom, 1);
    else if(t->cursor.y < t->rows - 1)
        t->cursor.y++;
}

static void index_up(term *t)
{
    if(t->cursor.y == t->top)
        scroll(t, t->top, t->bottom, -1);
    else if(t->cursor.y > 0)
        t->cursor.y--;
}

static void clear_screen(term *t)
{
    for(int y = 0; y < t->rows; y++) fill(t, 0, y, t->columns);
}

static void reset_tabs(term *t)
{
    for(int x = 0; x < t->columns; x++) t->tabs[x] = x && x % 8 == 0;
}

static void reset_cursor(term *t, term_cursor *c)
{
    memset(c, 0, sizeof(*c));
    c->foreground  = t->default_foreground;
    c->background  = t->default_background;
    c->charsets[0] = c->charsets[1] = 'B';
}

void term_reset(term *t)
{
    reset_cursor(t, &t->cursor);
    t->saved = t->saved_main = t->cursor;
    t->cells                 = t->main;
    t->on_alternate          = false;
    t->top                   = 0;
    t->bottom                = t->rows - 1;
    t->autowrap              = true;
    t->insert = t->newline_mode = t->application_cursor = t->application_keypad = false;
    t->cursor_visible                                                           = true;
    t->state                                                                    = GROUND;
    t->utf8_needed                                                              = 0;
    t->last                                                                     = ' ';
    reset_tabs(t);
    clear_screen(t);
}

bool term_init(term *t, int columns, int rows)
{
    memset(t, 0, sizeof(*t));

    if(columns < 2 || rows < 2) return false;

    size_t count = (size_t)columns * (size_t)rows;

    t->columns            = columns;
    t->rows               = rows;
    t->main               = calloc(count, sizeof(term_cell));
    t->alternate          = calloc(count, sizeof(term_cell));
    t->dirty              = calloc((size_t)rows, sizeof(bool));
    t->tabs               = calloc((size_t)columns, 1);
    t->default_foreground = 7;
    t->default_background = 0;

    if(!t->main || !t->alternate || !t->dirty || !t->tabs)
    {
        term_free(t);
        return false;
    }

    t->cells = t->alternate;
    reset_cursor(t, &t->cursor);
    clear_screen(t);
    term_reset(t);
    return true;
}

void term_free(term *t)
{
    free(t->main);
    free(t->alternate);
    free(t->dirty);
    free(t->tabs);
    memset(t, 0, sizeof(*t));
}

static void reply(term *t, const char *text)
{
    size_t length = strlen(text);

    if(t->reply_length + length > sizeof(t->reply)) return;

    memcpy(t->reply + t->reply_length, text, length);
    t->reply_length += length;
}

size_t term_take_reply(term *t, char *out, size_t size)
{
    size_t n = t->reply_length < size ? t->reply_length : size;

    memcpy(out, t->reply, n);
    memmove(t->reply, t->reply + n, t->reply_length - n);
    t->reply_length -= n;
    return n;
}

const term_cell *term_row(const term *t, int row) { return &t->cells[(size_t)row * (size_t)t->columns]; }

void term_clean(term *t) { memset(t->dirty, 0, (size_t)t->rows); }

void term_touch(term *t) { mark(t, 0, t->rows - 1); }

/** Shows character @p c at the cursor, which moves on. */
static void put(term *t, uint32_t c)
{
    term_cursor *k = &t->cursor;

    if(c >= 0x5F && c <= 0x7E && k->charsets[k->shift] == '0') c = line_drawing[c - 0x5F];

    // Combining marks take no cell of their own.
    if((c >= 0x0300 && c <= 0x036F) || c == 0x200B || c == 0x200D || (c >= 0xFE00 && c <= 0xFE0F)) return;

    if(k->wrap_pending && t->autowrap)
    {
        k->x = 0;
        index_down(t);
    }

    k->wrap_pending = false;

    if(t->insert)
        memmove(cell_at(t, k->x + 1, k->y), cell_at(t, k->x, k->y),
                (size_t)(t->columns - k->x - 1) * sizeof(term_cell));

    term_cell *cell  = cell_at(t, k->x, k->y);
    cell->character  = c;
    cell->foreground = k->foreground;
    cell->background = k->background;
    cell->attributes = k->attributes;
    t->last          = c;
    mark(t, k->y, k->y);

    if(k->x == t->columns - 1)
        k->wrap_pending = true;
    else
        k->x++;
}

static int clamp(int value, int low, int high) { return value < low ? low : value > high ? high : value; }

/** Moves the cursor to column @p x, row @p y of the screen, or of the region in origin mode. */
static void move_to(term *t, int x, int y)
{
    term_cursor *k = &t->cursor;

    k->x            = clamp(x, 0, t->columns - 1);
    k->y            = k->origin ? clamp(y + t->top, t->top, t->bottom) : clamp(y, 0, t->rows - 1);
    k->wrap_pending = false;
}

/** Parameter @p i, or @p otherwise when missing or 0. */
static int parameter(const term *t, int i, int otherwise)
{ return i < t->count && t->parameters[i] ? (int)t->parameters[i] : otherwise; }

/** The nearest of the 16 colours to @p r, @p g, @p b. */
static uint8_t nearest(int r, int g, int b)
{
    static const uint8_t palette[16][3] = {
        {  0,   0,   0},
        {205,   0,   0},
        {  0, 205,   0},
        {205, 205,   0},
        {  0,   0, 238},
        {205,   0, 205},
        {  0, 205, 205},
        {229, 229, 229},
        {127, 127, 127},
        {255,   0,   0},
        {  0, 255,   0},
        {255, 255,   0},
        { 92,  92, 255},
        {255,   0, 255},
        {  0, 255, 255},
        {255, 255, 255},
    };
    uint8_t best      = 0;
    long    best_cost = -1;

    for(uint8_t i = 0; i < 16; i++)
    {
        long dr = r - palette[i][0], dg = g - palette[i][1], db = b - palette[i][2];
        long cost = dr * dr + dg * dg + db * db;

        if(best_cost < 0 || cost < best_cost)
        {
            best      = i;
            best_cost = cost;
        }
    }

    return best;
}

/** Colour @p n of the 256: the 16, a 6x6x6 cube, then 24 greys. */
static uint8_t colour_256(uint32_t n)
{
    static const int levels[6] = {0, 95, 135, 175, 215, 255};

    if(n < 16) return (uint8_t)n;

    if(n < 232)
    {
        n -= 16;
        return nearest(levels[n / 36], levels[n / 6 % 6], levels[n % 6]);
    }

    int grey = 8 + 10 * (int)((n > 255 ? 255 : n) - 232);

    return nearest(grey, grey, grey);
}

/** Reads 38 or 48's colour from parameter @p i on: the colour, and in @p used the parameters taken. */
static int extended_colour(const term *t, int i, int *used)
{
    if(i + 1 < t->count && t->parameters[i + 1] == 5 && i + 2 < t->count)
    {
        *used = 2;
        return colour_256(t->parameters[i + 2]);
    }

    if(i + 1 < t->count && t->parameters[i + 1] == 2 && i + 4 < t->count)
    {
        *used = 4;
        return nearest((int)t->parameters[i + 2], (int)t->parameters[i + 3], (int)t->parameters[i + 4]);
    }

    *used = t->count - i - 1;
    return -1;
}

static void select_graphic_rendition(term *t)
{
    term_cursor *k = &t->cursor;

    if(!t->count) t->parameters[t->count++] = 0;

    for(int i = 0; i < t->count; i++)
    {
        uint32_t p    = t->parameters[i];
        int      used = 0, colour;

        if(p == 0)
        {
            k->foreground = t->default_foreground;
            k->background = t->default_background;
            k->attributes = 0;
        }
        else if(p == 1)
            k->attributes |= TERM_BOLD;
        else if(p == 4)
            k->attributes |= TERM_UNDERLINE;
        else if(p == 5 || p == 6)
            k->attributes |= TERM_BLINK;
        else if(p == 7)
            k->attributes |= TERM_REVERSE;
        else if(p == 8)
            k->attributes |= TERM_INVISIBLE;
        else if(p == 22)
            k->attributes &= (uint8_t)~TERM_BOLD;
        else if(p == 24)
            k->attributes &= (uint8_t)~TERM_UNDERLINE;
        else if(p == 25)
            k->attributes &= (uint8_t)~TERM_BLINK;
        else if(p == 27)
            k->attributes &= (uint8_t)~TERM_REVERSE;
        else if(p == 28)
            k->attributes &= (uint8_t)~TERM_INVISIBLE;
        else if(p >= 30 && p <= 37)
            k->foreground = (uint8_t)(p - 30);
        else if(p == 39)
            k->foreground = t->default_foreground;
        else if(p >= 40 && p <= 47)
            k->background = (uint8_t)(p - 40);
        else if(p == 49)
            k->background = t->default_background;
        else if(p >= 90 && p <= 97)
            k->foreground = (uint8_t)(p - 90 + 8);
        else if(p >= 100 && p <= 107)
            k->background = (uint8_t)(p - 100 + 8);
        else if(p == 38 || p == 48)
        {
            colour = extended_colour(t, i, &used);

            if(colour >= 0 && p == 38) k->foreground = (uint8_t)colour;

            if(colour >= 0 && p == 48) k->background = (uint8_t)colour;

            i += used;
        }
    }
}

static void switch_screen(term *t, bool alternate)
{
    if(alternate == t->on_alternate) return;

    t->on_alternate = alternate;
    t->cells        = alternate ? t->alternate : t->main;
    term_touch(t);
}

static void set_private_mode(term *t, uint32_t mode, bool on)
{
    switch(mode)
    {
        case 1:
            t->application_cursor = on;
            break;
        case 6:
            t->cursor.origin = on;
            move_to(t, 0, 0);
            break;
        case 7:
            t->autowrap = on;
            break;
        case 25:
            t->cursor_visible = on;
            break;
        case 47:
        case 1047:
            if(!on && t->on_alternate) clear_screen(t);

            switch_screen(t, on);
            break;
        case 1048:
            if(on)
                t->saved = t->cursor;
            else
                t->cursor = t->saved;
            break;
        case 1049:
            if(on && !t->on_alternate)
            {
                t->saved_main = t->cursor;
                switch_screen(t, true);
                clear_screen(t);
            }
            else if(!on && t->on_alternate)
            {
                switch_screen(t, false);
                t->cursor = t->saved_main;
            }
            break;
        default:
            // 132 columns, mouse modes, bracketed paste and the rest change nothing shown.
            break;
    }
}

static void device_status(term *t)
{
    char text[32];

    if(parameter(t, 0, 0) == 5)
        reply(t, "\033[0n");
    else if(parameter(t, 0, 0) == 6)
    {
        int y = t->cursor.y - (t->cursor.origin ? t->top : 0);

        snprintf(text, sizeof(text), "\033[%d;%dR", y + 1, t->cursor.x + 1);
        reply(t, text);
    }
}

static void erase_display(term *t, int how)
{
    term_cursor *k = &t->cursor;

    if(how == 0)
    {
        fill(t, k->x, k->y, t->columns);

        for(int y = k->y + 1; y < t->rows; y++) fill(t, 0, y, t->columns);
    }
    else if(how == 1)
    {
        for(int y = 0; y < k->y; y++) fill(t, 0, y, t->columns);

        fill(t, 0, k->y, k->x + 1);
    }
    else if(how == 2 || how == 3)
        clear_screen(t);
}

static void erase_line(term *t, int how)
{
    term_cursor *k = &t->cursor;

    if(how == 0)
        fill(t, k->x, k->y, t->columns);
    else if(how == 1)
        fill(t, 0, k->y, k->x + 1);
    else if(how == 2)
        fill(t, 0, k->y, t->columns);
}

static void tab_forward(term *t, int n)
{
    term_cursor *k = &t->cursor;

    while(n-- > 0)
    {
        do k->x++;
        while(k->x < t->columns - 1 && !t->tabs[k->x]);

        if(k->x >= t->columns - 1)
        {
            k->x = t->columns - 1;
            break;
        }
    }

    k->wrap_pending = false;
}

/** Carries out the control sequence ended by @p final. */
static void control_sequence(term *t, uint8_t final)
{
    term_cursor *k = &t->cursor;
    int          n = parameter(t, 0, 1);

    if(t->private_mark == '?')
    {
        if(final == 'h' || final == 'l')
            for(int i = 0; i < t->count; i++) set_private_mode(t, t->parameters[i], final == 'h');

        return;
    }

    if(t->private_mark == '>')
    {
        if(final == 'c') reply(t, "\033[>0;10;1c");

        return;
    }

    if(t->private_mark) return;

    if(t->intermediate == '!' && final == 'p')
    {
        // DECSTR, a soft reset: the modes, the region and the attributes, not the screen.
        t->insert = t->application_cursor = t->application_keypad = false;
        t->autowrap = t->cursor_visible = true;
        t->top                          = 0;
        t->bottom                       = t->rows - 1;
        reset_cursor(t, &t->saved);
        k->foreground = t->default_foreground;
        k->background = t->default_background;
        k->attributes = 0;
        k->origin     = false;
        return;
    }

    if(t->intermediate) return;

    switch(final)
    {
        case '@':
            n = clamp(n, 0, t->columns - k->x);
            memmove(cell_at(t, k->x + n, k->y), cell_at(t, k->x, k->y),
                    (size_t)(t->columns - k->x - n) * sizeof(term_cell));
            fill(t, k->x, k->y, k->x + n);
            break;
        case 'A':
            k->y            = clamp(k->y - n, k->y >= t->top ? t->top : 0, t->rows - 1);
            k->wrap_pending = false;
            break;
        case 'B':
        case 'e':
            k->y            = clamp(k->y + n, 0, k->y <= t->bottom ? t->bottom : t->rows - 1);
            k->wrap_pending = false;
            break;
        case 'C':
        case 'a':
            k->x            = clamp(k->x + n, 0, t->columns - 1);
            k->wrap_pending = false;
            break;
        case 'D':
            k->x            = clamp(k->x - n, 0, t->columns - 1);
            k->wrap_pending = false;
            break;
        case 'E':
            k->x            = 0;
            k->y            = clamp(k->y + n, 0, k->y <= t->bottom ? t->bottom : t->rows - 1);
            k->wrap_pending = false;
            break;
        case 'F':
            k->x            = 0;
            k->y            = clamp(k->y - n, k->y >= t->top ? t->top : 0, t->rows - 1);
            k->wrap_pending = false;
            break;
        case 'G':
        case '`':
            k->x            = clamp(n - 1, 0, t->columns - 1);
            k->wrap_pending = false;
            break;
        case 'H':
        case 'f':
            move_to(t, parameter(t, 1, 1) - 1, n - 1);
            break;
        case 'I':
            tab_forward(t, n);
            break;
        case 'J':
            erase_display(t, parameter(t, 0, 0));
            break;
        case 'K':
            erase_line(t, parameter(t, 0, 0));
            break;
        case 'L':
            if(k->y >= t->top && k->y <= t->bottom) scroll(t, k->y, t->bottom, -n);

            k->x = 0;
            break;
        case 'M':
            if(k->y >= t->top && k->y <= t->bottom) scroll(t, k->y, t->bottom, n);

            k->x = 0;
            break;
        case 'P':
            n = clamp(n, 0, t->columns - k->x);
            memmove(cell_at(t, k->x, k->y), cell_at(t, k->x + n, k->y),
                    (size_t)(t->columns - k->x - n) * sizeof(term_cell));
            fill(t, t->columns - n, k->y, t->columns);
            break;
        case 'S':
            scroll(t, t->top, t->bottom, n);
            break;
        case 'T':
            // With more than one parameter, it is a mouse tracking request.
            if(t->count <= 1) scroll(t, t->top, t->bottom, -n);
            break;
        case 'X':
            fill(t, k->x, k->y, k->x + n);
            break;
        case 'Z':
            while(n-- > 0 && k->x > 0) do
                    k->x--;
                while(k->x > 0 && !t->tabs[k->x]);
            k->wrap_pending = false;
            break;
        case 'b':
            for(int i = 0; i < n && i < t->columns * t->rows; i++) put(t, t->last);
            break;
        case 'c':
            if(!parameter(t, 0, 0)) reply(t, "\033[?1;2c");
            break;
        case 'd':
            move_to(t, k->x, n - 1);
            break;
        case 'g':
            if(parameter(t, 0, 0) == 0)
                t->tabs[k->x] = 0;
            else if(parameter(t, 0, 0) == 3)
                memset(t->tabs, 0, (size_t)t->columns);
            break;
        case 'h':
        case 'l':
            for(int i = 0; i < t->count; i++)
                if(t->parameters[i] == 4)
                    t->insert = final == 'h';
                else if(t->parameters[i] == 20)
                    t->newline_mode = final == 'h';
            break;
        case 'm':
            select_graphic_rendition(t);
            break;
        case 'n':
            device_status(t);
            break;
        case 'r':
        {
            int top = parameter(t, 0, 1) - 1, bottom = parameter(t, 1, t->rows) - 1;

            if(bottom > t->rows - 1) bottom = t->rows - 1;

            if(top < bottom)
            {
                t->top    = top;
                t->bottom = bottom;
                move_to(t, 0, 0);
            }
            break;
        }
        case 's':
            t->saved = *k;
            break;
        case 'u':
            *k = t->saved;
            break;
        default:
            break;
    }
}

static void escape_final(term *t, uint8_t c)
{
    term_cursor *k = &t->cursor;

    t->state = GROUND;

    switch(c)
    {
        case '[':
            t->state        = CSI;
            t->count        = 0;
            t->digits       = false;
            t->private_mark = 0;
            t->intermediate = 0;
            memset(t->parameters, 0, sizeof(t->parameters));
            break;
        case ']':
        case 'P':
        case '_':
        case '^':
        case 'X':
            t->state = STRING;
            break;
        case '(':
        case ')':
        case '*':
        case '+':
            t->designate = (uint8_t)(c - '(');
            t->state     = ESCAPE_CHARSET;
            break;
        case '#':
            t->state = ESCAPE_HASH;
            break;
        case '%':
        case ' ':
            t->state = ESCAPE_SKIP;
            break;
        case '7':
            t->saved = *k;
            break;
        case '8':
            *k = t->saved;
            break;
        case 'D':
            index_down(t);
            break;
        case 'E':
            k->x = 0;
            index_down(t);
            break;
        case 'M':
            index_up(t);
            break;
        case 'H':
            t->tabs[k->x] = 1;
            break;
        case 'c':
            term_reset(t);
            break;
        case '=':
            t->application_keypad = true;
            break;
        case '>':
            t->application_keypad = false;
            break;
        default:
            break;
    }
}

/** A C0 control character: true when it was one. */
static bool control(term *t, uint8_t c)
{
    term_cursor *k = &t->cursor;

    switch(c)
    {
        case 7:
            t->bells++;
            return true;
        case 8:
            if(k->x > 0) k->x--;

            k->wrap_pending = false;
            return true;
        case 9:
            tab_forward(t, 1);
            return true;
        case 10:
        case 11:
        case 12:
            if(t->newline_mode) k->x = 0;

            index_down(t);
            k->wrap_pending = false;
            return true;
        case 13:
            k->x            = 0;
            k->wrap_pending = false;
            return true;
        case 14:
            k->shift = 1;
            return true;
        case 15:
            k->shift = 0;
            return true;
        case 0x18:
        case 0x1A:
            t->state = GROUND;
            return true;
        case 0x1B:
            t->state = ESCAPE;
            return true;
        default:
            return c < 0x20 || c == 0x7F;
    }
}

static void byte(term *t, uint8_t c)
{
    // Strings end at BEL or ST and take everything else, controls included.
    if(t->state == STRING || t->state == STRING_ESCAPE)
    {
        if(c == 7 || (t->state == STRING_ESCAPE && c == '\\'))
            t->state = GROUND;
        else if(c == 0x1B)
            t->state = STRING_ESCAPE;
        else
            t->state = STRING;

        return;
    }

    if(t->state == GROUND && (c >= 0x80 || t->utf8_needed))
    {
        if(c >= 0x80 && c < 0xC0 && t->utf8_needed)
        {
            t->utf8 = t->utf8 << 6 | (c & 0x3F);

            if(!--t->utf8_needed) put(t, t->utf8);

            return;
        }

        if(t->utf8_needed)
        {
            // A character cut short.
            t->utf8_needed = 0;
            put(t, 0xFFFD);
        }

        if(c >= 0xC2 && c < 0xE0)
        {
            t->utf8        = c & 0x1F;
            t->utf8_needed = 1;
            return;
        }

        if(c >= 0xE0 && c < 0xF0)
        {
            t->utf8        = c & 0x0F;
            t->utf8_needed = 2;
            return;
        }

        if(c >= 0xF0 && c < 0xF5)
        {
            t->utf8        = c & 0x07;
            t->utf8_needed = 3;
            return;
        }

        if(c >= 0x80)
        {
            put(t, 0xFFFD);
            return;
        }
    }

    if(control(t, c)) return;

    switch(t->state)
    {
        case GROUND:
            put(t, c);
            break;
        case ESCAPE:
            if(c >= 0x20 && c <= 0x2F && c != '(' && c != ')' && c != '*' && c != '+' && c != '#' && c != '%' &&
               c != ' ')
                break;

            escape_final(t, c);
            break;
        case ESCAPE_CHARSET:
            if(t->designate < 2) t->cursor.charsets[t->designate] = c;

            t->state = GROUND;
            break;
        case ESCAPE_HASH:
            // DECALN fills the screen with E; the double size lines are shown as they are.
            if(c == '8')
                for(int y = 0; y < t->rows; y++)
                    for(int x = 0; x < t->columns; x++)
                    {
                        term_cell *cell = cell_at(t, x, y);

                        cell->character  = 'E';
                        cell->foreground = t->default_foreground;
                        cell->background = t->default_background;
                        cell->attributes = 0;
                        mark(t, y, y);
                    }

            t->state = GROUND;
            break;
        case ESCAPE_SKIP:
            t->state = GROUND;
            break;
        case CSI:
            if(c >= '0' && c <= '9')
            {
                if(!t->count) t->count = 1;

                uint32_t *p = &t->parameters[t->count - 1];

                if(*p < 100000) *p = *p * 10 + (uint32_t)(c - '0');
            }
            else if(c == ';' || c == ':')
            {
                if(!t->count) t->count = 1;

                if(t->count < TERM_MAX_PARAMETERS) t->parameters[t->count++] = 0;
            }
            else if(c >= '<' && c <= '?')
                t->private_mark = c;
            else if(c >= 0x20 && c <= 0x2F)
                t->intermediate = c;
            else if(c >= 0x40 && c <= 0x7E)
            {
                t->state = GROUND;
                control_sequence(t, c);
            }
            break;
        default:
            t->state = GROUND;
            break;
    }
}

void term_write(term *t, const void *data, size_t length)
{
    const uint8_t *bytes = data;

    for(size_t i = 0; i < length; i++) byte(t, bytes[i]);
}

size_t term_key(const term *t, term_key_code key, char out[8])
{
    static const char  arrows[]   = "ABCD";
    static const char *tilde[]    = {"2", "3", "5", "6"};
    static const char *function[] = {"15", "17", "18", "19", "20", "21", "23", "24"};

    if(key <= TERM_KEY_LEFT)
        return (size_t)snprintf(out, 8, "\033%c%c", t->application_cursor ? 'O' : '[', arrows[key]);

    if(key == TERM_KEY_HOME || key == TERM_KEY_END)
        return (size_t)snprintf(out, 8, "\033%c%c", t->application_cursor ? 'O' : '[',
                                key == TERM_KEY_HOME ? 'H' : 'F');

    if(key >= TERM_KEY_INSERT && key <= TERM_KEY_PAGE_DOWN)
        return (size_t)snprintf(out, 8, "\033[%s~", tilde[key - TERM_KEY_INSERT]);

    if(key >= TERM_KEY_F1 && key < TERM_KEY_F1 + 4) return (size_t)snprintf(out, 8, "\033O%c", 'P' + key - TERM_KEY_F1);

    if(key >= TERM_KEY_F1 + 4 && key <= TERM_KEY_F12)
        return (size_t)snprintf(out, 8, "\033[%s~", function[key - TERM_KEY_F1 - 4]);

    return 0;
}