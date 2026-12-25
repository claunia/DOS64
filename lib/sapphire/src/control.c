// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file control.c
 * @brief Sapphire's controls: trees of objects, menus, dialogs, alerts.
 *
 * Grown from MAXVIEW's ui.c (D402). The components live in SAPPHIRE.EXE, the host. The menu bar, pull-down menus,
 * dialog engine and alerts of MAXVIEW's ui.c move here under Sapphire's names, so that every Sapphire program
 * shares them rather than carrying its own.
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "sap_control.h"

#define SAP_MENU_HEIGHT 18  ///< The menu bar's height.
#define SAP_LINE        16  ///< A line of text in the 8x16 font.
#define SAP_BOX         17  ///< Close, resize and scroll arrow boxes, and scroll bars' width.

// Keys, as BIOS gives them.
#define SAP_KEY_ENTER     0x1C0D
#define SAP_KEY_PAD_ENTER 0xE00D
#define SAP_KEY_ESC       0x011B
#define SAP_KEY_UP        0x4800
#define SAP_KEY_DOWN      0x5000
#define SAP_KEY_LEFT      0x4B00
#define SAP_KEY_RIGHT     0x4D00

struct sap_object
{
    int unused;
};

struct sap_tree
{
    int unused;
};

sap_theme sap_theme_default(void)
{
    sap_theme t = {0};

    t.text      = SAP_BLACK;
    t.paper     = SAP_WHITE;
    t.mnemonic  = SAP_BLACK;
    t.highlight = SAP_WHITE;
    t.shadow    = SAP_DARK_GRAY;

    t.desktop_pattern = sap_half;
    t.desktop_fg      = SAP_BLUE;
    t.desktop_bg      = SAP_BLACK;

    t.face_pattern = sap_solid;
    t.face_fg      = SAP_LIGHT_GRAY;
    t.face_bg      = SAP_LIGHT_GRAY;

    t.title_pattern = sap_solid;
    t.title_fg      = SAP_WHITE;
    t.title_bg      = SAP_BLUE;

    t.inactive_pattern = sap_half;
    t.inactive_fg      = SAP_LIGHT_GRAY;
    t.inactive_bg      = SAP_WHITE;

    t.info_pattern = sap_solid;
    t.info_fg      = SAP_BLACK;
    t.info_bg      = SAP_LIGHT_GRAY;

    t.track_pattern = sap_half;
    t.track_fg      = SAP_DARK_GRAY;
    t.track_bg      = SAP_LIGHT_GRAY;

    return t;
}

size_t sap_label(const char *label, char *out, size_t size, int *underline)
{
    size_t n = 0;

    if(underline) *underline = -1;

    for(const char *p = label; *p && n + 1 < size; p++)
    {
        if(*p == '&' && p[1] && p[1] != '&')
        {
            if(underline) *underline = (int)n;
            continue;
        }

        if(*p == '&') p++;

        out[n++] = *p;
    }

    out[n] = '\0';
    return n;
}

char sap_mnemonic(const char *label)
{
    char text[128];
    int  underline;

    sap_label(label, text, sizeof(text), &underline);

    if(underline < 0) return 0;

    char c = text[underline];

    return c >= 'a' && c <= 'z' ? (char)(c - 32) : c;
}

int sap_label_width(const char *label)
{
    char text[128];
    int  underline;

    return (int)sap_label(label, text, sizeof(text), &underline) * 8;
}

void sap_field_set(sap_field *f, const char *text, int max)
{
    f->max = max > 79 ? 79 : max;
    strncpy(f->text, text, (size_t)f->max);
    f->text[f->max] = 0;
    f->length = (int)strlen(f->text);
    f->cursor = f->length;
}

bool sap_field_key(sap_field *f, uint16_t key, unsigned shift)
{
    (void)shift;

    if(key >= 32 && key < 127 && f->length < f->max)
    {
        f->text[f->cursor] = (char)key;
        f->cursor++;
        f->length++;
        f->text[f->length] = 0;
        return true;
    }

    return false;
}

/* ----- Menu geometry (moved from MAXVIEW's ui.c). */

