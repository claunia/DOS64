// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions;
 * see <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file sapsample.c
 * @brief The sample program of the Sapphire Developer's Guide and
 * Reference: a window that greets someone and shows the time.
 *
 * It has a menu bar and a dialog, both from its resources, a window of
 * its own that it redraws when asked, and a timer. The guide takes its
 * listings from the tagged parts of this file.
 */

// tag::includes[]
#include <stdio.h>
#include <string.h>
#include <time.h>

#include <sapphire/sapphire.h>
#include <sapphire/theme.h>

#include "sapsample_res.h" /* Made by SRSC from sapsample.srs. */
// end::includes[]

// tag::data[]
/* The commands of the menu's items and of the dialog's controls, as
 * sapsample.srs numbers them. */
enum
{
    CMD_GREETING = 1,
    CMD_ABOUT    = 2,
    CMD_EXIT     = 3,
    CMD_CLOCK    = 10
};

#define CLOCK_TIMER 1 /* The timer that redraws the clock. */

static sap_handle *sap;        /* The connection to Sapphire. */
static sap_window *window;     /* The program's window. */
static sap_rect    place;      /* Where the window is, on the desktop. */
static char        name[25];   /* Whom the window greets. */
static bool        show_clock; /* Whether the time is shown too. */
// end::data[]

// tag::string[]
/* A string of the string table, or a text of the program's own when the
 * resources are not there. */
static const char *string(int id, const char *otherwise)
{
    const char *text = sap_resource_string(sap, SAPP_STR_1, id);

    return text ? text : otherwise;
}
// end::string[]

// tag::menu[]
/* Loads the menu bar from the resources and gives it to Sapphire. */
static bool set_menu(void)
{
    static sap_object objects[16];

    sap_object *bar = sap_resource_menu(sap, SAPP_MENU_1, objects, 16);

    if(!bar) return false;

    bar->w = sap_desktop_rect(sap).w;
    bar->h = 18;

    /* The last title is the program's own menu: Sapphire puts it at the
     * right end of the bar, and the accessories under its items. */
    for(sap_object *title = bar->child; title; title = title->next)
        if(!title->next) title->flags |= SAP_OBJ_APP_MENU;

    sap_menu_bar_set(sap, bar);
    return true;
}
// end::menu[]

// tag::draw[]
/* Draws what the window shows. Sapphire draws the frame; the content is
 * the program's, in the desktop's coordinates. */
static void draw(void)
{
    sap_surface     *screen = sap_draw_screen(sap);
    const sap_theme *theme  = sap_theme_get(sap);
    sap_rect         inside = sap_window_content(sap, window);
    sap_rect         area   = {place.x + inside.x, place.y + inside.y,
                               inside.w, inside.h};

    if(!screen || !theme || area.w <= 0 || area.h <= 0) return;

    sap_draw_set_window(sap, window);
    sap_draw_fill(sap, screen, area, theme->paper);

    /* The greeting, in the middle of the window. */
    char text[64];
    int  w = 0, h = 0;

    snprintf(text, sizeof(text), string(SAPP_STR_1_2, "Hello, %s!"), name);
    sap_draw_text_measure(sap, NULL, text, strlen(text), &w, &h);
    sap_draw_text(sap, screen, NULL, area.x + (area.w - w) / 2,
                  area.y + area.h / 2 - h, text, strlen(text), theme->text,
                  theme->paper);

    /* A blue disc with a white ring, half see-through over the paper. */
    sap_colour blue = {0x2F, 0x7F, 0xE8, 0x80};

    sap_draw_disc(sap, screen, area.x + 24, area.y + 24, 12, blue);
    sap_draw_circle(sap, screen, area.x + 24, area.y + 24, 12, theme->text);

    if(show_clock)
    {
        time_t     now   = time(NULL);
        struct tm *local = localtime(&now);

        if(local)
        {
            snprintf(text, sizeof(text), "%02d:%02d:%02d", local->tm_hour,
                     local->tm_min, local->tm_sec);
            sap_draw_text_measure(sap, NULL, text, strlen(text), &w, &h);
            sap_draw_text(sap, screen, NULL, area.x + (area.w - w) / 2,
                          area.y + area.h / 2 + 4, text, strlen(text),
                          theme->text, theme->paper);
        }
    }

    sap_draw_flush(sap, area);
    sap_draw_clear_window(sap);
}
// end::draw[]

