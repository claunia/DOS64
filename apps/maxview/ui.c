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
 * @file ui.c
 * @brief MAXVIEW's menus, windows, dialogs and alerts, as the ViewMAX User Guide describes them.
 *
 * The look is ViewMAX/2's on VGA: raised things have a black border, a light top and left edge, a dark bottom and
 * right edge and a patterned face; title bars bear their title in a white box; underlined letters have a red bar
 * under them (D229).
 */

#include <stdlib.h>
#include <string.h>

#include "ui.h"

#define BOX          17  ///< Close, resize and scroll arrow boxes, and scroll bars' width.
#define BUTTON_H     18
#define FRAME        15  ///< A dialog's frame around its panel.
#define DIALOG_TITLE 18

// Keys, as BIOS gives them.
#define KEY_TAB       0x0F09
#define KEY_SHIFT_TAB 0x0F00
#define KEY_ENTER     0x1C0D
#define KEY_PAD_ENTER 0xE00D
#define KEY_ESC       0x011B
#define KEY_SPACE     0x3920
#define KEY_UP        0x4800
#define KEY_DOWN      0x5000
#define KEY_LEFT      0x4B00
#define KEY_RIGHT     0x4D00
#define KEY_HOME      0x4700
#define KEY_END       0x4F00
#define KEY_DELETE    0x5300
#define KEY_BACKSPACE 0x0E08
#define KEY_F1        0x3B00

/// Scan codes of the letters, which Alt with a letter gives with no character.
static const char alt_letters[] = "QWERTYUIOP\0\0\0\0ASDFGHJKL\0\0\0\0\0ZXCVBNM";

char ui_alt_letter(uint16_t key, unsigned shift)
{
    uint8_t scan = key >> 8;

    if((key & 0xFF) && !(shift & INPUT_ALT)) return 0;

    if(scan >= 0x10 && scan < 0x10 + sizeof(alt_letters) - 1) return alt_letters[scan - 0x10];

    return 0;
}

ui_theme ui_default_theme(void)
{
    // ViewMAX's Color scheme in GEM's palette, which MAXVIEW loads (schemes.c), as its colour set 1 gives it.
    return (ui_theme){
        .text         = GFX_BLACK,
        .paper        = GFX_WHITE,
        .mnemonic     = GFX_LIGHT_RED,
        .highlight    = GFX_WHITE,
        .shadow       = GFX_DARK_GRAY,
        .desktop      = {                                          gfx_half, GFX_LIGHT_BLUE, GFX_LIGHT_GRAY},
        .face         = {                                          gfx_half, GFX_LIGHT_CYAN, GFX_LIGHT_GRAY},
        .title        = {{{0xAA, 0x77, 0xAA, 0xDD, 0xAA, 0x77, 0xAA, 0xDD}}, GFX_LIGHT_BLUE, GFX_LIGHT_CYAN},
        .inactive     = {                                          gfx_half, GFX_LIGHT_CYAN,      GFX_WHITE},
        .info         = {                                          gfx_half, GFX_LIGHT_GRAY,      GFX_WHITE},
        .track        = {{{0x00, 0x55, 0x00, 0x55, 0x00, 0x55, 0x00, 0x55}}, GFX_LIGHT_CYAN, GFX_LIGHT_GRAY},
        .dialog_title = {{{0x44, 0x00, 0x11, 0x00, 0x44, 0x00, 0x11, 0x00}},      GFX_BLACK,      GFX_WHITE},
    };
}

static void present(ui *u, gfx_rect r)
{
    if(u->present) u->present(r);
}

static void fill(ui *u, gfx_rect r, const ui_fill *f)
{ gfx_pattern_fill(u->g, r, &f->pattern, f->foreground, f->background); }

// ----- Labels

size_t ui_label(const char *label, char *out, size_t size, int *underline)
{
    size_t n = 0;

    *underline = -1;

    for(const char *p = label; *p && n + 1 < size; p++)
    {
        if(*p == '&' && p[1] && p[1] != '&')
        {
            *underline = (int)n;
            continue;
        }

        if(*p == '&') p++;

        out[n++] = *p;
    }

    out[n] = '\0';
    return n;
}

char ui_mnemonic(const char *label)
{
    char text[128];
    int  underline;

    ui_label(label, text, sizeof(text), &underline);

    if(underline < 0) return 0;

    char c = text[underline];

    return c >= 'a' && c <= 'z' ? (char)(c - 32) : c;
}

int ui_label_width(const char *label)
{
    char text[128];
    int  underline;

    return (int)ui_label(label, text, sizeof(text), &underline) * 8;
}

int ui_label_draw(ui *u, int x, int y, const char *label, uint8_t colour)
{
    char   text[128];
    int    underline;
    size_t n = ui_label(label, text, sizeof(text), &underline);

    gfx_text(u->g, u->font, x, y, text, n, colour, -1);

    if(underline >= 0) gfx_fill(u->g, (gfx_rect){x + underline * 8, y + 14, 8, 2}, u->theme.mnemonic);

    return x + (int)n * 8;
}

/** Greys out what was drawn in @p r in colour @p ink: every other one of its pixels becomes @p paper. */
static void dim(ui *u, gfx_rect r, uint8_t ink, uint8_t paper)
{
    gfx_rect c = gfx_intersect(r, u->g->clip);

    for(int y = c.y; y < c.y + c.h; y++)
        for(int x = c.x; x < c.x + c.w; x++)
        {
            uint8_t *p = u->g->pixels + (size_t)y * u->g->pitch + x;

            if(*p == ink && ((x + y) & 1)) *p = paper;
        }
}

/** A raised box: a black border, the light and dark edges, and the face; corners rounded when asked. */
static void raised(ui *u, gfx_rect r, bool round)
{
    const ui_theme *t = &u->theme;

    fill(u, (gfx_rect){r.x + 1, r.y + 1, r.w - 2, r.h - 2}, &t->face);
    gfx_frame(u->g, r, 1, t->text);
    gfx_hline(u->g, r.x + 1, r.y + 1, r.w - 3, t->highlight);
    gfx_vline(u->g, r.x + 1, r.y + 1, r.h - 3, t->highlight);
    gfx_hline(u->g, r.x + 1, r.y + r.h - 2, r.w - 2, t->shadow);
    gfx_vline(u->g, r.x + r.w - 2, r.y + 1, r.h - 2, t->shadow);

    if(round)
    {
        // The corners are left to what is under them.
        gfx_pixel(u->g, r.x, r.y, t->paper);
        gfx_pixel(u->g, r.x + r.w - 1, r.y, t->paper);
        gfx_pixel(u->g, r.x, r.y + r.h - 1, t->paper);
        gfx_pixel(u->g, r.x + r.w - 1, r.y + r.h - 1, t->paper);
    }
}

