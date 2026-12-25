// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file sapphire.c
 * @brief Sapphire's bindings: the small library programs link, which reaches the host, SAPPHIRE.EXE, over
 * in-process pipes (D253, D343, D402).
 *
 * Every call marshals its arguments into a request message on the request pipe and reads the answer from the
 * response pipe. The host carries the call out with the components of lib/sapphire. Programs never carry the
 * components.
 *
 * sap_init() finds the host's pipes, which the host sets up before starting the program's coroutine; it returns
 * NULL when the host is not there (D343).
 */

#include <stdlib.h>
#include <string.h>

#include <dos64/pipe.h>

#include <sapphire/sapphire.h>

#include "../sap_protocol.h"

/** The colours, as the components define them; the bindings give them to programs. */
const sap_colour SAP_BLACK         = {0x00, 0x00, 0x00, 0xFF};
const sap_colour SAP_BLUE          = {0x00, 0x00, 0xAA, 0xFF};
const sap_colour SAP_GREEN         = {0x00, 0xAA, 0x00, 0xFF};
const sap_colour SAP_CYAN          = {0x00, 0xAA, 0xAA, 0xFF};
const sap_colour SAP_RED           = {0xAA, 0x00, 0x00, 0xFF};
const sap_colour SAP_MAGENTA       = {0xAA, 0x00, 0xAA, 0xFF};
const sap_colour SAP_BROWN         = {0xAA, 0x55, 0x00, 0xFF};
const sap_colour SAP_LIGHT_GRAY    = {0xAA, 0xAA, 0xAA, 0xFF};
const sap_colour SAP_DARK_GRAY     = {0x55, 0x55, 0x55, 0xFF};
const sap_colour SAP_LIGHT_BLUE    = {0x55, 0x55, 0xFF, 0xFF};
const sap_colour SAP_LIGHT_GREEN   = {0x55, 0xFF, 0x55, 0xFF};
const sap_colour SAP_LIGHT_CYAN    = {0x55, 0xFF, 0xFF, 0xFF};
const sap_colour SAP_LIGHT_RED     = {0xFF, 0x55, 0x55, 0xFF};
const sap_colour SAP_LIGHT_MAGENTA = {0xFF, 0x55, 0xFF, 0xFF};
const sap_colour SAP_YELLOW        = {0xFF, 0xFF, 0x55, 0xFF};
const sap_colour SAP_WHITE         = {0xFF, 0xFF, 0xFF, 0xFF};

struct sap_handle
{
    dos64_pipe *request;   ///< To the host.
    dos64_pipe *response;  ///< From the host.
};

/** The host's pipes, which it sets before starting a program's coroutine; NULL when the host is not there. */
extern dos64_pipe *sap_host_request_pipe;
extern dos64_pipe *sap_host_response_pipe;

/** Writes a request header and payload, then reads the answer header. Returns the answer's result. */
static int64_t call(sap_handle *h, uint32_t function, const void *payload, uint32_t payload_size, void *answer,
                    uint32_t *answer_size)
{
    sap_msg_request_header req = {function, payload_size};
    sap_msg_answer_header  ans;

    if(dos64_pipe_write(h->request, &req, sizeof(req)) != (int64_t)sizeof(req)) return -1;

    if(payload_size && dos64_pipe_write(h->request, payload, payload_size) != (int64_t)payload_size) return -1;

    if(dos64_pipe_read_all(h->response, &ans, sizeof(ans)) != (int64_t)sizeof(ans)) return -1;

    if(answer && answer_size && ans.payload_size)
    {
        uint32_t take = ans.payload_size < *answer_size ? ans.payload_size : *answer_size;

        if(dos64_pipe_read_all(h->response, answer, take) != (int64_t)take) return -1;

        *answer_size = take;

        /* Drain any rest. */
        if(ans.payload_size > take)
        {
            uint8_t dump[256];
            uint32_t left = ans.payload_size - take;

            while(left)
            {
                uint32_t n = left < sizeof(dump) ? left : sizeof(dump);
                if(dos64_pipe_read_all(h->response, dump, n) != (int64_t)n) return -1;
                left -= n;
            }
        }
    }
    else if(ans.payload_size)
    {
        /* Drain the payload nobody asked for. */
        uint8_t dump[256];
        uint32_t left = ans.payload_size;

        while(left)
        {
            uint32_t n = left < sizeof(dump) ? left : sizeof(dump);
            if(dos64_pipe_read_all(h->response, dump, n) != (int64_t)n) return -1;
            left -= n;
        }
    }

    return ans.result;
}

sap_handle *sap_init(void)
{
    if(!sap_host_request_pipe || !sap_host_response_pipe) return NULL;

    sap_handle *h = calloc(1, sizeof(sap_handle));

    if(!h) return NULL;

    h->request  = sap_host_request_pipe;
    h->response = sap_host_response_pipe;

    return h;
}

void sap_exit(sap_handle *h)
{
    if(!h) return;

    call(h, SAP_MSG_EXIT, NULL, 0, NULL, NULL);
    free(h);
}

