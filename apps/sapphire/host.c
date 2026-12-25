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
 * @file host.c
 * @brief SAPPHIRE's host: owns the event loop, the menu bar, the window chrome, and dispatches events to programs
 * (D343, D402, D404).
 *
 * The host runs its own main loop: it polls the keyboard and mouse, tracks which menu is open and what the pointer
 * is over, draws the menu bar and the window chrome, and sends each program the events that are for it. A program
 * registers its menubar once (SAP_MSG_MENU_BAR_SET) and then waits for events (SAP_MSG_EVENT_WAIT); a menu pick
 * arrives as a SAP_EVENT_MENU, a key as a SAP_EVENT_KEY, and so on, through the same queue (D404).
 *
 * Drawing requests (SAP_MSG_DRAW_*) are carried out at once with the components of lib/sapphire; the screen surface
 * and the bitmaps and windows the program creates are the host's, and the program only ever sees opaque handles.
 */

#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <dos64/pipe.h>

#include "sap_draw.h"
#include "sap_window.h"
#include "sap_control.h"

#include "../../sdk/sapphire/sap_protocol.h"

#include "app.h"
#include "host.h"
#include "input.h"

/** The pipes the bindings look for; set by app.c before a program's thread starts, cleared when it ends. */
dos64_pipe *sap_host_request_pipe  = NULL;
dos64_pipe *sap_host_response_pipe = NULL;

/** The host's state for one program (D404): its pipes, the screen, its registered menu tree, its menu tracking, and
 *  the events waiting for it. */
typedef struct host_program
{
    dos64_pipe *request;
    dos64_pipe *response;
    sap_surface screen;
    void       *screen_pixels;
    int         screen_width, screen_height, screen_pitch;
    sap_pixel_format format;
    sap_theme   theme;
    sap_bitmap_font font;
    uint8_t     font_data[256 * 16];

    /* The registered menu tree (SAP_MSG_MENU_BAR_SET), read in the program's own memory (D403). */
    sap_object *menu_tree;
    bool        menu_bar_set;

    /* Menu tracking: which menu is open, which item is selected. */
    int          open_menu;      ///< The open menu's index, or -1.
    int          menu_selected;  ///< The selected item's index in it, or -1.
    bool         menu_pressed;   ///< The button went down while a menu was open.
    bool         menu_was_down;  ///< The button's state at the last event.

    /* Events for the program: keys, mouse, menu picks, redraws (D404). */
    sap_event_queue *program_events;
    bool             pending_event_wait;
    uint32_t         pending_wait_ms;

    /* The hardware event queue, fed by host_input_poll. */
    sap_event_queue *hw_events;

    /* Scratch buffer for save/restore under dialogs and menus. */
    uint8_t saved[512 * 512 * 4];
} host_program;

/** Converts a protocol colour to a component colour. */
static sap_colour to_colour(sap_msg_colour c)
{
    return (sap_colour){c.r, c.g, c.b, c.a};
}

/** Converts a protocol rect to a component rect. */
static sap_rect to_rect(sap_msg_rect r)
{
    return (sap_rect){r.x, r.y, r.w, r.h};
}

/** Writes an answer header and payload. */
static void answer(host_program *p, int64_t result, const void *payload, uint32_t payload_size)
{
    sap_msg_answer_header ans = {result, payload_size};

    dos64_pipe_write(p->response, &ans, sizeof(ans));

    if(payload_size) dos64_pipe_write(p->response, payload, payload_size);
}

/** Reads a payload of @p size bytes into @p buffer. Returns false when the pipe ends. */
static bool read_payload(host_program *p, void *buffer, uint32_t size)
{
    return dos64_pipe_read_all(p->request, buffer, size) == (int64_t)size;
}

/* ----- Menu support (D404): the host reads the program's menu tree in its own memory (D403). */

/* ----- Event sending (D404): queue an event for the program, and answer a pending wait. */

/** Queues a menu pick for the program (D404). */
static void queue_menu_event(host_program *p, int command, int x, int y)
{
    sap_event e = {0};
    e.kind    = SAP_EVENT_MENU;
    e.command = command;
    e.x       = x;
    e.y       = y;
    sap_event_queue_push(p->program_events, &e);
}

/** Answers a pending SAP_MSG_EVENT_WAIT with the next queued event, if there is one. */
static void answer_pending_wait(host_program *p)
{
    if(!p->pending_event_wait) return;
    if(sap_event_queue_empty(p->program_events)) return;

    sap_event e;
    sap_event_queue_next(p->program_events, &e);

    sap_msg_event_payload ep = {
        .kind          = (uint32_t)e.kind,
        .window_handle = 0,
        .x             = e.x,
        .y             = e.y,
        .buttons       = e.buttons,
        .modifiers     = e.modifiers,
        .key           = e.key,
        .rect          = {(int32_t)e.rect.x, (int32_t)e.rect.y, (int32_t)e.rect.w, (int32_t)e.rect.h},
        .command       = e.command,
        .timer_id      = e.timer_id,
    };

    answer(p, 0, &ep, sizeof(ep));
    p->pending_event_wait = false;
}