/** A title in a white box centred in @p r, dimmed when @p dimmed. */
static void boxed_title(ui *u, gfx_rect r, const char *title, bool boxed, bool dimmed)
{
    int w = (int)strlen(title) * 8, x = r.x + (r.w - w) / 2, y = r.y + (r.h - UI_LINE) / 2;

    if(boxed) gfx_fill(u->g, (gfx_rect){x - 4, r.y, w + 8, r.h}, u->theme.paper);

    gfx_text(u->g, u->font, x, y, title, strlen(title), u->theme.text, -1);

    if(dimmed) dim(u, (gfx_rect){x, y, w, UI_LINE}, u->theme.text, u->theme.paper);
}

// ----- Menus

/** The widest of a menu's labels. */
static int menu_width(const ui_menu *m)
{
    int w = 0;

    for(int i = 0; i < m->count; i++)
        if(m->items[i].label && ui_label_width(m->items[i].label) > w) w = ui_label_width(m->items[i].label);

    return w;
}

gfx_rect ui_menubar_title(const ui_menubar *bar, int menu)
{
    int x = 8;

    if(menu >= bar->right)
    {
        // The right ones end at the bar's end, the last last.
        x = bar->width - 8;

        for(int i = bar->count - 1; i >= menu; i--) x -= ui_label_width(bar->menus[i].title) + (i > menu ? 16 : 0);

        return (gfx_rect){x - 4, 0, ui_label_width(bar->menus[menu].title) + 8, UI_MENU_HEIGHT - 1};
    }

    for(int i = 0; i < menu; i++) x += ui_label_width(bar->menus[i].title) + 16;

    return (gfx_rect){x - 4, 0, ui_label_width(bar->menus[menu].title) + 8, UI_MENU_HEIGHT - 1};
}

gfx_rect ui_menu_box(const ui_menubar *bar, int menu)
{
    gfx_rect title = ui_menubar_title(bar, menu);
    int      w = menu_width(&bar->menus[menu]) + 24, h = bar->menus[menu].count * UI_LINE + 4;
    int      x = title.x;

    if(x + w > bar->width) x = bar->width - w;

    return (gfx_rect){x, UI_MENU_HEIGHT - 1, w, h};
}

gfx_rect ui_menu_item_rect(const ui_menubar *bar, int menu, int item)
{
    gfx_rect box = ui_menu_box(bar, menu);

    return (gfx_rect){box.x + 1, box.y + 2 + item * UI_LINE, box.w - 2, UI_LINE};
}

int ui_menubar_at(const ui_menubar *bar, int x, int y)
{
    for(int i = 0; i < bar->count; i++)
        if(gfx_contains(ui_menubar_title(bar, i), x, y)) return i;

    return -1;
}

int ui_menu_item_at(const ui_menubar *bar, int menu, int x, int y)
{
    for(int i = 0; i < bar->menus[menu].count; i++)
        if(gfx_contains(ui_menu_item_rect(bar, menu, i), x, y)) return i;

    return -1;
}

int ui_menubar_find(const ui_menubar *bar, char letter)
{
    for(int i = 0; i < bar->count; i++)
        if(ui_mnemonic(bar->menus[i].title) == letter) return i;

    return -1;
}

void ui_menubar_draw(ui *u, const ui_menubar *bar, int open)
{
    gfx_fill(u->g, (gfx_rect){0, 0, bar->width, UI_MENU_HEIGHT - 1}, u->theme.paper);
    gfx_hline(u->g, 0, UI_MENU_HEIGHT - 1, bar->width, u->theme.text);

    for(int i = 0; i < bar->count; i++)
    {
        gfx_rect r = ui_menubar_title(bar, i);

        ui_label_draw(u, r.x + 4, 0, bar->menus[i].title, u->theme.text);

        if(i == open) gfx_invert(u->g, r);
    }
}

static void menu_draw(ui *u, const ui_menubar *bar, int menu, int selected)
{
    const ui_menu *m   = &bar->menus[menu];
    gfx_rect       box = ui_menu_box(bar, menu);

    gfx_fill(u->g, box, u->theme.paper);
    gfx_frame(u->g, box, 1, u->theme.text);

    for(int i = 0; i < m->count; i++)
    {
        gfx_rect r = ui_menu_item_rect(bar, menu, i);

        if(!m->items[i].label)
        {
            gfx_dotted_hline(u->g, r.x, r.y + UI_LINE / 2, r.w, u->theme.text);
            continue;
        }

        ui_label_draw(u, r.x + 11, r.y, m->items[i].label, u->theme.text);

        if(!m->items[i].enabled)
            dim(u, r, u->theme.text, u->theme.paper);
        else if(i == selected)
            gfx_invert(u->g, r);
    }
}

/** The next item of an open menu from @p from in direction @p step that can be chosen, or @p from. */
static int next_item(const ui_menu *m, int from, int step)
{
    for(int i = 1; i <= m->count; i++)
    {
        int at = ((from + step * i) % m->count + m->count) % m->count;

        if(m->items[at].label && m->items[at].enabled) return at;
    }

    return from;
}

