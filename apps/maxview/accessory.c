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
 * @file accessory.c
 * @brief MAXVIEW's accessories, the Calculator and the Clock: windows of their own over the desktop's, as the ViewMAX
 *        User Guide's chapter 6 describes them.
 *
 * An accessory comes in front, active, when it is chosen, clicked or reached with Tab; a click in a window sends it
 * behind the windows, where it shows only between them. Its title bar moves it, its close box or Alt+F4 puts it
 * away. The Calculator's layout and colours are ViewMAX's, measured from it.
 */

#include <string.h>

#include <dos64/dos64.h>

#include "accessory.h"

#define KEY_TAB       0x0F09
#define KEY_SHIFT_TAB 0x0F00
#define KEY_ALT_F4    0x6B00
#define KEY_ENTER     0x1C0D
#define KEY_PAD_ENTER 0xE00D
#define KEY_BACKSPACE 0x0E08
#define KEY_ESC       0x011B
#define KEY_LEFT      0x4B00
#define KEY_RIGHT     0x4D00
#define KEY_UP        0x4800
#define KEY_DOWN      0x5000
#define KEY_SPACE     0x3920

static const char *const titles[ACC_COUNT] = {"Calculator", "Clock"};

// ----- The Calculator's keys: a 5 by 5 grid, +\- two columns wide.

typedef struct
{
    const char *label;
    int         key;
    int         column, row, span;
    bool        digit;  ///< White; the others are cyan.
} calc_button;

static const calc_button buttons[] = {
    {  "EC",     CALC_EC, 0, 0, 1, false},
    {   "C",      CALC_C, 1, 0, 1, false},
    {"+\\-",   CALC_SIGN, 2, 0, 2, false},
    {   "*",         '*', 4, 0, 1, false},
    {  "MC",     CALC_MC, 0, 1, 1, false},
    {   "7",         '7', 1, 1, 1,  true},
    {   "8",         '8', 2, 1, 1,  true},
    {   "9",         '9', 3, 1, 1,  true},
    {   "/",         '/', 4, 1, 1, false},
    {  "MR",     CALC_MR, 0, 2, 1, false},
    {   "4",         '4', 1, 2, 1,  true},
    {   "5",         '5', 2, 2, 1,  true},
    {   "6",         '6', 3, 2, 1,  true},
    {   "+",         '+', 4, 2, 1, false},
    {  "M+",  CALC_MPLUS, 0, 3, 1, false},
    {   "1",         '1', 1, 3, 1,  true},
    {   "2",         '2', 2, 3, 1,  true},
    {   "3",         '3', 3, 3, 1,  true},
    {   "-",         '-', 4, 3, 1, false},
    {  "M-", CALC_MMINUS, 0, 4, 1, false},
    {   "0",         '0', 1, 4, 1,  true},
    {   ".",         '.', 2, 4, 1, false},
    {   "%",         '%', 3, 4, 1, false},
    {   "=",         '=', 4, 4, 1, false},
};

#define BUTTONS (int)(sizeof(buttons) / sizeof(buttons[0]))

/** A key's place in the Calculator at @p w. */
static gfx_rect button_rect(gfx_rect w, const calc_button *b)
{
    static const int xs[5] = {16, 48, 72, 96, 120};
    int              x = xs[b->column], width = b->column ? 17 : 25;

    if(b->span > 1) width = xs[b->column + b->span - 1] + 17 - x;

    return (gfx_rect){w.x + x, w.y + 64 + 32 * b->row, width, 20};
}

static ui_window frame(const accessories *a, int k)
{ return (ui_window){.r = a->r[k], .title = titles[k], .active = a->front == k && a->active, .close = true}; }

