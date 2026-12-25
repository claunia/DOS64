// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file window.c
 * @brief Sapphire's windows and events: windows with their parts, the desktop, and one wait for every event.
 *
 * Grown from MAXVIEW's ui.c and input.c (D402). The components live in SAPPHIRE.EXE, the host.
 */

#include <stdlib.h>
#include <string.h>

#include "sap_window.h"

/* TODO(D402): move MAXVIEW's window and input code here, under Sapphire's names. */

struct sap_window
{
    sap_rect      r;
    char         *title;
    char         *info;
    bool          visible;
    bool          close, size;
    bool          vbar, hbar;
    sap_scroll    v, h;
    sap_window   *next;
};

static sap_window *windows = NULL;

sap_window *sap_window_create(sap_rect r, const char *title)
{
    sap_window *w = calloc(1, sizeof(sap_window));

    if(!w) return NULL;

    w->r = r;
    if(title)
    {
        w->title = malloc(strlen(title) + 1);
        if(w->title) strcpy(w->title, title);
    }
    w->visible = false;
    w->next    = windows;
    windows    = w;

    return w;
}

void sap_window_destroy(sap_window *w)
{
    if(!w) return;

    sap_window **at = &windows;

    while(*at && *at != w) at = &(*at)->next;

    if(*at) *at = w->next;

    free(w->title);
    free(w->info);
    free(w);
}

void sap_window_show(sap_window *w, bool show)
{
    if(w) w->visible = show;
}

void sap_window_top(sap_window *w)
{
    (void)w;
    /* TODO(D402): move to the top of the z-order. */
}

void sap_window_move(sap_window *w, int x, int y)
{
    if(w)
    {
        w->r.x = x;
        w->r.y = y;
    }
}

void sap_window_size(sap_window *w, int width, int height)
{
    if(w)
    {
        w->r.w = width;
        w->r.h = height;
    }
}

void sap_window_set_title(sap_window *w, const char *title)
{
    if(!w) return;

    free(w->title);
    w->title = NULL;

    if(title)
    {
        w->title = malloc(strlen(title) + 1);
        if(w->title) strcpy(w->title, title);
    }
}

void sap_window_set_info(sap_window *w, const char *info)
{
    if(!w) return;

    free(w->info);
    w->info = NULL;

    if(info)
    {
        w->info = malloc(strlen(info) + 1);
        if(w->info) strcpy(w->info, info);
    }
}

void sap_window_set_close(sap_window *w, bool close)
{
    if(w) w->close = close;
}

void sap_window_set_size(sap_window *w, bool size)
{
    if(w) w->size = size;
}

void sap_window_set_vscroll(sap_window *w, sap_scroll scroll)
{
    if(w)
    {
        w->vbar = true;
        w->v    = scroll;
    }
}

void sap_window_set_hscroll(sap_window *w, sap_scroll scroll)
{
    if(w)
    {
        w->hbar = true;
        w->h    = scroll;
    }
}

sap_rect sap_window_content(const sap_window *w)
{
    sap_rect r = {0, 0, 0, 0};

    if(!w) return r;

    /* TODO(D402): subtract the title bar, info line, scroll bars and frame, as MAXVIEW's ui_window_content did. */
    r.x = 2;
    r.y = 18;
    r.w = w->r.w - 4;
    r.h = w->r.h - 20;

    return r;
}

sap_window_part sap_window_part_at(const sap_window *w, int x, int y)
{
    (void)w; (void)x; (void)y;
    /* TODO(D402): hit-test the parts, as MAXVIEW's ui_window_part did. */
    return SAP_PART_NONE;
}

int sap_window_slider_first(int track, sap_scroll s, int start)
{
    /* TODO(D402): as MAXVIEW's ui_slider_first did. */
    (void)track; (void)s; (void)start;
    return 0;
}

void sap_window_slider(int track, sap_scroll s, int *start, int *length)
{
    /* TODO(D402): as MAXVIEW's ui_slider did. */
    (void)track; (void)s;
    if(start) *start = 0;
    if(length) *length = 0;
}