int ui_menu_run(ui *u, const ui_menubar *bar, int menu, bool by_mouse)
{
    gfx_rect screen   = {0, 0, bar->width, u->g->height};
    int      selected = by_mouse ? -1 : next_item(&bar->menus[menu], -1, 1);
    int      command  = 0;
    uint8_t *saved    = NULL;
    gfx_rect box      = {0};
    bool     pressed  = false;  // The button went down while the menu was open.

    for(bool open = true; open;)
    {
        // The menu shown: what was under it kept to be put back.
        box   = ui_menu_box(bar, menu);
        saved = malloc(gfx_save_size(box));

        if(saved) gfx_save(u->g, box, saved);

        ui_menubar_draw(u, bar, menu);
        menu_draw(u, bar, menu, selected);
        present(u, screen);

        int next = menu;

        while(next == menu && open)
        {
            event e;

            input_next(&e, 1000);

            const ui_menu *m = &bar->menus[menu];

            if(e.kind == EVENT_KEY)
            {
                char letter = ui_alt_letter(e.key, e.shift);

                if(e.key == KEY_ESC)
                    open = false;
                else if(e.key == KEY_LEFT)
                    next = (menu + bar->count - 1) % bar->count;
                else if(e.key == KEY_RIGHT)
                    next = (menu + 1) % bar->count;
                else if(e.key == KEY_UP || e.key == KEY_DOWN)
                    selected =
                        next_item(m, selected < 0 ? (e.key == KEY_UP ? 0 : -1) : selected, e.key == KEY_UP ? -1 : 1);
                else if((e.key == KEY_ENTER || e.key == KEY_PAD_ENTER) && selected >= 0)
                {
                    command = m->items[selected].command;
                    open    = false;
                }
                else if(letter && ui_menubar_find(bar, letter) >= 0)
                    next = ui_menubar_find(bar, letter);
                else
                {
                    // An item's underlined letter chooses it, with Alt or without.
                    char c = (char)(e.key & 0xFF);

                    if(c >= 'a' && c <= 'z') c = (char)(c - 32);
                    if(letter) c = letter;

                    for(int i = 0; i < m->count; i++)
                        if(m->items[i].label && m->items[i].enabled && ui_mnemonic(m->items[i].label) == c)
                        {
                            command = m->items[i].command;
                            open    = false;
                            break;
                        }
                }
            }
            else if(e.kind == EVENT_MOVE || e.kind == EVENT_PRESS || e.kind == EVENT_DOUBLE || e.kind == EVENT_RELEASE)
            {
                int title = ui_menubar_at(bar, e.x, e.y);
                int item  = ui_menu_item_at(bar, menu, e.x, e.y);

                if(item >= 0 && (!m->items[item].label || !m->items[item].enabled)) item = -1;

                if(e.kind != EVENT_RELEASE && (e.kind == EVENT_PRESS || e.kind == EVENT_DOUBLE)) pressed = true;

                // Touching another title opens its menu, unless menus drop down only when clicked.
                if(title >= 0 && title != menu && (!u->click_menus || e.kind == EVENT_PRESS))
                    next = title;
                else if(e.kind == EVENT_RELEASE && item >= 0 && (pressed || !u->click_menus))
                {
                    command = m->items[item].command;
                    open    = false;
                }
                else if((e.kind == EVENT_PRESS || e.kind == EVENT_DOUBLE) && item < 0 && title < 0)
                    open = false;
                else if(e.kind == EVENT_RELEASE && item < 0 && title < 0 && pressed)
                    open = false;
                else if(item != selected && (e.kind == EVENT_MOVE || item >= 0))
                {
                    selected = item;
                    menu_draw(u, bar, menu, selected);
                    present(u, box);
                }
            }
        }

        if(saved)
        {
            gfx_restore(u->g, box, saved);
            free(saved);
        }

        if(next != menu && open)
        {
            menu     = next;
            selected = by_mouse ? -1 : next_item(&bar->menus[menu], -1, 1);
        }
    }

    ui_menubar_draw(u, bar, -1);
    present(u, screen);
    return command;
}

// ----- Windows

static int title_height(void) { return BOX; }

gfx_rect ui_window_content(const ui_window *w)
{
    int top   = 1 + title_height() + 1 + (w->info ? BOX + 1 : 0);
    int right = w->vbar ? BOX : 0, bottom = w->hbar ? BOX : 0;

    return (gfx_rect){w->r.x + 1, w->r.y + top, w->r.w - 2 - right, w->r.h - top - 1 - bottom};
}

void ui_slider(int track, ui_scroll s, int *start, int *length)
{
    if(s.total <= s.visible || s.total <= 0)
    {
        *start  = 0;
        *length = track;
        return;
    }

    *length = (int)((long long)track * s.visible / s.total);

    if(*length < 8) *length = 8;
    if(*length > track) *length = track;

    int room  = track - *length;
    int first = s.first < 0 ? 0 : s.first > s.total - s.visible ? s.total - s.visible : s.first;

    *start = (int)((long long)room * first / (s.total - s.visible));
}

int ui_slider_first(int track, ui_scroll s, int start)
{
    int length, dummy;

    ui_slider(track, s, &dummy, &length);

    int room = track - length;

    if(room <= 0 || s.total <= s.visible) return 0;

    if(start < 0) start = 0;
    if(start > room) start = room;

    return (int)(((long long)start * (s.total - s.visible) + room / 2) / room);
}

/** The vertical scroll bar's track, between its arrows. */
static gfx_rect vtrack(const ui_window *w)
{
    gfx_rect c = ui_window_content(w);

    return (gfx_rect){c.x + c.w, c.y + BOX, BOX, c.h - 2 * BOX};
}

static gfx_rect htrack(const ui_window *w)
{
    gfx_rect c = ui_window_content(w);

    return (gfx_rect){c.x + BOX, c.y + c.h, c.w - 2 * BOX, BOX};
}

ui_part ui_window_part(const ui_window *w, int x, int y)
{
    if(!gfx_contains(w->r, x, y)) return UI_NOWHERE;

    gfx_rect title = {w->r.x + 1, w->r.y + 1, w->r.w - 2, title_height()};

    if(gfx_contains(title, x, y))
    {
        if(w->close && x < title.x + BOX) return UI_CLOSE;
        if(w->resize && x >= title.x + title.w - BOX) return UI_RESIZE;

        return UI_TITLE;
    }

    gfx_rect c = ui_window_content(w);

    if(w->info && y < c.y) return UI_INFO;

    if(gfx_contains(c, x, y)) return UI_CONTENT;

    if(w->vbar && x >= c.x + c.w && y >= c.y && y < c.y + c.h)
    {
        gfx_rect t = vtrack(w);
        int      start, length;

        if(y < t.y) return UI_UP;
        if(y >= t.y + t.h) return UI_DOWN;

        ui_slider(t.h, w->v, &start, &length);

        if(y < t.y + start) return UI_PAGE_UP;
        if(y >= t.y + start + length) return UI_PAGE_DOWN;

        return UI_VSLIDER;
    }

    if(w->hbar && y >= c.y + c.h && x >= c.x && x < c.x + c.w)
    {
        gfx_rect t = htrack(w);
        int      start, length;

        if(x < t.x) return UI_LEFT;
        if(x >= t.x + t.w) return UI_RIGHT;

        ui_slider(t.w, w->h, &start, &length);

        if(x < t.x + start) return UI_PAGE_LEFT;
        if(x >= t.x + start + length) return UI_PAGE_RIGHT;

        return UI_HSLIDER;
    }

    return UI_NOWHERE;
}