static void draw_calculator(accessories *a, gfx_rect w)
{
    gfx_surface *g    = a->u->g;
    ui_window    f    = frame(a, ACC_CALCULATOR);
    gfx_rect     body = ui_window_content(&f);
    char         text[32];

    gfx_fill(g, body, GFX_LIGHT_BLUE);

    // The value window: the value at its right, an m at its left when the memory holds one.
    gfx_rect value = {w.x + 9, w.y + 33, 139, 16};

    gfx_fill(g, value, GFX_YELLOW);
    calc_display(&a->calc, text, sizeof(text));
    gfx_text(g, a->u->font, value.x + value.w - 4 - (int)strlen(text) * 8, value.y, text, strlen(text), GFX_BLACK, -1);

    if(calc_memory(&a->calc)) gfx_text(g, a->u->font, value.x + 3, value.y, "m", 1, GFX_BLACK, -1);

    for(int i = 0; i < BUTTONS; i++)
    {
        gfx_rect r = button_rect(w, &buttons[i]);
        int      n = (int)strlen(buttons[i].label);

        gfx_fill(g, r, buttons[i].digit ? GFX_WHITE : GFX_LIGHT_CYAN);
        gfx_frame(g, r, 1, GFX_BLACK);
        gfx_text(g, a->u->font, r.x + (r.w - n * 8) / 2, r.y + 2, buttons[i].label, (size_t)n, GFX_BLACK, -1);
    }
}

// ----- The Clock: C or A, the time and the alarm's note, then the date.

/** The time and date now. */
static face_time now(void)
{
    dos64_time t = {0};

    dos64_get_time(&t);
    return (face_time){t.year ? t.year : 1980, t.month ? t.month : 1, t.day ? t.day : 1, t.hour, t.minute};
}

/** What the Clock shows: the time now, or the alarm's with today's date. */
static face_time shown_time(const accessories *a)
{
    face_time t = now();

    if(a->alarm_mode)
    {
        t.hour   = a->alarm.hour;
        t.minute = a->alarm.minute;
    }

    return t;
}

/** The Clock's parts: the mode box, the time, the note box, the date. */
static void clock_parts(const accessories *a, gfx_rect *mode, gfx_rect *time, gfx_rect *note, gfx_rect *date)
{
    ui_window f = frame(a, ACC_CLOCK);
    gfx_rect  c = ui_window_content(&f);

    *mode = (gfx_rect){c.x, c.y, 16, 18};
    *note = (gfx_rect){c.x + c.w - 16, c.y, 16, 18};
    *time = (gfx_rect){mode->x + 16, c.y, c.w - 32, 18};
    *date = (gfx_rect){c.x, c.y + 18, c.w, c.h - 18};
}

/** Where field @p i's characters are, in the time or the date. */
static gfx_rect field_rect(const accessories *a, int i)
{
    gfx_rect  mode, time, note, date;
    char      t[16], d[16];
    int       at[FACE_FIELDS][2];
    face_time ft = shown_time(a);

    clock_parts(a, &mode, &time, &note, &date);
    face_text(&ft, t, d, at);

    gfx_rect line = i <= FACE_AMPM ? time : date;
    int      n = (int)strlen(i <= FACE_AMPM ? t : d), x = line.x + (line.w - n * 8) / 2;

    return (gfx_rect){x + at[i][0] * 8, line.y + (line.h - UI_LINE) / 2, at[i][1] * 8, UI_LINE};
}

static void draw_clock(accessories *a)
{
    gfx_surface *g = a->u->g;
    gfx_rect     mode, time, note, date;
    char         t[16], d[16];
    int          at[FACE_FIELDS][2];
    face_time    ft = shown_time(a);

    clock_parts(a, &mode, &time, &note, &date);
    face_text(&ft, t, d, at);

    gfx_fill(g, mode, GFX_WHITE);
    gfx_text(g, a->u->font, mode.x + 4, mode.y + 1, a->alarm_mode ? "A" : "C", 1, GFX_BLACK, -1);
    gfx_fill(g, time, GFX_LIGHT_GREEN);
    gfx_text(g, a->u->font, time.x + (time.w - (int)strlen(t) * 8) / 2, time.y + 1, t, strlen(t), GFX_BLACK, -1);
    gfx_fill(g, date, GFX_LIGHT_CYAN);
    gfx_text(g, a->u->font, date.x + (date.w - (int)strlen(d) * 8) / 2, date.y + (date.h - UI_LINE) / 2, d, strlen(d),
             GFX_BLACK, -1);

    // The alarm's note: an eighth note, dimmed while the alarm is off.
    gfx_fill(g, note, GFX_WHITE);
    gfx_vline(g, note.x + 10, note.y + 3, 10, GFX_BLACK);
    gfx_pixel(g, note.x + 11, note.y + 4, GFX_BLACK);
    gfx_pixel(g, note.x + 12, note.y + 5, GFX_BLACK);
    gfx_pixel(g, note.x + 12, note.y + 6, GFX_BLACK);
    gfx_disc(g, note.x + 8, note.y + 13, 2, GFX_BLACK);

    if(!a->alarm_on)
        for(int y = note.y; y < note.y + note.h; y++)
            for(int x = note.x; x < note.x + note.w; x++)
                if((x + y) & 1) gfx_pixel(g, x, y, GFX_WHITE);

    if(a->field != FACE_NONE && a->front == ACC_CLOCK && a->active) gfx_invert(g, field_rect(a, a->field));
}