/* ----- Menu tracking (D404): the host draws the bar and open menus from the program's tree, and sends
 *  SAP_EVENT_MENU on a pick. */

/** Draws the menu bar and any open menu, from the program's tree. */
static void draw_menu(host_program *p)
{
    if(!p->menu_bar_set || !p->menu_tree) return;

    sap_menu_bar_draw(&p->screen, &p->font, &p->theme, p->menu_tree, p->screen_width, p->open_menu);

    if(p->open_menu >= 0)
        sap_menu_pulldown_draw(&p->screen, &p->font, &p->theme, p->menu_tree, p->open_menu,
                               p->screen_width, p->menu_selected);

    /* Present the menu bar area and any open pull-down. */
    dos64_rect area = {0, 0, 17, (uint16_t)(p->screen_width - 1)};
    dos64_video_present(&area);
}

/** Processes one hardware event for menu tracking. Returns true if the event was consumed by the menu. */
/** Runs an accessory .ACC (D343): saves the current program's pipe globals, runs the .ACC through app_run() (which
 *  sets its own globals and runs a nested host loop), and restores the globals so the current program continues.
 *  The .ACC is mapped into this address space (D403) and runs as a coroutine on its own thread. */
static void run_accessory(host_program *p, const char *path)
{
    dos64_pipe *saved_request  = sap_host_request_pipe;
    dos64_pipe *saved_response = sap_host_response_pipe;

    app_run(path, p->screen_pixels, p->screen_width, p->screen_height, p->screen_pitch, p->format);

    sap_host_request_pipe  = saved_request;
    sap_host_response_pipe = saved_response;

    /* The accessory drew over the screen; ask the program to redraw. */
    sap_event e = {0};
    e.kind = SAP_EVENT_REDRAW;
    e.rect = (sap_rect){0, 0, p->screen_width, p->screen_height};
    sap_event_queue_push(p->program_events, &e);
}