/** A box with a glyph drawn in it: the close and resize boxes, the scroll arrows. */
static void glyph_box(ui *u, gfx_rect r, char glyph)
{
    gfx_surface *g  = u->g;
    int          cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    uint8_t      ink = u->theme.text;

    raised(u, r, false);

    switch(glyph)
    {
        case 'c':  // Close: a small upright bar.
            gfx_fill(g, (gfx_rect){cx - 2, cy - 4, 4, 8}, ink);
            break;
        case 'r':  // Resize: a diamond.
            for(int i = 0; i < 4; i++) gfx_hline(g, cx - i, cy - 3 + i, 2 * i + 1, ink);
            for(int i = 0; i < 3; i++) gfx_hline(g, cx - 2 + i, cy + 1 + i, 5 - 2 * i, ink);
            break;
        case 'u':
            for(int i = 0; i < 4; i++) gfx_hline(g, cx - i, cy - 3 + i, 2 * i + 1, ink);
            gfx_fill(g, (gfx_rect){cx - 1, cy + 1, 3, 3}, ink);
            break;
        case 'd':
            gfx_fill(g, (gfx_rect){cx - 1, cy - 3, 3, 3}, ink);
            for(int i = 0; i < 4; i++) gfx_hline(g, cx - 3 + i, cy + i, 7 - 2 * i, ink);
            break;
        case 'l':
            for(int i = 0; i < 4; i++) gfx_vline(g, cx - 3 + i, cy - i, 2 * i + 1, ink);
            gfx_fill(g, (gfx_rect){cx + 1, cy - 1, 3, 3}, ink);
            break;
        case 'g':
            gfx_fill(g, (gfx_rect){cx - 3, cy - 1, 3, 3}, ink);
            for(int i = 0; i < 4; i++) gfx_vline(g, cx + i, cy - 3 + i, 7 - 2 * i, ink);
            break;
    }
}

static void scroll_bar(ui *u, gfx_rect track, ui_scroll s, bool vertical)
{
    int start, length;

    fill(u, track, &u->theme.track);
    ui_slider(vertical ? track.h : track.w, s, &start, &length);

    gfx_rect slider = vertical ? (gfx_rect){track.x + 2, track.y + start, track.w - 4, length}
                               : (gfx_rect){track.x + start, track.y + 2, length, track.h - 4};

    raised(u, slider, false);
}

void ui_window_draw(ui *u, const ui_window *w)
{
    const ui_theme *t     = &u->theme;
    gfx_rect        title = {w->r.x + 1, w->r.y + 1, w->r.w - 2, title_height()};

    gfx_frame(u->g, w->r, 1, t->text);

    // The title bar: the active window's in its pattern, with its boxes; others' in theirs, dimmed by a white
    // checker over it, and the title dimmed.
    if(w->active)
        fill(u, title, &t->title);
    else
    {
        fill(u, title, &t->inactive);
        gfx_pattern_fill_over(u->g, title, &gfx_half, t->paper);
    }

    gfx_rect space = title;

    if(w->active && w->close)
    {
        glyph_box(u, (gfx_rect){title.x, title.y, BOX, BOX}, 'c');
        gfx_vline(u->g, title.x + BOX, title.y, BOX, t->text);
        space.x += BOX + 1;
        space.w -= BOX + 1;
    }

    if(w->active && w->resize)
    {
        glyph_box(u, (gfx_rect){title.x + title.w - BOX, title.y, BOX, BOX}, 'r');
        gfx_vline(u->g, title.x + title.w - BOX - 1, title.y, BOX, t->text);
        space.w -= BOX + 1;
    }

    if(w->title) boxed_title(u, space, w->title, true, !w->active);

    gfx_hline(u->g, w->r.x, title.y + title.h, w->r.w, t->text);

    gfx_rect c = ui_window_content(w);

    if(w->info)
    {
        gfx_rect info = {w->r.x + 1, title.y + title.h + 1, w->r.w - 2, BOX};

        fill(u, info, &t->info);
        gfx_text(u->g, u->font, info.x + 2, info.y, w->info, strlen(w->info), t->text, -1);
        gfx_hline(u->g, w->r.x, info.y + info.h, w->r.w, t->text);
    }

    if(w->vbar)
    {
        gfx_vline(u->g, c.x + c.w, c.y, c.h, t->text);
        glyph_box(u, (gfx_rect){c.x + c.w, c.y, BOX, BOX}, 'u');
        glyph_box(u, (gfx_rect){c.x + c.w, c.y + c.h - BOX, BOX, BOX}, 'd');
        scroll_bar(u, vtrack(w), w->v, true);
    }

    if(w->hbar)
    {
        gfx_hline(u->g, c.x, c.y + c.h, c.w, t->text);
        glyph_box(u, (gfx_rect){c.x, c.y + c.h, BOX, BOX}, 'l');
        glyph_box(u, (gfx_rect){c.x + c.w - BOX, c.y + c.h, BOX, BOX}, 'g');
        scroll_bar(u, htrack(w), w->h, false);
    }
}

// ----- Text fields

void ui_field_set(ui_field *f, const char *text, int max)
{
    if(max > (int)sizeof(f->text) - 1) max = (int)sizeof(f->text) - 1;

    f->max    = max;
    f->length = 0;

    for(; text[f->length] && f->length < max; f->length++) f->text[f->length] = text[f->length];

    f->text[f->length] = '\0';
    f->cursor          = f->length;
}

bool ui_field_key(ui_field *f, uint16_t key, unsigned shift)
{
    uint8_t c = key & 0xFF;

    if(key == KEY_LEFT)
    {
        if(f->cursor) f->cursor--;
    }
    else if(key == KEY_RIGHT)
    {
        if(f->cursor < f->length) f->cursor++;
    }
    else if(key == KEY_HOME)
        f->cursor = 0;
    else if(key == KEY_END)
        f->cursor = f->length;
    else if((key >> 8) == 0x0E && (shift & INPUT_CTRL))
    {
        // Ctrl+Backspace empties the field.
        f->length = f->cursor = 0;
    }
    else if((key >> 8) == 0x0E)
    {
        if(!f->cursor) return true;

        memmove(f->text + f->cursor - 1, f->text + f->cursor, (size_t)(f->length - f->cursor));
        f->length--;
        f->cursor--;
    }
    else if(key == KEY_DELETE)
    {
        if(f->cursor == f->length) return true;

        memmove(f->text + f->cursor, f->text + f->cursor + 1, (size_t)(f->length - f->cursor - 1));
        f->length--;
    }
    else if(c >= 0x20 && !(shift & INPUT_ALT))
    {
        if(f->length >= f->max) return true;

        memmove(f->text + f->cursor + 1, f->text + f->cursor, (size_t)(f->length - f->cursor));
        f->text[f->cursor++] = (char)c;
        f->length++;
    }
    else
        return false;

    f->text[f->length] = '\0';
    return true;
}

