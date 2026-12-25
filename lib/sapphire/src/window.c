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

#include <sapphire/window.h>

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