// tag::dialog[]
/* Asks whom to greet and whether to show the clock, in the dialog of
 * the resources. Whether anything changed. */
static bool ask_greeting(void)
{
    sap_object  objects[8];
    sap_object *root = sap_resource_dialog(sap, SAPP_DLG_100, objects, 8);

    if(!root) return false;

    /* The field edits a sap_field of the program's, and the check box
     * starts as the setting is. */
    sap_field   field = {0};
    sap_object *check = NULL;

    for(sap_object *o = root->child; o; o = o->next)
    {
        if(o->kind == SAP_OBJ_FIELD)
        {
            field.max = (int)o->value; /* The longest text, by the script. */
            snprintf(field.text, sizeof(field.text), "%s", name);
            field.length = field.cursor = (int)strlen(field.text);
            o->value                    = (uintptr_t)&field;
        }
        else if(o->kind == SAP_OBJ_CHECK)
        {
            check = o;

            if(show_clock) o->state |= SAP_OBJ_STATE_CHECKED;
        }
    }

    if(sap_dialog_run(sap, root) != 1) return false; /* Cancel, or Esc. */

    if(field.length) snprintf(name, sizeof(name), "%s", field.text);

    show_clock = check && (check->state & SAP_OBJ_STATE_CHECKED);

    /* The clock is drawn again each second while it shows. */
    sap_event_timer(sap, CLOCK_TIMER, show_clock ? 1000 : 0);
    return true;
}
// end::dialog[]

// tag::main[]
/* Where a Sapphire program starts: Sapphire calls it with its table of
 * functions. */
int app_main(const sap_host_api *api)
{
    sap = sap_init(api);

    if(!sap) return 1; /* Not started by Sapphire. */

    snprintf(name, sizeof(name), "%s", string(SAPP_STR_1_5, "World"));
    set_menu();

    /* The window, a third of the desktop, in its middle. */
    sap_rect desktop = sap_desktop_rect(sap);

    place  = (sap_rect){desktop.x + desktop.w / 3, desktop.y + desktop.h / 3,
                        desktop.w / 3, desktop.h / 3};
    window = sap_window_create(sap, place, string(SAPP_STR_1_1, "Sample"));

    if(!window)
    {
        sap_exit(sap);
        return 1;
    }

    sap_window_show(sap, window, true);
    // end::main[]

    // tag::loop[]
    bool running = true, redraw = true;

    while(running)
    {
        if(redraw)
        {
            draw();
            redraw = false;
        }

        sap_event e;

        sap_event_wait(sap, &e, 250);

        switch(e.kind)
        {
            case SAP_EVENT_MENU:
                if(e.command == CMD_GREETING)
                    redraw = ask_greeting();
                else if(e.command == CMD_ABOUT)
                    sap_dialog_alert(sap, SAP_ICON_NOTE,
                                     string(SAPP_STR_1_3, "SAPSAMPL"),
                                     string(SAPP_STR_1_4, "&OK"), 0);
                else if(e.command == CMD_EXIT)
                    running = false;

                break;

            case SAP_EVENT_MOVED:
            case SAP_EVENT_SIZED:
            case SAP_EVENT_TOPPED:
                /* The event has the window's new rectangle. */
                if(e.window == window && e.rect.w > 0 && e.rect.h > 0)
                    place = e.rect;

                redraw = true;
                break;

            case SAP_EVENT_REDRAW:
                redraw = true;
                break;

            case SAP_EVENT_TIMER:
                if(e.timer_id == CLOCK_TIMER) redraw = true;

                break;

            case SAP_EVENT_CLOSED:
                if(e.window == window) running = false;

                break;

            default:
                break;
        }
    }
    // end::loop[]

    // tag::end[]
    sap_window_destroy(sap, window);
    sap_exit(sap);
    return 0;
}
// end::end[]