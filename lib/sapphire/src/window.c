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

#include <sapphire/window.h>

/* TODO(D402): move MAXVIEW's window and input code here, under Sapphire's names. */

struct sap_window
{
    int unused;
};

sap_window *sap_window_create(sap_handle *h, sap_rect r, const char *title)
{
    (void)h; (void)r; (void)title;
    return 0;
}

void sap_window_destroy(sap_handle *h, sap_window *w)
{
    (void)h; (void)w;
}

void sap_window_show(sap_handle *h, sap_window *w, bool show)
{
    (void)h; (void)w; (void)show;
}

void sap_window_top(sap_handle *h, sap_window *w)
{
    (void)h; (void)w;
}

void sap_window_move(sap_handle *h, sap_window *w, int x, int y)
{
    (void)h; (void)w; (void)x; (void)y;
}

void sap_window_size(sap_handle *h, sap_window *w, int width, int height)
{
    (void)h; (void)w; (void)width; (void)height;
}

void sap_window_set_title(sap_handle *h, sap_window *w, const char *title)
{
    (void)h; (void)w; (void)title;
}

void sap_window_set_info(sap_handle *h, sap_window *w, const char *info)
{
    (void)h; (void)w; (void)info;
}

void sap_window_set_close(sap_handle *h, sap_window *w, bool close)
{
    (void)h; (void)w; (void)close;
}

void sap_window_set_size(sap_handle *h, sap_window *w, bool size)
{
    (void)h; (void)w; (void)size;
}

void sap_window_set_vscroll(sap_handle *h, sap_window *w, sap_scroll scroll)
{
    (void)h; (void)w; (void)scroll;
}

void sap_window_set_hscroll(sap_handle *h, sap_window *w, sap_scroll scroll)
{
    (void)h; (void)w; (void)scroll;
}

sap_rect sap_window_content(sap_handle *h, sap_window *w)
{
    (void)h; (void)w;
    sap_rect r = {0, 0, 0, 0};
    return r;
}

sap_window_part sap_window_part_at(sap_handle *h, sap_window *w, int x, int y)
{
    (void)h; (void)w; (void)x; (void)y;
    return SAP_PART_NONE;
}

void sap_event_wait(sap_handle *h, sap_event *e, unsigned milliseconds)
{
    (void)h; (void)milliseconds;
    if(e)
        e->kind = SAP_EVENT_NONE;
}

void sap_event_timer(sap_handle *h, int timer_id, unsigned milliseconds)
{
    (void)h; (void)timer_id; (void)milliseconds;
}

void sap_event_send(sap_handle *h, sap_handle *to, const void *data, int size)
{
    (void)h; (void)to; (void)data; (void)size;
}