/** Draws accessory @p k whole, within the clip. */
static void draw(accessories *a, int k)
{
    ui_window f = frame(a, k);

    ui_window_draw(a->u, &f);

    if(k == ACC_CALCULATOR)
        draw_calculator(a, a->r[k]);
    else
        draw_clock(a);
}

// ----- Behind the windows: only where the desktop shows.

/** Takes @p hole out of the rectangles in @p rects, of which there are @p *n, at most @p max. */
static void subtract(gfx_rect *rects, int *n, int max, gfx_rect hole)
{
    int count = *n;

    for(int i = 0; i < count; i++)
    {
        gfx_rect r = rects[i], cut = gfx_intersect(r, hole);

        if(cut.w <= 0 || cut.h <= 0) continue;

        // The parts of r above, below, left and right of the hole replace it.
        gfx_rect parts[4] = {
            {          r.x,           r.y,                         r.w,                 cut.y - r.y},
            {          r.x, cut.y + cut.h,                         r.w, r.y + r.h - (cut.y + cut.h)},
            {          r.x,         cut.y,                 cut.x - r.x,                       cut.h},
            {cut.x + cut.w,         cut.y, r.x + r.w - (cut.x + cut.w),                       cut.h},
        };

        rects[i] = rects[--count];
        i--;

        for(int k = 0; k < 4; k++)
            if(parts[k].w > 0 && parts[k].h > 0 && count < max) rects[count++] = parts[k];
    }

    *n = count;
}

void acc_paint(accessories *a, gfx_rect r)
{
    gfx_surface *g = a->u->g;
    gfx_rect     windows[2];
    int          n_windows = view_window_rects(a->v, windows);

    for(int k = 0; k < ACC_COUNT; k++)
    {
        if(!a->open[k] || k == a->front) continue;

        gfx_rect parts[32] = {gfx_intersect(r, a->r[k])};
        int      n         = parts[0].w > 0 && parts[0].h > 0;

        for(int w = 0; w < n_windows; w++) subtract(parts, &n, 32, windows[w]);

        for(int p = 0; p < n; p++)
        {
            gfx_clip(g, parts[p]);
            draw(a, k);
        }

        gfx_unclip(g);
    }

    if(a->front >= 0 && a->open[a->front])
    {
        gfx_rect part = gfx_intersect(r, a->r[a->front]);

        if(part.w > 0 && part.h > 0)
        {
            gfx_clip(g, part);
            draw(a, a->front);
            gfx_unclip(g);
        }
    }
}

// ----- Order and focus

static void present_all(accessories *a)
{
    a->v->dimmed = a->active;
    view_draw(a->v);
}

void acc_init(accessories *a, ui *u, view *v)
{
    memset(a, 0, sizeof(*a));
    a->u                 = u;
    a->v                 = v;
    a->front             = -1;
    a->r[ACC_CALCULATOR] = (gfx_rect){240, 109, 155, 224};
    a->r[ACC_CLOCK]      = (gfx_rect){16, 22, 132, 59};
    a->field             = FACE_NONE;
    a->typed             = -1;
    a->alarm             = (face_time){1980, 1, 1, 0, 0};
    a->shown             = -1;
    a->rang              = -1;
    calc_init(&a->calc);
}

void acc_open(accessories *a, int kind)
{
    a->open[kind] = true;
    a->front      = kind;
    a->active     = true;
    present_all(a);
}

static void close_accessory(accessories *a, int kind)
{
    a->open[kind] = false;

    if(a->front == kind)
    {
        a->front  = -1;
        a->active = false;
    }

    present_all(a);
}