static bool menu_event(host_program *p, const sap_event *e)
{
    /* Accessory shortcuts (D343): F11 runs CALC.ACC, F12 runs CLOCK.ACC. These work whether or not the program
     * has set a menu bar, and whether or not a menu is open. */
    if(e->kind == SAP_EVENT_KEY)
    {
        if(e->key == 0x5700)  /* F11 */
        {
            run_accessory(p, "C:\\DOS64\\SAPPHIRE\\CALC.ACC");
            return true;
        }

        if(e->key == 0x5800)  /* F12 */
        {
            run_accessory(p, "C:\\DOS64\\SAPPHIRE\\CLOCK.ACC");
            return true;
        }
    }

    if(!p->menu_bar_set || !p->menu_tree) return false;

    int bar_count = sap_menu_bar_count(p->menu_tree);

    if(e->kind == SAP_EVENT_KEY)
    {
        if(p->open_menu < 0) return false;

        if(e->key == 0x011B)  /* Escape */
        {
            p->open_menu = -1;
            draw_menu(p);
            return true;
        }

        if(e->key == 0x4B00)  /* Left */
        {
            p->open_menu = (p->open_menu + bar_count - 1) % bar_count;
            p->menu_selected = -1;
            draw_menu(p);
            return true;
        }

        if(e->key == 0x4D00)  /* Right */
        {
            p->open_menu = (p->open_menu + 1) % bar_count;
            p->menu_selected = -1;
            draw_menu(p);
            return true;
        }

        if(e->key == 0x4800 || e->key == 0x5000)  /* Up / Down */
        {
            sap_object *pulldown = sap_menu_bar_pulldown(p->menu_tree, p->open_menu);
            if(!pulldown) return true;

            /* Count the items and find the next selectable one. */
            int count = 0;
            for(sap_object *item = pulldown->child; item; item = item->next) count++;
            if(count == 0) return true;

            int step = e->key == 0x4800 ? -1 : 1;
            int from = p->menu_selected;

            for(int i = 1; i <= count; i++)
            {
                int at = ((from + step * i) % count + count) % count;

                /* Find the at-th item. */
                sap_object *item = pulldown->child;
                for(int j = 0; j < at && item; j++) item = item->next;

                if(item && !(item->flags & SAP_OBJ_FLAG_SEPARATOR) &&
                   !(item->state & SAP_OBJ_STATE_DISABLED) && item->text)
                {
                    p->menu_selected = at;
                    break;
                }
            }

            draw_menu(p);
            return true;
        }

        if((e->key == 0x1C0D || e->key == 0xE00D) && p->menu_selected >= 0)  /* Enter */
        {
            sap_object *pulldown = sap_menu_bar_pulldown(p->menu_tree, p->open_menu);
            if(!pulldown) return true;

            /* Find the selected item. */
            sap_object *item = pulldown->child;
            for(int j = 0; j < p->menu_selected && item; j++) item = item->next;

            if(item)
            {
                int command = (int)item->value;
                p->open_menu = -1;
                draw_menu(p);
                queue_menu_event(p, command, e->x, e->y);
            }
            return true;
        }

        return true;  /* Other keys are consumed while a menu is open. */
    }

    if(e->kind == SAP_EVENT_MOUSE)
    {
        int title = sap_menu_bar_at(p->menu_tree, e->x, e->y, p->screen_width);

        bool now_down   = (e->buttons & SAP_MOUSE_LEFT) != 0;
        bool is_press   = !p->menu_was_down && now_down;
        bool is_release = p->menu_was_down && !now_down;
        p->menu_was_down = now_down;

        if(p->open_menu < 0)
        {
            /* No menu open: a press on a title opens it. */
            if(is_press && title >= 0)
            {
                p->open_menu = title;
                p->menu_selected = -1;
                p->menu_pressed = true;
                draw_menu(p);
                return true;
            }

            return false;  /* Not on the menu bar: the program gets it. */
        }

        /* A menu is open. Hit-test the pull-down's items. */
        sap_object *pulldown = sap_menu_bar_pulldown(p->menu_tree, p->open_menu);
        if(!pulldown) return true;

        /* Find which item is at (e->x, e->y). Walk the items with their positions. */
        int item_index = -1;
        int idx = 0;
        int iy = 18 - 1 + 2;  /* Below the menu bar, plus the frame. */

        /* Get the pull-down's x position from the title. */
        sap_rect title_r = sap_menu_title_rect(p->menu_tree, p->open_menu, p->screen_width);
        int px = title_r.x;

        /* Calculate the pull-down width (same as in sap_menu_pulldown_draw). */
        int pw = 0;
        for(sap_object *item = pulldown->child; item; item = item->next)
        {
            int iw = item->text ? sap_label_width(item->text) + 24 : 0;
            if(iw > pw) pw = iw;
        }
        if(pw < 64) pw = 64;
        if(px + pw > p->screen_width) px = p->screen_width - pw;

        for(sap_object *item = pulldown->child; item; item = item->next, idx++)
        {
            int ih = item->h > 0 ? item->h : 16;

            if(e->x >= px + 1 && e->x < px + pw - 1 && e->y >= iy && e->y < iy + ih)
            {
                if(!(item->flags & SAP_OBJ_FLAG_SEPARATOR) &&
                   !(item->state & SAP_OBJ_STATE_DISABLED) && item->text)
                    item_index = idx;
                break;
            }

            iy += ih;
        }

        if(is_press) p->menu_pressed = true;

        if(title >= 0 && title != p->open_menu && is_press)
        {
            p->open_menu = title;
            p->menu_selected = -1;
            draw_menu(p);
            return true;
        }

        if(is_release && item_index >= 0 && p->menu_pressed)
        {
            /* A pick: find the item and send its command. */
            sap_object *item = pulldown->child;
            for(int j = 0; j < item_index && item; j++) item = item->next;

            if(item)
            {
                int command = (int)item->value;
                p->open_menu = -1;
                draw_menu(p);
                queue_menu_event(p, command, e->x, e->y);
            }
            return true;
        }

        if(is_press && item_index < 0 && title < 0)
        {
            p->open_menu = -1;
            draw_menu(p);
            return true;
        }

        if(item_index != p->menu_selected && item_index >= 0)
        {
            p->menu_selected = item_index;
            draw_menu(p);
            return true;
        }

        return true;  /* Mouse events are consumed while a menu is open. */
    }

    return false;
}

/* ----- Dialog running (D404): the host draws a dialog tree, tracks its controls, and returns the chosen
 *  exit object's value. The tree is read in the program's memory (D403). */

/** Recursively collects the focusable objects of a tree, in depth-first order. */
static void collect_focusable(sap_object *obj, sap_object **out, int *count, int max)
{
    for(sap_object *c = obj->child; c && *count < max; c = c->next)
    {
        if((c->flags & SAP_OBJ_FLAG_SELECTABLE) && !(c->state & SAP_OBJ_STATE_DISABLED) &&
           !(c->flags & SAP_OBJ_FLAG_HIDDEN))
            out[(*count)++] = c;
        collect_focusable(c, out, count, max);
    }
}