/** The widest of a menu's labels. */
static int menu_width(const sap_menu *m)
{
    int w = 0;

    for(int i = 0; i < m->count; i++)
        if(m->items[i].label && sap_label_width(m->items[i].label) > w) w = sap_label_width(m->items[i].label);

    return w;
}

sap_rect sap_menubar_title(const sap_menubar *bar, int menu, int width)
{
    int x = 8;

    if(menu >= bar->right)
    {
        x = width - 8;

        for(int i = bar->count - 1; i >= menu; i--) x -= sap_label_width(bar->menus[i].title) + (i > menu ? 16 : 0);

        return (sap_rect){x - 4, 0, sap_label_width(bar->menus[menu].title) + 8, SAP_MENU_HEIGHT - 1};
    }

    for(int i = 0; i < menu; i++) x += sap_label_width(bar->menus[i].title) + 16;

    return (sap_rect){x - 4, 0, sap_label_width(bar->menus[menu].title) + 8, SAP_MENU_HEIGHT - 1};
}

sap_rect sap_menu_box(const sap_menubar *bar, int menu, int width)
{
    sap_rect title = sap_menubar_title(bar, menu, width);
    int      w = menu_width(&bar->menus[menu]) + 24, h = bar->menus[menu].count * SAP_LINE + 4;
    int      x = title.x;

    if(x + w > width) x = width - w;

    return (sap_rect){x, SAP_MENU_HEIGHT - 1, w, h};
}

sap_rect sap_menu_item_rect(const sap_menubar *bar, int menu, int item, int width)
{
    sap_rect box = sap_menu_box(bar, menu, width);

    return (sap_rect){box.x + 1, box.y + 2 + item * SAP_LINE, box.w - 2, SAP_LINE};
}

int sap_menubar_at(const sap_menubar *bar, int x, int y, int width)
{
    for(int i = 0; i < bar->count; i++)
        if(sap_rect_contains(sap_menubar_title(bar, i, width), x, y)) return i;

    return -1;
}

int sap_menu_item_at(const sap_menubar *bar, int menu, int x, int y, int width)
{
    for(int i = 0; i < bar->menus[menu].count; i++)
        if(sap_rect_contains(sap_menu_item_rect(bar, menu, i, width), x, y)) return i;

    return -1;
}

int sap_menubar_find(const sap_menubar *bar, char letter)
{
    for(int i = 0; i < bar->count; i++)
        if(sap_mnemonic(bar->menus[i].title) == letter) return i;

    return -1;
}

/* ----- Menu drawing (moved from MAXVIEW's ui.c). */

/** Draws @p label with its underlined letter marked; returns the x after it. */
static int label_draw(sap_surface *s, const sap_bitmap_font *font, const sap_theme *theme, int x, int y,
                      const char *label, sap_colour colour)
{
    char   text[128];
    int    underline;
    size_t n = sap_label(label, text, sizeof(text), &underline);

    sap_draw_text(s, font, x, y, text, n, colour, (sap_colour){0, 0, 0, 0});

    if(underline >= 0) sap_draw_fill(s, (sap_rect){x + underline * 8, y + 14, 8, 2}, theme->mnemonic);

    return x + (int)n * 8;
}

/** Greys out what was drawn in @p r in colour @p ink: every other pixel becomes @p paper. */
static void dim(sap_surface *s, sap_rect r, sap_colour ink, sap_colour paper)
{
    sap_rect c = sap_rect_intersect(r, s->clip);

    for(int y = c.y; y < c.y + c.h; y++)
        for(int x = c.x; x < c.x + c.w; x++)
        {
            /* Read the pixel, and if it is the ink and on an even cell, write the paper. */
            uint8_t *p = (uint8_t *)s->pixels + (size_t)y * s->pitch + x * (s->format == SAP_PIXEL_RGBA ? 4 : 1);
            sap_colour cur;

            if(s->format == SAP_PIXEL_RGBA)
                cur = (sap_colour){p[0], p[1], p[2], p[3]};
            else if(s->palette)
                cur = s->palette[*p];
            else
                continue;

            if(cur.r == ink.r && cur.g == ink.g && cur.b == ink.b && ((x + y) & 1))
            {
                if(s->format == SAP_PIXEL_RGBA)
                {
                    p[0] = paper.r; p[1] = paper.g; p[2] = paper.b; p[3] = paper.a;
                }
                else if(s->palette)
                {
                    /* Find the palette index nearest the paper colour. */
                    int best = 0, best_dist = 0x7FFFFFFF;

                    for(int i = 0; i < 256; i++)
                    {
                        int dr = (int)paper.r - (int)s->palette[i].r;
                        int dg = (int)paper.g - (int)s->palette[i].g;
                        int db = (int)paper.b - (int)s->palette[i].b;
                        int dist = dr * dr + dg * dg + db * db;

                        if(dist < best_dist) { best_dist = dist; best = i; }
                    }

                    *p = (uint8_t)best;
                }
            }
        }
}

