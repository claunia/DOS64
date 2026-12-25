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

#include "host.h"
#include "input.h"

/** The pipes the bindings look for; set by app.c before a program's thread starts, cleared when it ends. */
dos64_pipe *sap_host_request_pipe  = NULL;
dos64_pipe *sap_host_response_pipe = NULL;

/** The host's state for one program (D404): its pipes, the screen, its registered menubar, its menu tracking, and
 *  the events waiting for it. */
typedef struct host_program
{
    dos64_pipe *request;
    dos64_pipe *response;
    sap_surface screen;
    void       *screen_pixels;
    int         screen_width, screen_height, screen_pitch;
    sap_theme   theme;
    sap_bitmap_font font;
    uint8_t     font_data[256 * 16];

    /* The registered menubar (SAP_MSG_MENU_BAR_SET), owned by the host. */
    sap_menubar  menu_bar;
    bool         menu_bar_set;

    /* Menu tracking: which menu is open, which item is selected. */
    int          open_menu;      ///< The open menu, or -1.
    int          menu_selected;  ///< The selected item in it, or -1.
    bool         menu_pressed;   ///< The button went down while a menu was open.
    bool         menu_was_down;  ///< The button's state at the last event.
    sap_rect     menu_save_rect; ///< What was under the open menu.
    uint8_t     *menu_save;      ///< The saved pixels.

    /* Events for the program: keys, mouse, menu picks, redraws (D404). */
    sap_event_queue *program_events;
    bool             pending_event_wait;  ///< A SAP_MSG_EVENT_WAIT is waiting for an event.
    uint32_t         pending_wait_ms;     ///< Its timeout.

    /* The hardware event queue, fed by host_input_poll. */
    sap_event_queue *hw_events;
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

/* ----- Menubar deserialization (from the synchronous version; the format is unchanged). */

static bool read_menubar(host_program *p, sap_menubar *bar, int32_t count, int32_t right)
{
    bar->menus = calloc((size_t)count, sizeof(sap_menu));
    if(!bar->menus) return false;
    bar->count = count;
    bar->right = right;

    for(int32_t i = 0; i < count; i++)
    {
        uint32_t title_len;
        if(!read_payload(p, &title_len, sizeof(uint32_t))) return false;

        char *title = malloc(title_len + 1);
        if(!title) return false;
        if(!read_payload(p, title, title_len)) { free(title); return false; }
        title[title_len] = 0;
        bar->menus[i].title = title;

        int32_t item_count;
        if(!read_payload(p, &item_count, sizeof(int32_t))) return false;

        bar->menus[i].items = calloc((size_t)item_count, sizeof(sap_menu_item));
        if(!bar->menus[i].items) return false;
        bar->menus[i].count = item_count;

        for(int32_t j = 0; j < item_count; j++)
        {
            uint8_t  flags;
            int32_t  command;
            uint32_t label_len;

            if(!read_payload(p, &flags, sizeof(uint8_t))) return false;
            if(!read_payload(p, &command, sizeof(int32_t))) return false;
            if(!read_payload(p, &label_len, sizeof(uint32_t))) return false;

            bar->menus[i].items[j].enabled = (flags & 0x01) != 0;
            bar->menus[i].items[j].checked = (flags & 0x02) != 0;
            bar->menus[i].items[j].command = command;

            if(flags & 0x80 || label_len == 0)
            {
                bar->menus[i].items[j].label = NULL;
            }
            else
            {
                char *label = malloc(label_len + 1);
                if(!label) return false;
                if(!read_payload(p, label, label_len)) { free(label); return false; }
                label[label_len] = 0;
                bar->menus[i].items[j].label = label;
            }
        }
    }

    return true;
}

static void free_menubar(sap_menubar *bar)
{
    if(!bar->menus) return;

    for(int i = 0; i < bar->count; i++)
    {
        free((void *)bar->menus[i].title);

        for(int j = 0; j < bar->menus[i].count; j++)
            free((void *)bar->menus[i].items[j].label);

        free(bar->menus[i].items);
    }

    free(bar->menus);
    bar->menus = NULL;
    bar->count = 0;
}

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

/* ----- Menu tracking (D404): the host draws the bar and open menus, and sends SAP_EVENT_MENU on a pick. */

/** Draws the menu bar and any open menu. */
static void draw_menu(host_program *p)
{
    if(!p->menu_bar_set) return;

    sap_menubar_draw(&p->screen, &p->font, &p->theme, &p->menu_bar, p->screen_width, p->open_menu);

    if(p->open_menu >= 0)
    {
        /* Draw the open menu's box and items. The geometry comes from the control components. */
        sap_rect box = sap_menu_box(&p->menu_bar, p->open_menu, p->screen_width);

        sap_draw_fill(&p->screen, box, p->theme.paper);
        sap_draw_frame(&p->screen, box, 1, p->theme.text);

        const sap_menu *m = &p->menu_bar.menus[p->open_menu];

        for(int i = 0; i < m->count; i++)
        {
            sap_rect r = sap_menu_item_rect(&p->menu_bar, p->open_menu, i, p->screen_width);

            if(!m->items[i].label)
            {
                sap_draw_dotted_hline(&p->screen, r.x, r.y + 8, r.w, p->theme.text);
                continue;
            }

            /* Draw the label; the mnemonic underline is the theme's. */
            char   text[128];
            int    underline;
            size_t n = sap_label(m->items[i].label, text, sizeof(text), &underline);

            sap_draw_text(&p->screen, &p->font, r.x + 11, r.y, text, n, p->theme.text,
                          (sap_colour){0, 0, 0, 0});

            if(underline >= 0)
                sap_draw_fill(&p->screen, (sap_rect){r.x + 11 + underline * 8, r.y + 14, 8, 2}, p->theme.mnemonic);

            if(!m->items[i].enabled)
            {
                /* Dim: every other pixel of the text becomes the paper. */
                for(int y = r.y; y < r.y + r.h; y++)
                    for(int x = r.x; x < r.x + r.w; x++)
                        if((x + y) & 1)
                            sap_draw_pixel(&p->screen, x, y, p->theme.paper);
            }
            else if(i == p->menu_selected)
                sap_draw_invert(&p->screen, r);
        }
    }

    /* Present the menu bar area. */
    dos64_rect area = {0, 0, 17, (uint16_t)(p->screen_width - 1)};
    dos64_video_present(&area);

    if(p->open_menu >= 0)
    {
        sap_rect box = sap_menu_box(&p->menu_bar, p->open_menu, p->screen_width);
        dos64_rect menu_area = {(uint16_t)box.y, (uint16_t)box.x,
                                (uint16_t)(box.y + box.h - 1), (uint16_t)(box.x + box.w - 1)};
        dos64_video_present(&menu_area);
    }
}

/** Processes one hardware event for menu tracking. Returns true if the event was consumed by the menu. */
static bool menu_event(host_program *p, const sap_event *e)
{
    if(!p->menu_bar_set) return false;

    if(e->kind == SAP_EVENT_KEY)
    {
        if(p->open_menu < 0) return false;

        /* Keys while a menu is open: Escape closes, arrows navigate, Enter picks. */
        if(e->key == 0x011B)  /* Escape */
        {
            p->open_menu = -1;
            draw_menu(p);
            return true;
        }

        if(e->key == 0x4B00)  /* Left */
        {
            p->open_menu = (p->open_menu + p->menu_bar.count - 1) % p->menu_bar.count;
            p->menu_selected = -1;
            draw_menu(p);
            return true;
        }

        if(e->key == 0x4D00)  /* Right */
        {
            p->open_menu = (p->open_menu + 1) % p->menu_bar.count;
            p->menu_selected = -1;
            draw_menu(p);
            return true;
        }

        if(e->key == 0x4800 || e->key == 0x5000)  /* Up / Down */
        {
            const sap_menu *m = &p->menu_bar.menus[p->open_menu];
            int step = e->key == 0x4800 ? -1 : 1;
            int from = p->menu_selected;

            for(int i = 1; i <= m->count; i++)
            {
                int at = ((from + step * i) % m->count + m->count) % m->count;
                if(m->items[at].label && m->items[at].enabled)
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
            const sap_menu *m = &p->menu_bar.menus[p->open_menu];
            int command = m->items[p->menu_selected].command;
            p->open_menu = -1;
            draw_menu(p);
            queue_menu_event(p, command, e->x, e->y);
            return true;
        }

        return true;  /* Other keys are consumed while a menu is open. */
    }

    if(e->kind == SAP_EVENT_MOUSE)
    {
        int title = sap_menubar_at(&p->menu_bar, e->x, e->y, p->screen_width);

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

        /* A menu is open. */
        const sap_menu *m = &p->menu_bar.menus[p->open_menu];
        int item = sap_menu_item_at(&p->menu_bar, p->open_menu, e->x, e->y, p->screen_width);

        if(item >= 0 && (!m->items[item].label || !m->items[item].enabled)) item = -1;

        if(is_press) p->menu_pressed = true;

        if(title >= 0 && title != p->open_menu && is_press)
        {
            /* Touching another title opens its menu. */
            p->open_menu = title;
            p->menu_selected = -1;
            draw_menu(p);
            return true;
        }

        if(is_release && item >= 0 && p->menu_pressed)
        {
            /* A pick: send SAP_EVENT_MENU to the program. */
            int command = m->items[item].command;
            p->open_menu = -1;
            draw_menu(p);
            queue_menu_event(p, command, e->x, e->y);
            return true;
        }

        if(is_press && item < 0 && title < 0)
        {
            /* Click outside: close the menu. */
            p->open_menu = -1;
            draw_menu(p);
            return true;
        }

        if(item != p->menu_selected && item >= 0)
        {
            p->menu_selected = item;
            draw_menu(p);
            return true;
        }

        return true;  /* Mouse events are consumed while a menu is open. */
    }

    return false;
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

            /* Replace any menubar already registered. */
            if(p->menu_bar_set) free_menubar(&p->menu_bar);

            if(!read_menubar(p, &p->menu_bar, pl.count, pl.right))
            {
                free_menubar(&p->menu_bar);
                p->menu_bar_set = false;
                answer(p, -1, NULL, 0);
                return true;
            }

            p->menu_bar_set = true;
            p->open_menu    = -1;
            draw_menu(p);
            answer(p, 0, NULL, 0);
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

    if(p.menu_bar_set) free_menubar(&p.menu_bar);
    if(p.program_events) sap_event_queue_free(p.program_events);
    if(p.hw_events) sap_event_queue_free(p.hw_events);

    return 0;
}