sap_surface *sap_draw_screen(sap_handle *h)
{
    /* TODO(D402): ask the host for the screen surface's handle. */
    (void)h;
    return NULL;
}

sap_rect sap_rect_intersect(sap_rect a, sap_rect b)
{
    int left = a.x > b.x ? a.x : b.x, top = a.y > b.y ? a.y : b.y;
    int right = a.x + a.w < b.x + b.w ? a.x + a.w : b.x + b.w, bottom = a.y + a.h < b.y + b.h ? a.y + a.h : b.y + b.h;

    if(right <= left || bottom <= top) return (sap_rect){left, top, 0, 0};

    return (sap_rect){left, top, right - left, bottom - top};
}

bool sap_rect_contains(sap_rect r, int x, int y) { return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h; }

void sap_draw_clip(sap_handle *h, sap_surface *s, sap_rect r)
{
    sap_msg_draw_rect_payload p = {{r.x, r.y, r.w, r.h}, 0, {0, 0, 0, 0}};
    call(h, SAP_MSG_DRAW_CLIP, &p, sizeof(p), NULL, NULL);
    (void)s;
}

void sap_draw_unclip(sap_handle *h, sap_surface *s)
{
    call(h, SAP_MSG_DRAW_UNCLIP, NULL, 0, NULL, NULL);
    (void)s;
}

void sap_draw_pixel(sap_handle *h, sap_surface *s, int x, int y, sap_colour colour)
{
    sap_msg_draw_line_payload p = {x, y, 0, {colour.r, colour.g, colour.b, colour.a}};
    call(h, SAP_MSG_DRAW_PIXEL, &p, sizeof(p), NULL, NULL);
    (void)s;
}

void sap_draw_fill(sap_handle *h, sap_surface *s, sap_rect r, sap_colour colour)
{
    sap_msg_draw_rect_payload p = {{r.x, r.y, r.w, r.h}, 0, {colour.r, colour.g, colour.b, colour.a}};
    call(h, SAP_MSG_DRAW_FILL, &p, sizeof(p), NULL, NULL);
    (void)s;
}

void sap_draw_hline(sap_handle *h, sap_surface *s, int x, int y, int w, sap_colour colour)
{
    sap_msg_draw_line_payload p = {x, y, w, {colour.r, colour.g, colour.b, colour.a}};
    call(h, SAP_MSG_DRAW_HLINE, &p, sizeof(p), NULL, NULL);
    (void)s;
}

void sap_draw_vline(sap_handle *h, sap_surface *s, int x, int y, int height, sap_colour colour)
{
    sap_msg_draw_line_payload p = {x, y, height, {colour.r, colour.g, colour.b, colour.a}};
    call(h, SAP_MSG_DRAW_VLINE, &p, sizeof(p), NULL, NULL);
    (void)s;
}

void sap_draw_frame(sap_handle *h, sap_surface *s, sap_rect r, int thickness, sap_colour colour)
{
    sap_msg_draw_rect_payload p = {{r.x, r.y, r.w, r.h}, thickness, {colour.r, colour.g, colour.b, colour.a}};
    call(h, SAP_MSG_DRAW_FRAME, &p, sizeof(p), NULL, NULL);
    (void)s;
}

void sap_draw_line(sap_handle *h, sap_surface *s, int x0, int y0, int x1, int y1, sap_colour colour)
{
    sap_msg_draw_line_to_payload p = {x0, y0, x1, y1, {colour.r, colour.g, colour.b, colour.a}};
    call(h, SAP_MSG_DRAW_LINE, &p, sizeof(p), NULL, NULL);
    (void)s;
}

void sap_draw_round_box(sap_handle *h, sap_surface *s, sap_rect r, int radius, sap_colour colour)
{
    (void)h; (void)s; (void)r; (void)radius; (void)colour;
    /* TODO(D402). */
}

void sap_draw_disc(sap_handle *h, sap_surface *s, int cx, int cy, int r, sap_colour colour)
{
    (void)h; (void)s; (void)cx; (void)cy; (void)r; (void)colour;
    /* TODO(D402). */
}

void sap_draw_circle(sap_handle *h, sap_surface *s, int cx, int cy, int r, sap_colour colour)
{
    (void)h; (void)s; (void)cx; (void)cy; (void)r; (void)colour;
    /* TODO(D402). */
}

void sap_draw_ellipse(sap_handle *h, sap_surface *s, sap_rect r, sap_colour colour)
{
    (void)h; (void)s; (void)r; (void)colour;
    /* TODO(D402). */
}

void sap_draw_polygon(sap_handle *h, sap_surface *s, const sap_point *points, int count, sap_colour colour)
{
    (void)h; (void)s; (void)points; (void)count; (void)colour;
    /* TODO(D402). */
}

void sap_draw_polyline(sap_handle *h, sap_surface *s, const sap_point *points, int count, sap_colour colour)
{
    (void)h; (void)s; (void)points; (void)count; (void)colour;
    /* TODO(D402). */
}

void sap_draw_invert(sap_handle *h, sap_surface *s, sap_rect r)
{
    sap_msg_draw_rect_payload p = {{r.x, r.y, r.w, r.h}, 0, {0, 0, 0, 0}};
    call(h, SAP_MSG_DRAW_INVERT, &p, sizeof(p), NULL, NULL);
    (void)s;
}