// ----- Event queue (portable: double-click detection, press/release tracking)

#define SAP_DOUBLE_NEAR 4  ///< Pixels a second press may be from the first to make a double click.
#define SAP_EVENT_QUEUE_SIZE 16

struct sap_event_queue
{
    sap_event events[SAP_EVENT_QUEUE_SIZE];
    int       count, next;
    unsigned  double_click_ms;
    int64_t   last_press;   ///< When the last press that may start a double click came, in milliseconds.
    int       press_x, press_y;
    bool      down;         ///< The left button, as the events given out have it.
    int       last_x, last_y;
};

sap_event_queue *sap_event_queue_new(void)
{
    sap_event_queue *q = calloc(1, sizeof(sap_event_queue));

    if(!q) return NULL;

    q->double_click_ms = 400;
    q->last_press      = -100000;
    q->last_x          = -1;
    q->last_y          = -1;

    return q;
}

void sap_event_queue_free(sap_event_queue *q)
{
    free(q);
}

void sap_event_queue_double_click(sap_event_queue *q, unsigned milliseconds)
{
    if(q) q->double_click_ms = milliseconds;
}

/** Pushes an event onto the queue, if there is room. */
static void queue_push(sap_event_queue *q, sap_event e)
{
    if(q->count >= SAP_EVENT_QUEUE_SIZE) return;

    q->events[q->count++] = e;
}

void sap_event_queue_key(sap_event_queue *q, uint16_t key, uint8_t modifiers, int x, int y)
{
    if(!q) return;

    queue_push(q, (sap_event){.kind = SAP_EVENT_KEY, .x = x, .y = y, .key = key, .modifiers = modifiers});
}

void sap_event_queue_push(sap_event_queue *q, const sap_event *e)
{
    if(!q || !e) return;

    queue_push(q, *e);
}

void sap_event_queue_press(sap_event_queue *q, int x, int y, uint8_t buttons, uint8_t modifiers, int64_t now)
{
    if(!q) return;

    sap_event e = {.kind = SAP_EVENT_MOUSE, .x = x, .y = y, .buttons = buttons, .modifiers = modifiers};

    /* A press soon after the last one near it is a double click. */
    if(now - q->last_press < (int64_t)q->double_click_ms && abs(x - q->press_x) <= SAP_DOUBLE_NEAR &&
       abs(y - q->press_y) <= SAP_DOUBLE_NEAR)
    {
        /* A double click ends the pair: a third press starts another. */
        q->last_press = -100000;
        /* Mark it as a double click by setting the high bit of the key field, which is unused for mouse events. */
        e.key = 0x8000;
    }
    else
    {
        q->last_press = now;
    }

    q->press_x = x;
    q->press_y = y;
    q->down    = true;

    queue_push(q, e);
}

void sap_event_queue_release(sap_event_queue *q, int x, int y, uint8_t buttons, uint8_t modifiers)
{
    if(!q) return;

    q->down = false;

    queue_push(q, (sap_event){.kind = SAP_EVENT_MOUSE, .x = x, .y = y, .buttons = buttons, .modifiers = modifiers});
}

void sap_event_queue_move(sap_event_queue *q, int x, int y, uint8_t buttons, uint8_t modifiers)
{
    if(!q) return;

    if(x == q->last_x && y == q->last_y) return;

    q->last_x = x;
    q->last_y = y;

    queue_push(q, (sap_event){.kind = SAP_EVENT_MOUSE, .x = x, .y = y, .buttons = buttons, .modifiers = modifiers});
}

void sap_event_queue_next(sap_event_queue *q, sap_event *e)
{
    if(!q || !e) return;

    if(q->next < q->count)
    {
        *e = q->events[q->next++];

        if(q->next >= q->count) q->count = q->next = 0;

        return;
    }

    e->kind = SAP_EVENT_NONE;
}

bool sap_event_queue_empty(const sap_event_queue *q)
{
    return !q || q->next >= q->count;
}