/** Recursively finds the default button in a tree. */
static sap_object *find_default_button(sap_object *obj)
{
    for(sap_object *c = obj->child; c; c = c->next)
    {
        if(c->kind == SAP_OBJ_BUTTON && (c->flags & SAP_OBJ_FLAG_DEFAULT))
            return c;
        sap_object *found = find_default_button(c);
        if(found) return found;
    }
    return NULL;
}

/** Recursively hit-tests a tree. Returns the innermost selectable object at (@p x, @p y), or NULL. */
static sap_object *dialog_hit_test(sap_object *obj, int ox, int oy, int x, int y)
{
    if(obj->flags & SAP_OBJ_FLAG_HIDDEN) return NULL;

    int ax = ox + obj->x;
    int ay = oy + obj->y;

    /* Children first: the innermost object wins. */
    for(sap_object *c = obj->child; c; c = c->next)
    {
        sap_object *found = dialog_hit_test(c, ax, ay, x, y);
        if(found) return found;
    }

    if((obj->flags & SAP_OBJ_FLAG_SELECTABLE) && !(obj->state & SAP_OBJ_STATE_DISABLED) &&
       x >= ax && y >= ay && x < ax + obj->w && y < ay + obj->h)
        return obj;

    return NULL;
}

/** Clears the checked state of every radio button in the same group as @p selected.
 *  A group starts at a radio with SAP_OBJ_FLAG_RADIO_GROUP and runs to the next such flag among the siblings. */
static void clear_radio_group(sap_object *parent, sap_object *selected)
{
    /* Find the group's first radio: walk backwards from selected to the previous RADIO_GROUP marker. */
    sap_object *first = selected;
    for(sap_object *c = parent->child; c && c != selected; c = c->next)
        if(c->kind == SAP_OBJ_RADIO && (c->flags & SAP_OBJ_FLAG_RADIO_GROUP))
            first = c;

    /* Clear from first to the next RADIO_GROUP marker (or the end of the siblings). */
    bool in_group = false;
    for(sap_object *c = parent->child; c; c = c->next)
    {
        if(c == first) in_group = true;
        if(in_group && c != first && c->kind == SAP_OBJ_RADIO && (c->flags & SAP_OBJ_FLAG_RADIO_GROUP)) break;
        if(in_group && c->kind == SAP_OBJ_RADIO && c != selected) c->state &= ~SAP_OBJ_STATE_CHECKED;
    }
}

/** Finds the parent of @p obj in the tree rooted at @p root, or NULL. */
static sap_object *find_parent(sap_object *root, sap_object *obj)
{
    for(sap_object *c = root->child; c; c = c->next)
    {
        if(c == obj) return root;
        sap_object *found = find_parent(c, obj);
        if(found) return found;
    }
    return NULL;
}

/** Carries out one request. Returns false when the program ended (SAP_MSG_EXIT or the pipe closed). */
static bool dispatch(host_program *p);

/** Drains pending draw commands from the request pipe. Called after a paint callback returns: the callback, running
 *  in the program's memory (D403), sent draw commands through the pipe, and this carries them out. Only
 *  fire-and-forget commands are safe in a paint callback — one that waits for a response deadlocks, for the host is
 *  inside the callback and cannot answer until it returns, so the callback never returns and this is never reached. */
static void drain_draw_commands(host_program *p)
{
    while(dos64_pipe_waiting(p->request) >= (int64_t)sizeof(sap_msg_request_header))
    {
        if(!dispatch(p)) break;
    }
}

/** Recursively walks a tree and calls the paint callback of every SAP_OBJ_LIST that has one, for each visible line.
 *  After each callback returns, drains the pipe to carry out the draw commands the callback sent. */
static void run_paint_callbacks(host_program *p, sap_object *obj, int ox, int oy)
{
    if(obj->flags & SAP_OBJ_FLAG_HIDDEN) return;

    int ax = ox + obj->x;
    int ay = oy + obj->y;

    if(obj->kind == SAP_OBJ_LIST && obj->value)
    {
        sap_list *l = (sap_list *)obj->value;

        if(l->paint)
        {
            int visible = (obj->h - 4) / 16;
            if(visible < 1) visible = 1;

            int lines = 0;
            if(obj->text)
            {
                lines = 1;
                for(const char *t = obj->text; *t; t++)
                    if(*t == '\n') lines++;
            }

            for(int i = 0; i < visible && l->top + i < lines; i++)
            {
                int line = l->top + i;
                int lx   = ax + 2;
                int ly   = ay + 2 + i * 16;

                l->paint(lx, ly, obj->w - 4, 16, line, l->paint_data);
                drain_draw_commands(p);
            }
        }
    }

    for(sap_object *c = obj->child; c; c = c->next)
        run_paint_callbacks(p, c, ax, ay);
}