sap_bitmap *sap_draw_bitmap_new(sap_handle *h, int w, int height)
{
    sap_msg_bitmap_new_payload p = {w, height};
    int64_t result = call(h, SAP_MSG_DRAW_BITMAP_NEW, &p, sizeof(p), NULL, NULL);
    return (sap_bitmap *)(intptr_t)result;
}

void sap_draw_bitmap_free(sap_handle *h, sap_bitmap *b)
{
    uint32_t handle = (uint32_t)(intptr_t)b;
    call(h, SAP_MSG_DRAW_BITMAP_FREE, &handle, sizeof(handle), NULL, NULL);
}

void sap_draw_copy(sap_handle *h, sap_surface *to, int x, int y, sap_surface *from, sap_rect r)
{
    (void)h; (void)to; (void)x; (void)y; (void)from; (void)r;
    /* TODO(D402). */
}

int sap_draw_text(sap_handle *h, sap_surface *s, sap_font *font, int x, int y, const char *text, size_t length,
                  sap_colour foreground, sap_colour background)
{
    (void)h; (void)s; (void)font; (void)x; (void)y; (void)text; (void)length; (void)foreground; (void)background;
    /* TODO(D402). */
    return x;
}

void sap_draw_text_measure(sap_handle *h, sap_font *font, const char *text, size_t length, int *w, int *height)
{
    (void)h; (void)font; (void)text; (void)length;
    if(w) *w = 0;
    if(height) *height = 0;
}

void sap_draw_flush(sap_handle *h, sap_rect r)
{
    sap_msg_draw_flush_payload p = {{r.x, r.y, r.w, r.h}};
    call(h, SAP_MSG_DRAW_FLUSH, &p, sizeof(p), NULL, NULL);
}

// ----- Windows and events

sap_window *sap_window_create(sap_handle *h, sap_rect r, const char *title)
{
    (void)h; (void)r; (void)title;
    /* TODO(D402). */
    return NULL;
}

void sap_window_destroy(sap_handle *h, sap_window *w)
{
    (void)h; (void)w;
    /* TODO(D402). */
}

void sap_window_show(sap_handle *h, sap_window *w, bool show)
{
    (void)h; (void)w; (void)show;
    /* TODO(D402). */
}

void sap_window_top(sap_handle *h, sap_window *w)
{
    (void)h; (void)w;
    /* TODO(D402). */
}

void sap_window_move(sap_handle *h, sap_window *w, int x, int y)
{
    (void)h; (void)w; (void)x; (void)y;
    /* TODO(D402). */
}

void sap_window_size(sap_handle *h, sap_window *w, int width, int height)
{
    (void)h; (void)w; (void)width; (void)height;
    /* TODO(D402). */
}

void sap_window_set_title(sap_handle *h, sap_window *w, const char *title)
{
    (void)h; (void)w; (void)title;
    /* TODO(D402). */
}

sap_rect sap_window_content(sap_handle *h, sap_window *w)
{
    (void)h; (void)w;
    sap_rect r = {0, 0, 0, 0};
    return r;
}

void sap_event_wait(sap_handle *h, sap_event *e, unsigned milliseconds)
{
    (void)h; (void)milliseconds;
    if(e) e->kind = SAP_EVENT_NONE;
    /* TODO(D402). */
}

void sap_event_timer(sap_handle *h, int timer_id, unsigned milliseconds)
{
    (void)h; (void)timer_id; (void)milliseconds;
    /* TODO(D402). */
}

// ----- Controls

int sap_menu_run(sap_handle *h, sap_window *w, const sap_menubar *bar, int menu, bool by_mouse)
{
    (void)h; (void)w; (void)bar; (void)menu; (void)by_mouse;
    return 0;
}

int sap_dialog_run(sap_handle *h, int resource_id)
{
    (void)h; (void)resource_id;
    return -1;
}

int sap_dialog_alert(sap_handle *h, int icon, const char *text, const char *buttons, int default_button)
{
    (void)h; (void)icon; (void)text; (void)buttons; (void)default_button;
    return -1;
}

// ----- Resources

const char *sap_resource_string(sap_handle *h, int table_id, int string_id)
{
    (void)h; (void)table_id; (void)string_id;
    return NULL;
}

const void *sap_resource_data(sap_handle *h, sap_resource_type type, int number, size_t *size)
{
    (void)h; (void)type; (void)number;
    if(size) *size = 0;
    return NULL;
}

sap_font *sap_resource_font(sap_handle *h, int resource_id)
{
    (void)h; (void)resource_id;
    return NULL;
}

void sap_resource_font_free(sap_handle *h, sap_font *f)
{
    (void)h; (void)f;
}

sap_bitmap *sap_resource_image(sap_handle *h, int resource_id)
{
    (void)h; (void)resource_id;
    return NULL;
}

sap_bitmap *sap_resource_icon(sap_handle *h, int icon_id, int width, int height)
{
    (void)h; (void)icon_id; (void)width; (void)height;
    return NULL;
}
