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
 * @file main.c
 * @brief Sapphire's Calculator accessory (CALC.ACC): a standalone Sapphire program with the ViewMAX calculator's
 *        layout and arithmetic (D343).
 *
 * The calculator draws itself in a Sapphire window with sap_draw_* calls and runs its own event loop with
 * sap_event_wait. SAPPHIRE.EXE loads it at startup and offers it in every program's menu (D343); run alone, it is a
 * normal Sapphire program.
 */

#include <stdio.h>
#include <string.h>

#include <dos64.h>
#include <sapphire/control.h>
#include <sapphire/draw.h>
#include <sapphire/sapphire.h>
#include <sapphire/theme.h>
#include <sapphire/window.h>

#include "calc.h"

/* ----- Layout (ViewMAX User Guide's chapter 6), without the old self-drawn title (D402). */

#define CALC_W  200
#define CALC_H  258

#define VALUE_X  10
#define VALUE_Y  18
#define VALUE_W  180
#define VALUE_H  20

#define BTN_Y0   58
#define BTN_DY   36
#define BTN_H    24

/* ----- The buttons: a 5 by 5 grid, +\- two columns wide. */

typedef struct
{
    const char *label;
    int         key;
    int         column, row, span;
    bool        digit;  ///< Paper; the others use the face's foreground.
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

/* ----- The program's state. */

static sap_handle  *the_sap;
static sap_surface *the_screen;
static sap_window  *the_window;
static sap_rect     window_rect;
static int          line_h = 16;  ///< The system font's line height, queried at startup (D269).
static calc         the_calc;
static int          origin_x, origin_y;  ///< The calculator's top-left in desktop coordinates.
static int          screen_w;

/* ----- The menu bar: File/Exit. */

enum { CMD_EXIT = 1 };

static sap_object menu_root, menu_file_title, menu_file_box, menu_file_exit;

static void link_child(sap_object *parent, sap_object *obj, sap_object *prev)
{
    obj->next = NULL;
    if(prev) prev->next = obj; else parent->child = obj;
    parent->last = obj;
}

static void build_menu(void)
{
    memset(&menu_root, 0, sizeof(menu_root));
    menu_root.kind = SAP_OBJ_BOX;
    menu_root.w    = screen_w;
    menu_root.h    = 18;

    memset(&menu_file_title, 0, sizeof(menu_file_title));
    menu_file_title.kind  = SAP_OBJ_BOX;
    menu_file_title.flags = SAP_OBJ_FLAG_SELECTABLE;
    menu_file_title.text  = "&File";
    menu_file_title.w     = 64;
    menu_file_title.h     = 17;
    menu_file_title.child = &menu_file_box;
    menu_file_title.last  = &menu_file_box;

    memset(&menu_file_box, 0, sizeof(menu_file_box));
    menu_file_box.kind = SAP_OBJ_BOX;

    memset(&menu_file_exit, 0, sizeof(menu_file_exit));
    menu_file_exit.kind  = SAP_OBJ_TEXT;
    menu_file_exit.flags = SAP_OBJ_FLAG_SELECTABLE;
    menu_file_exit.text  = "E&xit";
    menu_file_exit.value = CMD_EXIT;
    menu_file_exit.h     = 0;  /* The host gives pull-down items the system font's line height (D269). */

    link_child(&menu_file_box, &menu_file_exit, NULL);
    link_child(&menu_root, &menu_file_title, NULL);
}

/* ----- Drawing. */

/** The rectangle of button @p b, in screen coordinates. */
static sap_rect button_rect(const calc_button *b)
{
    static const int xs[5] = {20, 56, 84, 112, 140};
    int              x = xs[b->column], width = b->column ? 24 : 32;

    if(b->span > 1) width = xs[b->column + b->span - 1] + 24 - x;

    return (sap_rect){origin_x + x, origin_y + BTN_Y0 + BTN_DY * b->row, width, BTN_H};
}

/** The window's content in desktop coordinates, and the fixed layout's origin centred in it. */
static bool content_area(sap_rect *content)
{
    sap_rect c = sap_window_content(the_sap, the_window);

    if(c.w <= 0 || c.h <= 0) return false;

    *content = (sap_rect){window_rect.x + c.x, window_rect.y + c.y, c.w, c.h};
    origin_x = content->x + (content->w > CALC_W ? (content->w - CALC_W) / 2 : 0);
    origin_y = content->y + (content->h > CALC_H ? (content->h - CALC_H) / 2 : 0);
    return true;
}

static void draw_calculator(void)
{
    sap_handle      *h     = the_sap;
    sap_surface     *s     = the_screen;
    const sap_theme *theme = sap_theme_get(h);
    sap_rect         content;
    char             text[32];

    if(!theme || !content_area(&content)) return;

    sap_draw_set_window(h, the_window);
    sap_draw_fill(h, s, content, theme->paper);

    /* The calculator's body; the host draws the window's frame and title. */
    sap_rect body = {origin_x, origin_y, CALC_W, CALC_H};
    sap_draw_fill(h, s, body, theme->face_bg);
    sap_draw_frame(h, s, body, 1, theme->text);

    /* The value window: the value at its right, an m at its left when the memory holds one. */
    sap_rect value = {origin_x + VALUE_X, origin_y + VALUE_Y, VALUE_W, VALUE_H};
    sap_draw_fill(h, s, value, theme->paper);
    sap_draw_frame(h, s, value, 1, theme->text);

    calc_display(&the_calc, text, sizeof(text));
    int text_w = 0;
    sap_draw_text_measure(h, NULL, text, strlen(text), &text_w, NULL);
    sap_draw_text(h, s, NULL, value.x + value.w - 4 - text_w, value.y + (VALUE_H - line_h) / 2, text, strlen(text),
                  theme->text, theme->paper);

    if(calc_memory(&the_calc))
        sap_draw_text(h, s, NULL, value.x + 4, value.y + (VALUE_H - line_h) / 2, "m", 1, theme->text, theme->paper);

    /* The buttons. */
    for(int i = 0; i < BUTTONS; i++)
    {
        sap_rect   r       = button_rect(&buttons[i]);
        sap_colour bg      = buttons[i].digit ? theme->paper : theme->face_fg;
        int        n       = (int)strlen(buttons[i].label);
        int        label_w = 0;

        sap_draw_fill(h, s, r, bg);
        sap_draw_frame(h, s, r, 1, theme->text);
        sap_draw_text_measure(h, NULL, buttons[i].label, (size_t)n, &label_w, NULL);
        sap_draw_text(h, s, NULL, r.x + (r.w - label_w) / 2, r.y + (BTN_H - line_h) / 2, buttons[i].label, (size_t)n,
                      theme->text, bg);
    }

    sap_draw_flush(h, content);
    sap_draw_clear_window(h);
}

/* ----- Event handling. */

static void press_button(int x, int y)
{
    sap_rect content;

    if(!content_area(&content) || !sap_rect_contains(content, x, y)) return;

    for(int i = 0; i < BUTTONS; i++)
    {
        sap_rect r = button_rect(&buttons[i]);

        if(x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h)
        {
            calc_key(&the_calc, buttons[i].key);
            draw_calculator();
            return;
        }
    }
}

/* ----- The main loop. */

int app_main(const sap_host_api *api)
{
    sap_handle *h = sap_init(api);

    if(!h) return 1;

    the_sap    = h;
    the_screen = sap_draw_screen(h);

    if(!the_screen)
    {
        sap_exit(h);
        return 1;
    }

    /* The system font's line height; text uses the default font, never an uploaded one (D269). */
    sap_draw_text_measure(h, NULL, "", 0, NULL, &line_h);

    /* Centre the calculator's window on the desktop. The host's frame and title take 20 pixels vertically and
     * two horizontally (D402). */
    sap_rect desktop = sap_desktop_rect(h);

    if(desktop.w <= 0 || desktop.h <= 0) desktop = (sap_rect){0, 0, 640, 480};

    screen_w = desktop.w;
    int w = CALC_W + 2, hgt = CALC_H + 20;

    if(w > desktop.w) w = desktop.w;
    if(hgt > desktop.h) hgt = desktop.h;

    window_rect = (sap_rect){desktop.x + (desktop.w - w) / 2, desktop.y + (desktop.h - hgt) / 2, w, hgt};
    the_window  = sap_window_create(h, window_rect, "Calculator");

    if(!the_window)
    {
        sap_exit(h);
        return 1;
    }

    calc_init(&the_calc);
    build_menu();
    sap_menu_bar_set(h, &menu_root);
    sap_window_show(h, the_window, true);

    draw_calculator();

    bool mouse_down = false;

    /* The event loop (D404). */
    for(bool running = true; running;)
    {
        sap_event e;
        sap_event_wait(h, &e, 1000);

        switch(e.kind)
        {
            case SAP_EVENT_MENU:
                if(e.command == CMD_EXIT) running = false;
                break;

            case SAP_EVENT_KEY:
            {
                char ch = (char)(e.key & 0xFF);

                if(e.key == 0x011B)  /* Escape: clear. */
                    calc_key(&the_calc, CALC_C);
                else if(e.key == 0x1C0D || e.key == 0xE00D)  /* Enter: equals. */
                    calc_key(&the_calc, '=');
                else if(e.key == 0x0E08)  /* Backspace: clear entry. */
                    calc_key(&the_calc, CALC_EC);
                else if(!calc_typed(&the_calc, ch))
                    break;

                draw_calculator();
                break;
            }

            case SAP_EVENT_MOUSE:
            {
                bool down = (e.buttons & SAP_MOUSE_LEFT) != 0;

                if(e.window == the_window && down && !mouse_down) press_button(e.x, e.y);

                mouse_down = down;
                break;
            }

            case SAP_EVENT_MOVED:
            case SAP_EVENT_SIZED:
            case SAP_EVENT_TOPPED:
                if(e.window == the_window && e.rect.w > 0 && e.rect.h > 0) window_rect = e.rect;

                draw_calculator();
                break;

            case SAP_EVENT_REDRAW:
                draw_calculator();
                break;

            case SAP_EVENT_CLOSED:
                if(e.window == the_window) running = false;
                break;

            default:
                break;
        }
    }

    sap_window_destroy(h, the_window);
    sap_exit(h);
    return 0;
}