// ----- Dialogs

/** A dialog's layout on the screen. */
typedef struct
{
    gfx_rect outer, title, panel;
    int      buttons_y;
} layout;

static int button_width(const char *label) { return ui_label_width(label) + 24; }

static layout dialog_layout(const ui *u, const ui_dialog *d)
{
    int titled = d->title ? DIALOG_TITLE + 14 : 0;
    int w = d->w + 2 * FRAME, h = FRAME + titled + d->h + 13 + BUTTON_H + FRAME;

    layout l;

    l.outer     = (gfx_rect){(u->g->width - w) / 2, (u->g->height - h) / 2, w, h};
    l.title     = (gfx_rect){l.outer.x + 7, l.outer.y + FRAME, w - 14, DIALOG_TITLE};
    l.panel     = (gfx_rect){l.outer.x + FRAME, l.outer.y + FRAME + titled, d->w, d->h};
    l.buttons_y = l.panel.y + d->h + 13;
    return l;
}

/** Where control @p i is on the screen: buttons along the bottom from the right, the ? one first. */
static gfx_rect control_rect(const ui_dialog *d, const layout *l, int i)
{
    const ui_control *c = &d->controls[i];

    if(c->kind != UI_BUTTON) return (gfx_rect){l->panel.x + c->x, l->panel.y + c->y, c->w, c->h};

    int x = l->panel.x + l->panel.w;

    for(int k = d->count - 1; k >= i; k--)
        if(d->controls[k].kind == UI_BUTTON) x -= button_width(d->controls[k].label) + 10;

    return (gfx_rect){x + 10, l->buttons_y, button_width(c->label), BUTTON_H};
}

/** The ? button, before the others. */
static gfx_rect help_rect(const ui_dialog *d, const layout *l)
{
    int x = l->panel.x + l->panel.w;

    for(int k = 0; k < d->count; k++)
        if(d->controls[k].kind == UI_BUTTON) x -= button_width(d->controls[k].label) + 10;

    return (gfx_rect){x - 34, l->buttons_y, 24, BUTTON_H};
}

static bool focusable(const ui_control *c)
{
    return !(c->flags & UI_DISABLED) && (c->kind == UI_FIELD || c->kind == UI_BUTTON || c->kind == UI_CHECK ||
                                         c->kind == UI_RADIO || c->kind == UI_LIST);
}

static void draw_button(ui *u, gfx_rect r, const char *label, bool default_button, bool pressed)
{
    raised(u, r, true);

    if(default_button) gfx_frame(u->g, (gfx_rect){r.x - 1, r.y - 1, r.w + 2, r.h + 2}, 1, u->theme.text);

    ui_label_draw(u, r.x + (r.w - ui_label_width(label)) / 2, r.y + 1, label, u->theme.text);

    if(pressed) gfx_invert(u->g, (gfx_rect){r.x + 1, r.y + 1, r.w - 2, r.h - 2});
}

/** A dotted frame round what has the focus: the selection frame. */
static void selection_frame(ui *u, gfx_rect r)
{
    for(int x = r.x; x < r.x + r.w; x += 2)
    {
        gfx_pixel(u->g, x, r.y, u->theme.text);
        gfx_pixel(u->g, x, r.y + r.h - 1, u->theme.text);
    }

    for(int y = r.y; y < r.y + r.h; y += 2)
    {
        gfx_pixel(u->g, r.x, y, u->theme.text);
        gfx_pixel(u->g, r.x + r.w - 1, y, u->theme.text);
    }
}

/** Draws an alert's icon, 32 by 32, MAXVIEW's own. */
static void draw_icon(ui *u, int x, int y, int icon)
{
    gfx_surface *g   = u->g;
    uint8_t      ink = u->theme.text;

    if(icon == UI_ICON_NOTE)
    {
        // A triangle with an exclamation mark.
        for(int i = 0; i < 28; i++) gfx_hline(g, x + 16 - i / 2, y + 2 + i, i + 1, i < 3 || i > 25 ? ink : GFX_YELLOW);
        gfx_vline(g, x + 2, y + 29, 1, ink);
        gfx_fill(g, (gfx_rect){x + 14, y + 10, 4, 11}, ink);
        gfx_fill(g, (gfx_rect){x + 14, y + 23, 4, 4}, ink);
        return;
    }

    if(icon == UI_ICON_READ)
    {
        // A large red question mark, the font's doubled each way.
        const uint8_t *glyph = u->font->glyphs + '?' * u->font->height;

        for(int row = 0; row < u->font->height; row++)
            for(int col = 0; col < 8; col++)
                if(glyph[row] & (0x80 >> col))
                    gfx_fill(g, (gfx_rect){x + 8 + col * 2, y + row * 2, 2, 2}, GFX_LIGHT_RED);
        return;
    }

    // Stop: a red octagon with a white bar.
    for(int i = 0; i < 32; i++)
    {
        int cut = i < 9 ? 9 - i : i > 22 ? i - 22 : 0;

        gfx_hline(g, x + cut, y + i, 32 - 2 * cut, GFX_LIGHT_RED);
    }

    gfx_fill(g, (gfx_rect){x + 6, y + 13, 20, 6}, GFX_WHITE);
}

/** A list box with a label as the window it is drawn as, at @p r. */
static ui_window list_window(const ui_control *c, gfx_rect r)
{
    ui_window w = {
        .r = r, .title = c->label, .info = c->paint ? NULL : "", .active = true, .close = true, .vbar = true};

    if(c->paint && c->value >= 0 && c->value < c->count) w.title = c->lines[c->value];

    w.v = (ui_scroll){c->count, c->paint ? 1 : ui_window_content(&w).h / UI_LINE, c->top};
    return w;
}

static int list_rows(const ui_control *c)
{
    if(c->paint) return 1;

    if(c->label)
    {
        ui_window w = list_window(c, (gfx_rect){0, 0, c->w, c->h});
        return ui_window_content(&w).h / UI_LINE;
    }

    return (c->h - 2) / UI_LINE;
}

