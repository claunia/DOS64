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
 * The calculator draws itself on the Sapphire screen with sap_draw_* calls and runs its own event loop with
 * sap_event_wait. SAPPHIRE.EXE loads it at startup and offers it in every program's menu (D343); run alone, it is a
 * normal Sapphire program.
 */

#include <stdio.h>
#include <string.h>

#include <dos64.h>
#include <dos64/pipe.h>
#include <sapphire/sapphire.h>
#include <sapphire/control.h>
#include <sapphire/draw.h>

#include "calc.h"

/** The host's pipes, which the bindings look for; set from the entry point's arguments before sap_init(). */
dos64_pipe *sap_host_request_pipe  = NULL;
dos64_pipe *sap_host_response_pipe = NULL;

/* ----- Layout (ViewMAX User Guide's chapter 6). */

#define CALC_W  200
#define CALC_H  280

#define VALUE_X  10
#define VALUE_Y  40
#define VALUE_W  180
#define VALUE_H  20

#define BTN_Y0   80
#define BTN_DY   36
#define BTN_H    24

/* ----- The buttons: a 5 by 5 grid, +\- two columns wide. */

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

/* ----- The program's state. */

static sap_handle  *the_sap;
static sap_surface *the_screen;
static sap_font    *the_font;
static uint8_t      font_data[256 * 16];
static calc         the_calc;
static int          origin_x, origin_y;  ///< The calculator's top-left on screen.
static int          screen_w, screen_h;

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
    menu_file_exit.h     = 16;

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

static void draw_calculator(void)
{
    sap_handle  *h = the_sap;
    sap_surface *s = the_screen;
    char         text[32];

    /* The calculator's body. */
    sap_draw_fill(h, s, (sap_rect){origin_x, origin_y, CALC_W, CALC_H}, SAP_LIGHT_BLUE);
    sap_draw_frame(h, s, (sap_rect){origin_x, origin_y, CALC_W, CALC_H}, 2, SAP_BLACK);

    /* The title. */
    sap_draw_fill(h, s, (sap_rect){origin_x + 2, origin_y + 2, CALC_W - 4, 20}, SAP_BLUE);
    sap_draw_text(h, s, the_font, origin_x + 8, origin_y + 5, "Calculator", 10, SAP_WHITE, SAP_BLUE);

    /* The value window: the value at its right, an m at its left when the memory holds one. */
    sap_rect value = {origin_x + VALUE_X, origin_y + VALUE_Y, VALUE_W, VALUE_H};
    sap_draw_fill(h, s, value, SAP_YELLOW);
    sap_draw_frame(h, s, value, 1, SAP_BLACK);

    calc_display(&the_calc, text, sizeof(text));
    int text_w = (int)strlen(text) * 8;
    sap_draw_text(h, s, the_font, value.x + value.w - 4 - text_w, value.y + 4, text, strlen(text), SAP_BLACK, SAP_YELLOW);

    if(calc_memory(&the_calc))
        sap_draw_text(h, s, the_font, value.x + 4, value.y + 4, "m", 1, SAP_BLACK, SAP_YELLOW);

    /* The buttons. */
    for(int i = 0; i < BUTTONS; i++)
    {
        sap_rect r = button_rect(&buttons[i]);
        int      n = (int)strlen(buttons[i].label);

        sap_draw_fill(h, s, r, buttons[i].digit ? SAP_WHITE : SAP_LIGHT_CYAN);
        sap_draw_frame(h, s, r, 1, SAP_BLACK);
        sap_draw_text(h, s, the_font, r.x + (r.w - n * 8) / 2, r.y + 6, buttons[i].label, (size_t)n, SAP_BLACK,
                      buttons[i].digit ? SAP_WHITE : SAP_LIGHT_CYAN);
    }

    sap_draw_flush(h, (sap_rect){origin_x, origin_y, CALC_W, CALC_H});
}

/* ----- Event handling. */

static void press_button(int x, int y)
{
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

int app_main(dos64_pipe *request, dos64_pipe *response)
{
    sap_host_request_pipe  = request;
    sap_host_response_pipe = response;

    sap_handle *h = sap_init();

    if(!h) return 1;

    the_sap    = h;
    the_screen = sap_draw_screen(h);

    if(!the_screen)
    {
        sap_exit(h);
        return 1;
    }

    /* Upload the 8x16 font for text. */
    dos64_video_get_font(16, font_data);
    the_font = sap_font_upload(h, 16, font_data);

    if(!the_font)
    {
        sap_exit(h);
        return 1;
    }

    /* Centre the calculator on the screen. */
    screen_w = 640;
    screen_h = 480;
    origin_x = (screen_w - CALC_W) / 2;
    origin_y = (screen_h - CALC_H) / 2;

    calc_init(&the_calc);
    build_menu();
    sap_menu_bar_set(h, &menu_root);

    /* Clear the screen and draw. */
    sap_draw_fill(h, the_screen, (sap_rect){0, 0, screen_w, screen_h}, SAP_CYAN);
    draw_calculator();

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
                if(e.buttons & SAP_MOUSE_LEFT)
                    press_button(e.x, e.y);
                break;

            case SAP_EVENT_REDRAW:
                draw_calculator();
                break;

            default:
                break;
        }
    }

    sap_font_free(h, the_font);
    sap_exit(h);
    return 0;
}

/** The C runtime's entry (crt1.o references main); the PE entry point is app_main, so this is never called. */
int main(void) { return app_main(NULL, NULL); }