/** Draws a dialog tree centered on the screen. Returns the dialog's outer rectangle. */
static sap_rect dialog_draw(host_program *p, sap_object *tree)
{
    /* Calculate the dialog's size from the root and its children. */
    int w = tree->w > 0 ? tree->w : 320;
    int h = tree->h > 0 ? tree->h : 200;

    int x = (p->screen_width - w) / 2;
    int y = (p->screen_height - h) / 2;

    /* Save what is under the dialog. */
    sap_rect outer = {x - 4, y - 4, w + 8, h + 8};

    if(outer.w > 0 && outer.h > 0 && outer.w <= 512 && outer.h <= 512)
        sap_draw_save(&p->screen, outer, p->saved, p->screen.format == SAP_PIXEL_RGBA ? 4 : 1);

    /* Draw the dialog frame and title. */
    sap_draw_fill(&p->screen, (sap_rect){x, y, w, h}, p->theme.paper);
    sap_draw_frame(&p->screen, (sap_rect){x, y, w, h}, 2, p->theme.text);

    if(tree->text)
    {
        char   text[128];
        int    underline;
        size_t n = sap_label(tree->text, text, sizeof(text), &underline);
        int    tx = x + (w - (int)n * 8) / 2;

        sap_draw_fill(&p->screen, (sap_rect){x + 2, y + 2, w - 4, 18}, p->theme.title_bg);
        sap_draw_text(&p->screen, &p->font, tx, y + 4, text, n, p->theme.title_fg,
                      (sap_colour){0, 0, 0, 0});
    }

    /* Draw the controls, relative to the dialog's content origin. */
    for(sap_object *c = tree->child; c; c = c->next)
        sap_tree_draw(&p->screen, &p->font, &p->theme, c, x + 8, y + 26);

    /* Call the custom painters of any list boxes, and carry out the draw commands they send (D403). */
    for(sap_object *c = tree->child; c; c = c->next)
        run_paint_callbacks(p, c, x + 8, y + 26);

    /* Present. */
    dos64_rect area = {(uint16_t)outer.y, (uint16_t)outer.x,
                       (uint16_t)(outer.y + outer.h - 1), (uint16_t)(outer.x + outer.w - 1)};
    dos64_video_present(&area);

    return outer;
}

/** Finds the next focusable control in a dialog tree, from @p from in direction @p step. */
static sap_object *dialog_next_focus(sap_object *tree, sap_object *from, int step)
{
    /* Collect focusable controls in order, walking the whole tree. */
    sap_object *controls[128];
    int         count = 0;

    collect_focusable(tree, controls, &count, 128);

    if(count == 0) return NULL;

    int idx = -1;
    for(int i = 0; i < count; i++)
        if(controls[i] == from) { idx = i; break; }

    for(int i = 1; i <= count; i++)
    {
        int at = ((idx + step * i) % count + count) % count;
        if(controls[at] != from) return controls[at];
    }

    return from;
}

/** Counts the lines of a list box's text. */
static int list_line_count(const char *text)
{
    if(!text) return 0;
    int count = 1;
    for(const char *p = text; *p; p++)
        if(*p == '\n') count++;
    return count;
}