static void draw_control(ui *u, const ui_dialog *d, const layout *l, int i, bool focused)
{
    const ui_control *c = &d->controls[i];
    gfx_rect          r = control_rect(d, l, i);
    const ui_theme   *t = &u->theme;

    switch(c->kind)
    {
        case UI_TEXT:
            ui_label_draw(u, r.x, r.y, c->label, t->text);
            break;
        case UI_GROUP:
        {
            gfx_frame(u->g, (gfx_rect){r.x, r.y + UI_LINE / 2, r.w, r.h - UI_LINE / 2}, 1, t->text);

            int w = ui_label_width(c->label);

            gfx_fill(u->g, (gfx_rect){r.x + 12, r.y, w + 8, UI_LINE}, t->paper);
            ui_label_draw(u, r.x + 16, r.y, c->label, t->text);
            break;
        }
        case UI_ICON:
            draw_icon(u, r.x, r.y, c->value);
            break;
        case UI_PANEL:
            fill(u, r, &t->desktop);
            gfx_frame(u->g, r, 1, t->text);
            break;
        case UI_BUTTON:
            draw_button(u, r, c->label, c->flags & UI_DEFAULT, false);

            // A button that cannot be chosen has its label dimmed.
            if(c->flags & UI_DISABLED)
                dim(u, (gfx_rect){r.x + 2, r.y + 2, r.w - 4, r.h - 4}, t->text, t->face.background);
            break;
        case UI_CHECK:
        case UI_RADIO:
        {
            gfx_fill(u->g, (gfx_rect){r.x, r.y, 16, 16}, t->paper);

            if(c->kind == UI_CHECK)
            {
                gfx_frame(u->g, (gfx_rect){r.x + 1, r.y + 1, 14, 14}, 1, t->text);

                // A cross when it is on.
                if(c->value)
                    for(int k = 0; k < 12; k++)
                    {
                        gfx_pixel(u->g, r.x + 2 + k, r.y + 2 + k, t->text);
                        gfx_pixel(u->g, r.x + 13 - k, r.y + 2 + k, t->text);
                    }
            }
            else
            {
                gfx_circle(u->g, r.x + 7, r.y + 8, 6, t->text);

                if(c->value) gfx_disc(u->g, r.x + 7, r.y + 8, 3, t->text);
            }

            gfx_rect label = {r.x + 20, r.y, ui_label_width(c->label) + 4, UI_LINE};

            gfx_fill(u->g, label, t->paper);
            ui_label_draw(u, label.x + 2, r.y, c->label, t->text);

            if(focused) selection_frame(u, label);
            if(c->flags & UI_DISABLED) dim(u, (gfx_rect){r.x, r.y, r.w, UI_LINE}, t->text, t->paper);
            break;
        }
        case UI_LIST:
        {
            // Its lines in a frame, the chosen one inverted, and a scroll bar on its right; or in a window.
            int      rows = list_rows(c);
            gfx_rect text = {r.x + 1, r.y + 1, r.w - BOX - 1, r.h - 2};

            if(c->label)
            {
                ui_window w = list_window(c, r);

                text = ui_window_content(&w);
                gfx_fill(u->g, text, t->paper);
                ui_window_draw(u, &w);

                if(c->paint)
                {
                    gfx_clip(u->g, text);
                    c->paint(u, text, c->value);
                    gfx_unclip(u->g);

                    if(focused) selection_frame(u, (gfx_rect){r.x - 2, r.y - 2, r.w + 4, r.h + 4});
                    break;
                }
            }
            else
            {
                gfx_fill(u->g, r, t->paper);
                gfx_frame(u->g, r, 1, t->text);
            }

            gfx_clip(u->g, text);

            for(int k = c->top; k < c->count && k < c->top + rows; k++)
            {
                int y = text.y + (k - c->top) * UI_LINE;

                gfx_text(u->g, u->font, text.x + 2, y, c->lines[k], strlen(c->lines[k]), t->text, -1);

                if(k == c->value) gfx_invert(u->g, (gfx_rect){text.x, y, text.w, UI_LINE});
            }

            gfx_unclip(u->g);

            if(!c->label)
            {
                gfx_rect bar = {r.x + r.w - BOX, r.y, BOX, r.h};

                gfx_vline(u->g, bar.x, r.y, r.h, t->text);
                glyph_box(u, (gfx_rect){bar.x, bar.y, BOX, BOX}, 'u');
                glyph_box(u, (gfx_rect){bar.x, bar.y + bar.h - BOX, BOX, BOX}, 'd');
                scroll_bar(u, (gfx_rect){bar.x, bar.y + BOX, BOX, bar.h - 2 * BOX}, (ui_scroll){c->count, rows, c->top},
                           true);
            }

            if(focused) selection_frame(u, (gfx_rect){r.x - 2, r.y - 2, r.w + 4, r.h + 4});
            break;
        }
        case UI_FIELD:
        {
            // The label, then the text in a frame, with the text cursor when it has the focus.
            int x = ui_label_draw(u, r.x, r.y + 2, c->label, t->text) + 8;

            gfx_rect box = {x, r.y, c->field->max * 8 + 6, UI_LINE + 4};

            gfx_fill(u->g, box, t->paper);
            gfx_frame(u->g, box, 1, t->text);
            gfx_text(u->g, u->font, x + 3, r.y + 2, c->field->text, (size_t)c->field->length, t->text, -1);

            if(focused)
            {
                gfx_vline(u->g, x + 3 + c->field->cursor * 8, r.y + 2, UI_LINE, t->text);
                selection_frame(u, (gfx_rect){r.x - 2, r.y - 2, box.x + box.w - r.x + 4, box.h + 4});
            }
            break;
        }
    }

    if(c->kind == UI_BUTTON && focused) selection_frame(u, (gfx_rect){r.x + 3, r.y + 3, r.w - 6, r.h - 6});
}