/** Draws the menu bar; @p open is the menu shown open, or -1. */
void sap_menubar_draw(sap_surface *s, const sap_bitmap_font *font, const sap_theme *theme, const sap_menubar *bar,
                      int width, int open)
{
    sap_draw_fill(s, (sap_rect){0, 0, width, SAP_MENU_HEIGHT - 1}, theme->paper);
    sap_draw_hline(s, 0, SAP_MENU_HEIGHT - 1, width, theme->text);

    for(int i = 0; i < bar->count; i++)
    {
        sap_rect r = sap_menubar_title(bar, i, width);

        label_draw(s, font, theme, r.x + 4, 0, bar->menus[i].title, theme->text);

        if(i == open) sap_draw_invert(s, r);
    }
}

/** Draws an open menu with @p selected highlighted. */
static void menu_draw(sap_surface *s, const sap_bitmap_font *font, const sap_theme *theme, const sap_menubar *bar,
                      int menu, int width, int selected)
{
    const sap_menu *m   = &bar->menus[menu];
    sap_rect       box = sap_menu_box(bar, menu, width);

    sap_draw_fill(s, box, theme->paper);
    sap_draw_frame(s, box, 1, theme->text);

    for(int i = 0; i < m->count; i++)
    {
        sap_rect r = sap_menu_item_rect(bar, menu, i, width);

        if(!m->items[i].label)
        {
            sap_draw_dotted_hline(s, r.x, r.y + SAP_LINE / 2, r.w, theme->text);
            continue;
        }

        label_draw(s, font, theme, r.x + 11, r.y, m->items[i].label, theme->text);

        if(!m->items[i].enabled)
            dim(s, r, theme->text, theme->paper);
        else if(i == selected)
            sap_draw_invert(s, r);
    }
}

/** The next item of an open menu from @p from in direction @p step that can be chosen, or @p from. */
static int next_item(const sap_menu *m, int from, int step)
{
    for(int i = 1; i <= m->count; i++)
    {
        int at = ((from + step * i) % m->count + m->count) % m->count;

        if(m->items[at].label && m->items[at].enabled) return at;
    }

    return from;
}

/* ----- Alt+letter (moved from MAXVIEW's ui.c). */

/// Scan codes of the letters, which Alt with a letter gives with no character.
static const char alt_letters[] = "QWERTYUIOP\0\0\0\0ASDFGHJKL\0\0\0\0\0ZXCVBNM";

char sap_alt_letter(uint16_t key, unsigned shift)
{
    uint8_t scan = key >> 8;

    if((key & 0xFF) && !(shift & SAP_MOD_ALT)) return 0;

    if(scan >= 0x10 && scan < 0x10 + sizeof(alt_letters) - 1) return alt_letters[scan - 0x10];

    return 0;
}

/* ----- The menu run loop (moved from MAXVIEW's ui.c ui_menu_run). */

/**
 * Runs a menu on the host's own event queue: draws the bar and the open menu, reads events until a command is
 * chosen or the menu is left, and returns the command (0 for none). @p queue is the host's event queue, @p screen
 * the surface to draw on, @p present called after drawing to show it.
 */