/** Runs a dialog tree on the host's event queue. Returns the chosen exit object's value, or -1 for Escape. */
static int dialog_run(host_program *p, sap_object *tree)
{
    sap_rect outer = dialog_draw(p, tree);

    /* Find the first focusable control. */
    sap_object *focus = dialog_next_focus(tree, NULL, 1);

    /* Mark the focus. */
    if(focus) focus->state |= SAP_OBJ_STATE_FOCUSED;

    int result = -2;  /* -2 = still running. */

    while(result == -2)
    {
        /* Poll hardware. */
        host_input_poll(p->hw_events, 100);

        sap_event e;
        while(!sap_event_queue_empty(p->hw_events) && result == -2)
        {
            sap_event_queue_next(p->hw_events, &e);

            if(e.kind == SAP_EVENT_KEY)
            {
                if(e.key == 0x011B)  /* Escape */
                {
                    result = -1;
                }
                else if(e.key == 0x0F09)  /* Tab */
                {
                    if(focus) focus->state &= ~SAP_OBJ_STATE_FOCUSED;
                    focus = dialog_next_focus(tree, focus, 1);
                    if(focus) focus->state |= SAP_OBJ_STATE_FOCUSED;
                    dialog_draw(p, tree);
                }
                else if(e.key == 0x0F00)  /* Shift+Tab */
                {
                    if(focus) focus->state &= ~SAP_OBJ_STATE_FOCUSED;
                    focus = dialog_next_focus(tree, focus, -1);
                    if(focus) focus->state |= SAP_OBJ_STATE_FOCUSED;
                    dialog_draw(p, tree);
                }
                else if(e.key == 0x1C0D || e.key == 0xE00D)  /* Enter */
                {
                    /* The default button, else the focused one. */
                    sap_object *def    = find_default_button(tree);
                    sap_object *target = def ? def : focus;

                    if(target && target->kind == SAP_OBJ_BUTTON)
                        result = (int)target->value;
                    else if(target && (target->flags & SAP_OBJ_FLAG_EXIT))
                        result = (int)target->value;
                    else if(target && target->kind == SAP_OBJ_LIST && target->value)
                    {
                        /* Enter on a list chooses the selected line and activates the default button. */
                        sap_list *l = (sap_list *)target->value;
                        if(l->selected >= 0 && def) result = (int)def->value;
                    }
                }
                else if(e.key == 0x3920 && focus)  /* Space */
                {
                    if(focus->kind == SAP_OBJ_BUTTON)
                        result = (int)focus->value;
                    else if(focus->kind == SAP_OBJ_CHECK)
                        focus->state ^= SAP_OBJ_STATE_CHECKED;
                    else if(focus->kind == SAP_OBJ_RADIO)
                    {
                        sap_object *parent = find_parent(tree, focus);
                        if(parent) clear_radio_group(parent, focus);
                        focus->state |= SAP_OBJ_STATE_CHECKED;
                    }

                    if(result == -2) dialog_draw(p, tree);
                }
                else if(focus && focus->kind == SAP_OBJ_FIELD && focus->value)
                {
                    /* Edit the field. */
                    sap_field *f = (sap_field *)focus->value;
                    if(sap_field_key(f, e.key, e.modifiers))
                        dialog_draw(p, tree);
                }
                else if(focus && focus->kind == SAP_OBJ_LIST && focus->value)
                {
                    /* Navigate the list. */
                    sap_list *l     = (sap_list *)focus->value;
                    int       lines = list_line_count(focus->text);
                    int       visible = (focus->h - 4) / 16;
                    if(visible < 1) visible = 1;
                    bool      redraw  = false;

                    if(e.key == 0x4800 && l->selected > 0)  /* Up */
                    {
                        l->selected--;
                        if(l->selected < l->top) l->top = l->selected;
                        redraw = true;
                    }
                    else if(e.key == 0x5000 && l->selected < lines - 1)  /* Down */
                    {
                        l->selected++;
                        if(l->selected >= l->top + visible) l->top = l->selected - visible + 1;
                        redraw = true;
                    }

                    if(redraw) dialog_draw(p, tree);
                }
            }
            else if(e.kind == SAP_EVENT_MOUSE)
            {
                bool now_down = (e.buttons & SAP_MOUSE_LEFT) != 0;
                static bool was_down = false;
                bool is_press = !was_down && now_down;
                was_down = now_down;

                if(is_press)
                {
                    /* Hit-test the whole tree. The dialog's content origin is at (outer.x+4+8, outer.y+4+26). */
                    int ox = outer.x + 4 + 8;
                    int oy = outer.y + 4 + 26;

                    sap_object *hit = dialog_hit_test(tree, ox, oy, e.x, e.y);

                    if(hit)
                    {
                        if(focus) focus->state &= ~SAP_OBJ_STATE_FOCUSED;
                        focus = hit;
                        focus->state |= SAP_OBJ_STATE_FOCUSED;

                        if(hit->kind == SAP_OBJ_BUTTON)
                            result = (int)hit->value;
                        else if(hit->kind == SAP_OBJ_CHECK)
                            hit->state ^= SAP_OBJ_STATE_CHECKED;
                        else if(hit->kind == SAP_OBJ_RADIO)
                        {
                            sap_object *parent = find_parent(tree, hit);
                            if(parent) clear_radio_group(parent, hit);
                            hit->state |= SAP_OBJ_STATE_CHECKED;
                        }
                        else if(hit->kind == SAP_OBJ_LIST && hit->value)
                        {
                            /* Select the clicked line. */
                            sap_list *l = (sap_list *)hit->value;
                            int       rel_y = e.y - (oy + hit->y);
                            int       line  = l->top + (rel_y - 2) / 16;
                            int       lines = list_line_count(hit->text);

                            if(line >= 0 && line < lines)
                                l->selected = line;
                        }

                        if(result == -2) dialog_draw(p, tree);
                    }
                }
            }
        }

        /* If a program request arrived while the dialog runs, carry it out (draw calls, etc.). */
        if(result == -2 && dos64_pipe_waiting(p->request) >= sizeof(sap_msg_request_header))
        {
            /* Don't dispatch here: the dialog owns the loop. The program is blocked in sap_dialog_run. */
        }
    }

    /* Restore what was under the dialog. */
    if(outer.w > 0 && outer.h > 0 && outer.w <= 512 && outer.h <= 512)
        sap_draw_restore(&p->screen, outer, p->saved, p->screen.format == SAP_PIXEL_RGBA ? 4 : 1);

    dos64_rect area = {(uint16_t)outer.y, (uint16_t)outer.x,
                       (uint16_t)(outer.y + outer.h - 1), (uint16_t)(outer.x + outer.w - 1)};
    dos64_video_present(&area);

    return result;
}