static void draw_dialog(ui *u, const ui_dialog *d, const layout *l, int focus)
{
    const ui_theme *t = &u->theme;
    gfx_rect        o = l->outer;

    // The raised frame, three pixels light and dark.
    gfx_frame(u->g, o, 1, t->text);
    fill(u, (gfx_rect){o.x + 1, o.y + 1, o.w - 2, o.h - 2}, &t->face);
    gfx_fill(u->g, (gfx_rect){o.x + 1, o.y + 1, o.w - 2, 3}, t->highlight);
    gfx_fill(u->g, (gfx_rect){o.x + 1, o.y + 1, 3, o.h - 2}, t->highlight);
    gfx_fill(u->g, (gfx_rect){o.x + 4, o.y + o.h - 4, o.w - 5, 3}, t->shadow);
    gfx_fill(u->g, (gfx_rect){o.x + o.w - 4, o.y + 4, 3, o.h - 5}, t->shadow);

    if(d->title)
    {
        fill(u, l->title, &t->dialog_title);
        gfx_frame(u->g, l->title, 1, t->text);
        boxed_title(u, (gfx_rect){l->title.x + 1, l->title.y + 1, l->title.w - 2, l->title.h - 2}, d->title, true,
                    false);
    }

    gfx_rect p = l->panel;

    gfx_fill(u->g, p, t->paper);
    gfx_frame(u->g, (gfx_rect){p.x - 1, p.y - 1, p.w + 2, p.h + 2}, 1, t->text);

    for(int i = 0; i < d->count; i++) draw_control(u, d, l, i, i == focus);

    if(d->help) draw_button(u, help_rect(d, l), "?", false, false);
}

/** The control with underlined letter @p letter, or -1. */
static int find_mnemonic(const ui_dialog *d, char letter)
{
    for(int i = 0; i < d->count; i++)
        if(focusable(&d->controls[i]) && d->controls[i].label && ui_mnemonic(d->controls[i].label) == letter) return i;

    return -1;
}

static int next_focus(const ui_dialog *d, int from, int step)
{
    for(int k = 1; k <= d->count; k++)
    {
        int at = ((from + step * k) % d->count + d->count) % d->count;

        if(focusable(&d->controls[at])) return at;
    }

    return from;
}

/** Acts on control @p i as Space or a click does: a check box toggles, a radio button is chosen. */
static void activate(ui_dialog *d, int i)
{
    ui_control *c = &d->controls[i];

    if(c->kind == UI_CHECK) c->value = !c->value;

    if(c->kind == UI_RADIO)
        for(int k = 0; k < d->count; k++)
            if(d->controls[k].kind == UI_RADIO && d->controls[k].group == c->group) d->controls[k].value = k == i;
}

/** Shows the dialog's help as an alert. */
static void show_help(ui *u, const ui_dialog *d) { ui_alert(u, UI_ICON_READ, d->help, "&OK", 0); }

/** Holds a button down while the mouse button is: true when it is let go over it. */
static bool track_button(ui *u, gfx_rect r, const char *label, bool default_button)
{
    bool inside = true;

    draw_button(u, r, label, default_button, true);
    present(u, r);

    for(;;)
    {
        event e;

        input_next(&e, 1000);

        if(e.kind == EVENT_RELEASE) return gfx_contains(r, e.x, e.y);

        if(e.kind == EVENT_MOVE && gfx_contains(r, e.x, e.y) != inside)
        {
            inside = !inside;
            draw_button(u, r, label, default_button, inside);
            present(u, r);
        }
    }
}

/** The rows a list box shows. */
/** Keeps a list box's chosen line in view. */
static void list_show(ui_control *c)
{
    int rows = list_rows(c);

    if(c->value >= 0 && c->value < c->top) c->top = c->value;
    if(c->value >= c->top + rows) c->top = c->value - rows + 1;
    if(c->top > c->count - rows) c->top = c->count - rows;
    if(c->top < 0) c->top = 0;
}

/** The arrows, the page keys, Home and End in a list box. */
static bool list_key(ui_control *c, uint16_t key)
{
    int rows = list_rows(c), to = c->value;

    if(key == KEY_UP)
        to--;
    else if(key == KEY_DOWN)
        to++;
    else if(key == 0x4900)
        to -= rows;
    else if(key == 0x5100)
        to += rows;
    else if(key == KEY_HOME)
        to = 0;
    else if(key == KEY_END)
        to = c->count - 1;
    else
        return false;

    if(to >= c->count) to = c->count - 1;
    if(to < 0) to = c->count ? 0 : -1;

    c->value = to;
    list_show(c);
    return true;
}

/** A press in a list box: a line chosen, or its scroll bar used. True when a line was chosen. */
static bool list_press(ui_control *c, gfx_rect r, int x, int y)
{
    int rows = list_rows(c);

    if(c->label)
    {
        ui_window w = list_window(c, r);
        gfx_rect  t = ui_window_content(&w);

        switch(ui_window_part(&w, x, y))
        {
            case UI_UP:
                c->top--;
                break;
            case UI_DOWN:
                c->top++;
                break;
            case UI_PAGE_UP:
                c->top -= rows;
                break;
            case UI_PAGE_DOWN:
                c->top += rows;
                break;
            case UI_CONTENT:
            {
                if(c->paint) return false;

                int line = c->top + (y - t.y) / UI_LINE;

                if(line < 0 || line >= c->count) return false;

                c->value = line;
                return true;
            }
            default:
                break;
        }

        if(c->top > c->count - rows) c->top = c->count - rows;
        if(c->top < 0) c->top = 0;

        // A list of pages shows the one chosen.
        if(c->paint && c->value != c->top)
        {
            c->value = c->top;
            return true;
        }

        return false;
    }

    if(x >= r.x + r.w - BOX)
    {
        if(y < r.y + BOX)
            c->top--;
        else if(y >= r.y + r.h - BOX)
            c->top++;
        else
        {
            int start, length;

            ui_slider(r.h - 2 * BOX, (ui_scroll){c->count, rows, c->top}, &start, &length);
            c->top += y < r.y + BOX + start ? -rows : rows;
        }

        if(c->top > c->count - rows) c->top = c->count - rows;
        if(c->top < 0) c->top = 0;
        return false;
    }

    int line = c->top + (y - r.y - 1) / UI_LINE;

    if(line < 0 || line >= c->count) return false;

    c->value = line;
    return true;
}