/** The next open accessory after @p from, or -1. */
static int next_open(const accessories *a, int from)
{
    for(int k = from + 1; k < ACC_COUNT; k++)
        if(a->open[k]) return k;

    return -1;
}

/** The accessory whose visible part is at @p x, @p y, or -1. */
static int accessory_at(accessories *a, int x, int y)
{
    if(a->front >= 0 && a->open[a->front] && gfx_contains(a->r[a->front], x, y)) return a->front;

    gfx_rect windows[2];
    int      n = view_window_rects(a->v, windows);

    for(int w = 0; w < n; w++)
        if(gfx_contains(windows[w], x, y)) return -1;

    for(int k = 0; k < ACC_COUNT; k++)
        if(a->open[k] && gfx_contains(a->r[k], x, y)) return k;

    return -1;
}

/** Moves accessory @p k with the mouse, from a press at @p x, @p y on its title bar, its outline following. */
static void drag(accessories *a, int k, int x, int y)
{
    gfx_surface *g = a->u->g;
    gfx_rect     r = a->r[k];

    for(;;)
    {
        gfx_rect lines[4] = {
            {          r.x,           r.y, r.w,       1},
            {          r.x, r.y + r.h - 1, r.w,       1},
            {          r.x,       r.y + 1,   1, r.h - 2},
            {r.x + r.w - 1,       r.y + 1,   1, r.h - 2}
        };

        for(int i = 0; i < 4; i++) gfx_invert(g, lines[i]);

        if(a->u->present) a->u->present(r);

        event e;

        input_next(&e, 1000);

        for(int i = 0; i < 4; i++) gfx_invert(g, lines[i]);

        if(a->u->present) a->u->present(r);

        if(e.kind == EVENT_MOVE || e.kind == EVENT_RELEASE)
        {
            r.x = a->r[k].x + e.x - x;
            r.y = a->r[k].y + e.y - y;

            // Under the menu bar, and on the screen.
            if(r.y < UI_MENU_HEIGHT) r.y = UI_MENU_HEIGHT;
            if(r.x < 0) r.x = 0;
            if(r.x + r.w > g->width) r.x = g->width - r.w;
            if(r.y + r.h > g->height) r.y = g->height - r.h;
        }

        if(e.kind == EVENT_RELEASE) break;
    }

    a->r[k] = r;
    present_all(a);
}

/** The Clock's settings changed by @p changed: the time and date are set, or the alarm's time; a beep when it is
 *  refused. */
static void clock_change(accessories *a, bool (*change)(face_time *, int, int *, int), int value)
{
    face_time t     = shown_time(a);
    bool      taken = change(&t, a->field, &a->typed, value);

    if(!taken)
    {
        if(a->v->prefs.sound) dos64_beep(880, 100);
        return;
    }

    if(a->alarm_mode)
        a->alarm = t;
    else
    {
        dos64_time set = {0};

        dos64_get_time(&set);
        set.year   = (uint16_t)t.year;
        set.month  = (uint8_t)t.month;
        set.day    = (uint8_t)t.day;
        set.hour   = (uint8_t)t.hour;
        set.minute = (uint8_t)t.minute;
        dos64_set_time(&set);
    }
}

static bool step_up(face_time *t, int field, int *typed, int value)
{
    *typed = -1;
    return face_step(t, field, value);
}

static void clock_key(accessories *a, uint16_t key)
{
    char ch = (char)(key & 0xFF);

    if(key == KEY_LEFT || key == KEY_RIGHT)
    {
        a->field = (a->field + (key == KEY_RIGHT ? 1 : FACE_FIELDS)) % (FACE_FIELDS + 1);
        a->typed = -1;
    }
    else if((key == KEY_UP || key == KEY_DOWN) && a->field != FACE_NONE)
        clock_change(a, step_up, key == KEY_UP ? 1 : -1);
    else if(ch >= '0' && ch <= '9' && a->field != FACE_NONE)
        clock_change(a, face_type, ch - '0');
    else if(key == KEY_ENTER || key == KEY_PAD_ENTER)
    {
        // The alarm's time, from 12.00 am, or the clock's again.
        a->alarm_mode = !a->alarm_mode;
        a->typed      = -1;

        if(a->alarm_mode) a->alarm.hour = a->alarm.minute = 0;
    }
    else if(key == KEY_SPACE)
        a->alarm_on = !a->alarm_on;
}