/** Carries out one request. Returns false when the program ended (SAP_MSG_EXIT or the pipe closed). */
static bool dispatch(host_program *p)
{
    sap_msg_request_header req;

    if(dos64_pipe_read_all(p->request, &req, sizeof(req)) != (int64_t)sizeof(req)) return false;

    switch(req.function)
    {
        case SAP_MSG_INIT:
            answer(p, 0, NULL, 0);
            return true;

        case SAP_MSG_EXIT:
            answer(p, 0, NULL, 0);
            return false;

        case SAP_MSG_MENU_BAR_SET:
        {
            sap_msg_menu_bar_set_payload pl;

            if(!read_payload(p, &pl, sizeof(pl))) return false;

            /* D403 maps the .APP into this address space: the tree is read in the program's own memory. */
            p->menu_tree    = (sap_object *)(uintptr_t)pl.tree_address;
            p->menu_bar_set = p->menu_tree != NULL;
            p->open_menu    = -1;
            p->menu_selected = -1;

            draw_menu(p);
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_DIALOG_RUN:
        {
            sap_msg_dialog_run_payload pl;

            if(!read_payload(p, &pl, sizeof(pl))) return false;

            /* D403 maps the .APP into this address space: the tree is read in the program's own memory. */
            sap_object *tree = (sap_object *)(uintptr_t)pl.tree_address;
            int result = dialog_run(p, tree);
            answer(p, result, NULL, 0);
            return true;
        }

        case SAP_MSG_EVENT_WAIT:
        {
            sap_msg_event_wait_payload pl;

            if(!read_payload(p, &pl, sizeof(pl))) return false;

            /* If an event is already queued, answer at once; otherwise hold the wait (D404). */
            if(!sap_event_queue_empty(p->program_events))
            {
                p->pending_event_wait = true;
                p->pending_wait_ms    = pl.milliseconds;
                answer_pending_wait(p);
            }
            else
            {
                p->pending_event_wait = true;
                p->pending_wait_ms    = pl.milliseconds;
                /* The main loop answers when an event arrives. */
            }

            return true;
        }

        case SAP_MSG_DRAW_PIXEL:
        {
            sap_msg_draw_line_payload pl;
            if(!read_payload(p, &pl, sizeof(pl))) return false;
            sap_draw_pixel(&p->screen, pl.x, pl.y, to_colour(pl.colour));
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_DRAW_FILL:
        {
            sap_msg_draw_rect_payload pl;
            if(!read_payload(p, &pl, sizeof(pl))) return false;
            sap_draw_fill(&p->screen, to_rect(pl.rect), to_colour(pl.colour));
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_DRAW_HLINE:
        {
            sap_msg_draw_line_payload pl;
            if(!read_payload(p, &pl, sizeof(pl))) return false;
            sap_draw_hline(&p->screen, pl.x, pl.y, pl.length, to_colour(pl.colour));
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_DRAW_VLINE:
        {
            sap_msg_draw_line_payload pl;
            if(!read_payload(p, &pl, sizeof(pl))) return false;
            sap_draw_vline(&p->screen, pl.x, pl.y, pl.length, to_colour(pl.colour));
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_DRAW_FRAME:
        {
            sap_msg_draw_rect_payload pl;
            if(!read_payload(p, &pl, sizeof(pl))) return false;
            sap_draw_frame(&p->screen, to_rect(pl.rect), pl.thickness, to_colour(pl.colour));
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_DRAW_LINE:
        {
            sap_msg_draw_line_to_payload pl;
            if(!read_payload(p, &pl, sizeof(pl))) return false;
            sap_draw_line(&p->screen, pl.x0, pl.y0, pl.x1, pl.y1, to_colour(pl.colour));
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_DRAW_CLIP:
        {
            sap_msg_draw_rect_payload pl;
            if(!read_payload(p, &pl, sizeof(pl))) return false;
            sap_surface_clip(&p->screen, to_rect(pl.rect));
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_DRAW_UNCLIP:
            sap_surface_unclip(&p->screen);
            answer(p, 0, NULL, 0);
            return true;

        case SAP_MSG_DRAW_INVERT:
        {
            sap_msg_draw_rect_payload pl;
            if(!read_payload(p, &pl, sizeof(pl))) return false;
            sap_draw_invert(&p->screen, to_rect(pl.rect));
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_DRAW_FLUSH:
        {
            sap_msg_draw_flush_payload pl;
            if(!read_payload(p, &pl, sizeof(pl))) return false;
            dos64_rect area = {(uint16_t)pl.rect.y, (uint16_t)pl.rect.x,
                               (uint16_t)(pl.rect.y + pl.rect.h - 1), (uint16_t)(pl.rect.x + pl.rect.w - 1)};
            dos64_video_present(&area);
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_DRAW_GET_PIXEL:
        {
            sap_msg_draw_get_pixel_payload pl;
            if(!read_payload(p, &pl, sizeof(pl))) return false;
            sap_msg_colour ans = {0, 0, 0, 0xFF};  /* TODO(D402): read the pixel. */
            answer(p, 0, &ans, sizeof(ans));
            return true;
        }

        case SAP_MSG_DRAW_PATTERN_FILL:
        {
            sap_msg_draw_pattern_payload pl;
            sap_pattern pattern;
            if(!read_payload(p, &pl, sizeof(pl))) return false;
            memcpy(pattern.rows, pl.pattern, 8);
            sap_draw_pattern_fill(&p->screen, to_rect(pl.rect), &pattern, to_colour(pl.foreground),
                                  to_colour(pl.background));
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_DRAW_PATTERN_FILL_OVER:
        {
            sap_msg_draw_pattern_payload pl;
            sap_pattern pattern;
            if(!read_payload(p, &pl, sizeof(pl))) return false;
            memcpy(pattern.rows, pl.pattern, 8);
            sap_draw_pattern_fill_over(&p->screen, to_rect(pl.rect), &pattern, to_colour(pl.foreground));
            answer(p, 0, NULL, 0);
            return true;
        }

        case SAP_MSG_DRAW_DOTTED_HLINE:
        {
            sap_msg_draw_dotted_payload pl;
            if(!read_payload(p, &pl, sizeof(pl))) return false;
            sap_draw_dotted_hline(&p->screen, pl.x, pl.y, pl.w, to_colour(pl.colour));
            answer(p, 0, NULL, 0);
            return true;
        }

        /* The remaining draw and resource messages stay as they were. */
        default:
            if(req.payload_size)
            {
                uint8_t dump[256];
                uint32_t left = req.payload_size;
                while(left)
                {
                    uint32_t n = left < sizeof(dump) ? left : sizeof(dump);
                    if(!read_payload(p, dump, n)) return false;
                    left -= n;
                }
            }
            answer(p, -1, NULL, 0);
            return true;
    }
}

int host_run_program(dos64_pipe *request, dos64_pipe *response, void *screen_pixels, int width, int height,
                     int pitch, sap_pixel_format format)
{
    host_program p = {0};

    p.request        = request;
    p.response       = response;
    p.screen_pixels  = screen_pixels;
    p.screen_width   = width;
    p.screen_height  = height;
    p.screen_pitch   = pitch;
    p.format         = format;
    p.open_menu      = -1;
    p.menu_selected  = -1;

    sap_surface_init(&p.screen, screen_pixels, pitch, width, height, format);

    p.theme = sap_theme_default();
    dos64_video_get_font(16, p.font_data);
    p.font = (sap_bitmap_font){16, p.font_data};

    p.program_events = sap_event_queue_new();
    p.hw_events      = sap_event_queue_new();

    /* The host's own main loop (D404): poll the hardware, track the menus, carry out the program's requests, and
     * answer its event waits. */
    bool running = true;

    while(running)
    {
        /* 1. Poll the hardware; feed the hardware event queue. */
        host_input_poll(p.hw_events, 10);

        /* 2. Take hardware events: the menu tracks them first; what it does not consume goes to the program. */
        sap_event e;
        while(!sap_event_queue_empty(p.hw_events))
        {
            sap_event_queue_next(p.hw_events, &e);

            if(!menu_event(&p, &e))
            {
                /* Not consumed by the menu: forward to the program's queue. */
                if(e.kind == SAP_EVENT_KEY)
                    sap_event_queue_key(p.program_events, e.key, e.modifiers, e.x, e.y);
                else if(e.kind == SAP_EVENT_MOUSE)
                    sap_event_queue_move(p.program_events, e.x, e.y, e.buttons, e.modifiers);
            }
        }

        /* 3. Carry out the program's requests, if any are waiting. */
        if(dos64_pipe_waiting(p.request) >= sizeof(sap_msg_request_header))
            running = dispatch(&p);

        /* 4. Answer a pending event wait if an event is queued. */
        answer_pending_wait(&p);
    }

    /* The tree belongs to the program's memory; nothing to free here (D403). */
    if(p.program_events) sap_event_queue_free(p.program_events);
    if(p.hw_events) sap_event_queue_free(p.hw_events);

    return 0;
}