int sap_menu_run_host(sap_surface *screen, const sap_bitmap_font *font, const sap_theme *theme,
                      const sap_menubar *bar, int width, int height, int menu, bool by_mouse, bool click_menus,
                      sap_event_queue *queue, void (*present)(sap_rect))
{
    sap_rect screen_r = {0, 0, width, height};
    int      selected = by_mouse ? -1 : next_item(&bar->menus[menu], -1, 1);
    int      command  = 0;
    sap_rect box      = {0};
    bool     pressed  = false;

    /* What was under the menu, to put back. */
    size_t  save_bytes = (size_t)(screen->pitch * box.h);
    uint8_t *saved     = NULL;

    for(bool open = true; open;)
    {
        box = sap_menu_box(bar, menu, width);

        save_bytes = (size_t)(screen->pitch * box.h);
        saved = malloc(save_bytes);

        if(saved) sap_draw_save(screen, box, saved, screen->format == SAP_PIXEL_RGBA ? 4 : 1);

        sap_menubar_draw(screen, font, theme, bar, width, menu);
        menu_draw(screen, font, theme, bar, menu, width, selected);
        present(screen_r);

        int next = menu;

        while(next == menu && open)
        {
            sap_event e;

            sap_event_queue_next(queue, &e);

            if(e.kind == SAP_EVENT_NONE)
            {
                /* Let the host backend feed the queue; the caller polls hardware between calls. */
                break;
            }

            const sap_menu *m = &bar->menus[menu];

            if(e.kind == SAP_EVENT_KEY)
            {
                char letter = sap_alt_letter(e.key, e.modifiers);

                if(e.key == SAP_KEY_ESC)
                    open = false;
                else if(e.key == SAP_KEY_LEFT)
                    next = (menu + bar->count - 1) % bar->count;
                else if(e.key == SAP_KEY_RIGHT)
                    next = (menu + 1) % bar->count;
                else if(e.key == SAP_KEY_UP || e.key == SAP_KEY_DOWN)
                    selected = next_item(m, selected < 0 ? (e.key == SAP_KEY_UP ? 0 : -1) : selected,
                                         e.key == SAP_KEY_UP ? -1 : 1);
                else if((e.key == SAP_KEY_ENTER || e.key == SAP_KEY_PAD_ENTER) && selected >= 0)
                {
                    command = m->items[selected].command;
                    open    = false;
                }
                else if(letter && sap_menubar_find(bar, letter) >= 0)
                    next = sap_menubar_find(bar, letter);
                else
                {
                    char c = (char)(e.key & 0xFF);

                    if(c >= 'a' && c <= 'z') c = (char)(c - 32);
                    if(letter) c = letter;

                    for(int i = 0; i < m->count; i++)
                        if(m->items[i].label && m->items[i].enabled && sap_mnemonic(m->items[i].label) == c)
                        {
                            command = m->items[i].command;
                            open    = false;
                            break;
                        }
                }
            }
            else if(e.kind == SAP_EVENT_MOUSE)
            {
                int title = sap_menubar_at(bar, e.x, e.y, width);
                int item  = sap_menu_item_at(bar, menu, e.x, e.y, width);

                if(item >= 0 && (!m->items[item].label || !m->items[item].enabled)) item = -1;

                bool is_press = (e.buttons & SAP_MOUSE_LEFT) && !(e.kind == SAP_EVENT_MOUSE && false);

                /* Detect press/release from button state. */
                static bool was_down = false;
                bool        now_down = (e.buttons & SAP_MOUSE_LEFT) != 0;
                bool        is_release = was_down && !now_down;
                bool        is_press_ev = !was_down && now_down;
                was_down = now_down;

                if(is_press_ev) pressed = true;

                if(title >= 0 && title != menu && (!click_menus || is_press_ev))
                    next = title;
                else if(is_release && item >= 0 && (pressed || !click_menus))
                {
                    command = m->items[item].command;
                    open    = false;
                }
                else if(is_press_ev && item < 0 && title < 0)
                    open = false;
                else if(is_release && item < 0 && title < 0 && pressed)
                    open = false;
                else if(item != selected)
                {
                    selected = item;
                    menu_draw(screen, font, theme, bar, menu, width, selected);
                    present(box);
                }
            }
        }

        if(saved)
        {
            sap_draw_restore(screen, box, saved, screen->format == SAP_PIXEL_RGBA ? 4 : 1);
            free(saved);
            saved = NULL;
        }

        if(next != menu && open)
        {
            menu     = next;
            selected = by_mouse ? -1 : next_item(&bar->menus[menu], -1, 1);
        }
    }

    sap_menubar_draw(screen, font, theme, bar, width, -1);
    present(screen_r);
    return command;
}