static void clock_press(accessories *a, int x, int y)
{
    gfx_rect mode, time, note, date;

    clock_parts(a, &mode, &time, &note, &date);
    a->typed = -1;

    if(gfx_contains(mode, x, y))
    {
        a->alarm_mode = !a->alarm_mode;

        if(a->alarm_mode) a->alarm.hour = a->alarm.minute = 0;
    }
    else if(gfx_contains(note, x, y))
        a->alarm_on = !a->alarm_on;
    else
    {
        a->field = FACE_NONE;

        for(int i = 0; i < FACE_FIELDS; i++)
            if(gfx_contains(field_rect(a, i), x, y)) a->field = i;
    }

    present_all(a);
}

void acc_tick(accessories *a)
{
    face_time t      = now();
    int       minute = t.hour * 60 + t.minute;

    // The alarm, once in its minute, whether the Clock shows or not.
    if(a->alarm_on && t.hour == a->alarm.hour && t.minute == a->alarm.minute && a->rang != minute)
    {
        a->rang = minute;
        dos64_beep(880, 1000);
    }

    if(a->open[ACC_CLOCK] && minute != a->shown)
    {
        a->shown = minute;
        acc_paint(a, a->r[ACC_CLOCK]);

        if(a->u->present) a->u->present(a->r[ACC_CLOCK]);
    }
}

static void calculator_press(accessories *a, int x, int y)
{
    for(int i = 0; i < BUTTONS; i++)
    {
        gfx_rect r = button_rect(a->r[ACC_CALCULATOR], &buttons[i]);

        if(!gfx_contains(r, x, y)) continue;

        calc_key(&a->calc, buttons[i].key);
        present_all(a);
        return;
    }
}

bool acc_event(accessories *a, const event *e)
{
    bool any = next_open(a, -1) >= 0;

    if(e->kind == EVENT_KEY)
    {
        if(!a->active)
        {
            // Tab from the last window goes on to the accessories.
            gfx_rect windows[2];
            int      n = view_window_rects(a->v, windows);

            if(any && e->key == KEY_TAB && (n < 2 || a->v->active == 1))
            {
                a->front  = next_open(a, -1);
                a->active = true;
                present_all(a);
                return true;
            }

            return false;
        }

        int k = a->front;

        if(e->key == KEY_TAB || e->key == KEY_SHIFT_TAB)
        {
            // The next accessory, then the windows again.
            int next = next_open(a, k);

            if(next >= 0)
                a->front = next;
            else
            {
                a->active    = false;
                a->v->active = 0;
            }

            present_all(a);
            return true;
        }

        if(e->key == KEY_ALT_F4)
        {
            close_accessory(a, k);
            return true;
        }

        if(k == ACC_CLOCK)
        {
            clock_key(a, e->key);
            present_all(a);
            return true;
        }

        if(k == ACC_CALCULATOR)
        {
            char ch = (char)(e->key & 0xFF);

            if(e->key == KEY_ENTER || e->key == KEY_PAD_ENTER)
                calc_key(&a->calc, '=');
            else if(e->key == KEY_BACKSPACE)
                calc_key(&a->calc, CALC_EC);
            else if(e->key == KEY_ESC)
                calc_key(&a->calc, CALC_C);
            else if(!calc_typed(&a->calc, ch))
                return true;

            present_all(a);
        }

        return true;
    }

    if(e->kind != EVENT_PRESS && e->kind != EVENT_DOUBLE) return false;

    int k = accessory_at(a, e->x, e->y);

    if(k < 0)
    {
        // A click elsewhere sends the accessory in front behind the windows.
        if(a->active || a->front >= 0)
        {
            a->front  = -1;
            a->active = false;
            present_all(a);
        }

        return false;
    }

    if(a->front != k || !a->active)
    {
        a->front  = k;
        a->active = true;
        present_all(a);
    }

    ui_window f = frame(a, k);

    switch(ui_window_part(&f, e->x, e->y))
    {
        case UI_CLOSE:
            close_accessory(a, k);
            break;
        case UI_TITLE:
            drag(a, k, e->x, e->y);
            break;
        default:
            if(k == ACC_CALCULATOR)
                calculator_press(a, e->x, e->y);
            else
                clock_press(a, e->x, e->y);
            break;
    }

    return true;
}