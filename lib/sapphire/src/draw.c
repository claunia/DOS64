// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file draw.c
 * @brief Sapphire's drawing: surfaces, pixels, lines, shapes, fills, bitmaps, text, clipping, the writing modes.
 *
 * Grown from MAXVIEW's gfx.c (D402). The components live in SAPPHIRE.EXE, the host; this file is compiled into the
 * host, never into a program.
 */

#include <sapphire/draw.h>

/* TODO(D402): move MAXVIEW's gfx.c here, under Sapphire's names, extended to true colour and the display's
 * resolution (D269). */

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
    int unused;
};

struct sap_surface
{
    int unused;
};

struct sap_bitmap
{
    int unused;
};

struct sap_font
{
    int unused;
};

sap_handle *sap_init(void)
{
    /* TODO(D402): connect to the host over the in-process pipe (D253). */
    return 0;
}

void sap_exit(sap_handle *h)
{
    (void)h;
}

sap_surface *sap_draw_screen(sap_handle *h)
{
    (void)h;
    return 0;
}

sap_rect sap_rect_intersect(sap_rect a, sap_rect b)
{
    sap_rect r = {0, 0, 0, 0};
    int      x1 = a.x > b.x ? a.x : b.x;
    int      y1 = a.y > b.y ? a.y : b.y;
    int      x2 = (a.x + a.w) < (b.x + b.w) ? (a.x + a.w) : (b.x + b.w);
    int      y2 = (a.y + a.h) < (b.y + b.h) ? (a.y + a.h) : (b.y + b.h);
    if(x2 > x1 && y2 > y1)
    {
        r.x = x1;
        r.y = y1;
        r.w = x2 - x1;
        r.h = y2 - y1;
    }
    return r;
}

bool sap_rect_contains(sap_rect r, int x, int y)
{
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

void sap_draw_clip(sap_handle *h, sap_surface *s, sap_rect r)
{
    (void)h; (void)s; (void)r;
}

void sap_draw_unclip(sap_handle *h, sap_surface *s)
{
    (void)h; (void)s;
}

void sap_draw_write_mode(sap_handle *h, sap_surface *s, sap_write_mode mode)
{
    (void)h; (void)s; (void)mode;
}

void sap_draw_pixel(sap_handle *h, sap_surface *s, int x, int y, sap_colour colour)
{
    (void)h; (void)s; (void)x; (void)y; (void)colour;
}

void sap_draw_fill(sap_handle *h, sap_surface *s, sap_rect r, sap_colour colour)
{
    (void)h; (void)s; (void)r; (void)colour;
}

void sap_draw_hline(sap_handle *h, sap_surface *s, int x, int y, int w, sap_colour colour)
{
    (void)h; (void)s; (void)x; (void)y; (void)w; (void)colour;
}

void sap_draw_vline(sap_handle *h, sap_surface *s, int x, int y, int height, sap_colour colour)
{
    (void)h; (void)s; (void)x; (void)y; (void)height; (void)colour;
}

void sap_draw_frame(sap_handle *h, sap_surface *s, sap_rect r, int thickness, sap_colour colour)
{
    (void)h; (void)s; (void)r; (void)thickness; (void)colour;
}

void sap_draw_line(sap_handle *h, sap_surface *s, int x0, int y0, int x1, int y1, sap_colour colour)
{
    (void)h; (void)s; (void)x0; (void)y0; (void)x1; (void)y1; (void)colour;
}

void sap_draw_round_box(sap_handle *h, sap_surface *s, sap_rect r, int radius, sap_colour colour)
{
    (void)h; (void)s; (void)r; (void)radius; (void)colour;
}

void sap_draw_disc(sap_handle *h, sap_surface *s, int cx, int cy, int r, sap_colour colour)
{
    (void)h; (void)s; (void)cx; (void)cy; (void)r; (void)colour;
}

void sap_draw_circle(sap_handle *h, sap_surface *s, int cx, int cy, int r, sap_colour colour)
{
    (void)h; (void)s; (void)cx; (void)cy; (void)r; (void)colour;
}

void sap_draw_ellipse(sap_handle *h, sap_surface *s, sap_rect r, sap_colour colour)
{
    (void)h; (void)s; (void)r; (void)colour;
}

void sap_draw_pie(sap_handle *h, sap_surface *s, sap_rect r, int start, int end, sap_colour colour)
{
    (void)h; (void)s; (void)r; (void)start; (void)end; (void)colour;
}

void sap_draw_arc(sap_handle *h, sap_surface *s, sap_rect r, int start, int end, sap_colour colour)
{
    (void)h; (void)s; (void)r; (void)start; (void)end; (void)colour;
}

void sap_draw_polygon(sap_handle *h, sap_surface *s, const sap_point *points, int count, sap_colour colour)
{
    (void)h; (void)s; (void)points; (void)count; (void)colour;
}

void sap_draw_polyline(sap_handle *h, sap_surface *s, const sap_point *points, int count, sap_colour colour)
{
    (void)h; (void)s; (void)points; (void)count; (void)colour;
}

void sap_draw_flood_fill(sap_handle *h, sap_surface *s, int x, int y, sap_colour colour, sap_colour border)
{
    (void)h; (void)s; (void)x; (void)y; (void)colour; (void)border;
}

sap_bitmap *sap_draw_bitmap_new(sap_handle *h, int w, int height)
{
    (void)h; (void)w; (void)height;
    return 0;
}

void sap_draw_bitmap_free(sap_handle *h, sap_bitmap *b)
{
    (void)h; (void)b;
}

void sap_draw_copy(sap_handle *h, sap_surface *to, int x, int y, sap_surface *from, sap_rect r)
{
    (void)h; (void)to; (void)x; (void)y; (void)from; (void)r;
}

int sap_draw_text(sap_handle *h, sap_surface *s, sap_font *font, int x, int y, const char *text, size_t length,
                  sap_colour foreground, sap_colour background)
{
    (void)h; (void)s; (void)font; (void)x; (void)y; (void)text; (void)length; (void)foreground; (void)background;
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
    (void)h; (void)r;
}