int ui_dialog_run(ui *u, ui_dialog *d)
{
    layout   l     = dialog_layout(u, d);
    gfx_rect saved = {l.outer.x, l.outer.y, l.outer.w, l.outer.h};
    uint8_t *under = malloc(gfx_save_size(saved));
    int      focus = -1, result = -2;

    if(under) gfx_save(u->g, saved, under);

    // The first text field has the focus, else the first control that can.
    for(int i = 0; i < d->count && focus < 0; i++)
        if(d->controls[i].kind == UI_FIELD && focusable(&d->controls[i])) focus = i;

    if(focus < 0) focus = next_focus(d, -1, 1);

    while(result == -2)
    {
        draw_dialog(u, d, &l, focus);
        present(u, saved);

        event e;

        input_next(&e, 1000);

        if(e.kind == EVENT_KEY)
        {
            ui_control *c      = focus >= 0 ? &d->controls[focus] : NULL;
            char        letter = ui_alt_letter(e.key, e.shift);
            int         before = c ? c->value : 0;

            if(e.key == KEY_F1 && d->help)
                show_help(u, d);
            else if(c && c->kind == UI_LIST && list_key(c, e.key))
            {
                if(d->changed && c->value != before) d->changed(u, d, focus);
            }
            else if(e.key == KEY_TAB && !(e.shift & INPUT_SHIFT))
                focus = next_focus(d, focus, 1);
            else if(e.key == KEY_SHIFT_TAB || (e.key == KEY_TAB && (e.shift & INPUT_SHIFT)) || e.key == KEY_UP)
                focus = next_focus(d, focus, -1);
            else if(e.key == KEY_DOWN)
                focus = next_focus(d, focus, 1);
            else if(e.key == KEY_ENTER || e.key == KEY_PAD_ENTER)
            {
                // The default button, else the one that has the focus.
                for(int i = 0; i < d->count && result == -2; i++)
                    if(d->controls[i].kind == UI_BUTTON && (d->controls[i].flags & UI_DEFAULT)) result = i;

                if(result == -2 && c && c->kind == UI_BUTTON) result = focus;
            }
            else if(e.key == KEY_ESC)
            {
                result = -1;

                for(int i = 0; i < d->count; i++)
                    if(d->controls[i].kind == UI_BUTTON && ui_mnemonic(d->controls[i].label) == 'C') result = i;
            }
            else if(letter && find_mnemonic(d, letter) >= 0)
            {
                int i = find_mnemonic(d, letter);

                focus = i;

                if(d->controls[i].kind == UI_BUTTON)
                    result = i;
                else
                    activate(d, i);
            }
            else if(c && c->kind == UI_FIELD && ui_field_key(c->field, e.key, e.shift)) {}
            else if(e.key == KEY_LEFT)
                focus = next_focus(d, focus, -1);
            else if(e.key == KEY_RIGHT)
                focus = next_focus(d, focus, 1);
            else if(e.key == KEY_SPACE && c)
            {
                if(c->kind == UI_BUTTON)
                    result = focus;
                else
                    activate(d, focus);
            }
        }
        else if(e.kind == EVENT_PRESS || e.kind == EVENT_DOUBLE)
        {
            if(d->help && gfx_contains(help_rect(d, &l), e.x, e.y))
            {
                if(track_button(u, help_rect(d, &l), "?", false)) show_help(u, d);
                continue;
            }

            for(int i = 0; i < d->count; i++)
            {
                ui_control *c = &d->controls[i];
                gfx_rect    r = control_rect(d, &l, i);

                if(c->kind == UI_FIELD)
                    r.w = ui_label_width(c->label) + 8 + c->field->max * 8 + 6;
                else if(c->kind == UI_CHECK || c->kind == UI_RADIO)
                    r.w = 20 + ui_label_width(c->label) + 4;

                if(!focusable(c) || !gfx_contains(r, e.x, e.y)) continue;

                focus = i;

                if(c->kind == UI_BUTTON)
                {
                    if(track_button(u, r, c->label, c->flags & UI_DEFAULT)) result = i;
                }
                else if(c->kind == UI_LIST)
                {
                    int before = c->value;

                    if(list_press(c, r, e.x, e.y))
                    {
                        if(d->changed && c->value != before) d->changed(u, d, i);

                        if(e.kind == EVENT_DOUBLE)
                            for(int k = 0; k < d->count; k++)
                                if(d->controls[k].kind == UI_BUTTON && (d->controls[k].flags & UI_DEFAULT)) result = k;
                    }
                }
                else if(c->kind == UI_FIELD)
                {
                    int x = r.x + ui_label_width(c->label) + 8 + 3, at = (e.x - x + 4) / 8;

                    c->field->cursor = at < 0 ? 0 : at > c->field->length ? c->field->length : at;
                }
                else
                    activate(d, i);

                break;
            }
        }
    }

    if(under)
    {
        gfx_restore(u->g, saved, under);
        free(under);
    }

    present(u, saved);
    return result;
}

int ui_alert(ui *u, int icon, const char *text, const char *buttons, int default_button)
{
    enum
    {
        MAX_LINES   = 12,
        MAX_BUTTONS = 4
    };

    ui_control controls[1 + MAX_LINES + MAX_BUTTONS];
    char       lines[MAX_LINES][80], names[MAX_BUTTONS][24];
    int        count = 0, n_lines = 0, width = 0, first_button;

    controls[count++] = (ui_control){.kind = UI_ICON, .x = 12, .y = 12, .w = 32, .h = 32, .value = icon};

    for(const char *p = text; *p && n_lines < MAX_LINES;)
    {
        const char *end = strchr(p, '\n');
        size_t      len = end ? (size_t)(end - p) : strlen(p);

        if(len > 79) len = 79;

        memcpy(lines[n_lines], p, len);
        lines[n_lines][len] = '\0';

        if((int)len * 8 > width) width = (int)len * 8;

        // A label's & would underline: alerts show text as it is, with && for one.
        controls[count++] = (ui_control){.kind  = UI_TEXT,
                                         .x     = 60,
                                         .y     = 12 + n_lines * UI_LINE,
                                         .w     = (int)len * 8,
                                         .h     = UI_LINE,
                                         .label = lines[n_lines]};
        n_lines++;
        p = end ? end + 1 : p + len;
    }

    first_button = count;

    for(const char *p = buttons; *p && count - first_button < MAX_BUTTONS;)
    {
        const char *end = strchr(p, '|');
        size_t      len = end ? (size_t)(end - p) : strlen(p);
        int         k   = count - first_button;

        if(len > 23) len = 23;

        memcpy(names[k], p, len);
        names[k][len] = '\0';
        controls[count++] =
            (ui_control){.kind = UI_BUTTON, .label = names[k], .flags = k == default_button ? UI_DEFAULT : 0};
        p = end ? end + 1 : p + len;
    }

    int h = 12 + (n_lines * UI_LINE > 32 ? n_lines * UI_LINE : 32) + 12;

    ui_dialog d = {NULL, 60 + width + 16, h, controls, count, NULL};
    int       r = ui_dialog_run(u, &d);

    return r < 0 ? -1 : r - first_button;
}