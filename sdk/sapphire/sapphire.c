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
 * @brief Sapphire's bindings: the small library programs link, which reaches the host, SAPPHIRE.EXE, through the
 * function table the host passed to the program's entry point (D343, D402, D403).
 *
 * Every call goes through the sap_host_api table: the bindings pass the host's context pointer and the call's
 * arguments, and the host carries the call out with the components of lib/sapphire. One thread, one address space,
 * no pipes. Programs never carry the components.
 *
 * sap_init() takes the table the host passed to the entry point; it returns NULL when the host is not there (D343).
 */

#include <stdlib.h>
#include <string.h>

#include <sapphire/sapphire.h>
#include <sapphire/control.h>
#include <sapphire/theme.h>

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

/** The common patterns. */
const sap_pattern SAP_PATTERN_SOLID = {{0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}};
const sap_pattern SAP_PATTERN_HALF  = {{0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55}};

struct sap_handle
{
    const sap_host_api *api;     ///< The host's function table.
    sap_surface        *screen;  ///< The screen's surface, once it was asked for.
};

/** Before a drawing call on the surface @p s: when it is not the screen's, tells the host to draw on it, and
 *  returns true, for target_end() after the call. Drawing on the screen, which is nearly all of it, costs a
 *  comparison. */
static bool target_begin(sap_handle *h, sap_surface *s)
{
    if(!s || !h->api->draw_target) return false;

    if(!h->screen && h->api->draw_screen) h->screen = h->api->draw_screen(h->api->ctx);

    if(s == h->screen) return false;

    h->api->draw_target(h->api->ctx, s);

    return true;
}

/** After a drawing call for which target_begin() returned true: the host draws on the screen again, as its own
 *  drawing, menus and dialogs, expects. */
static void target_end(sap_handle *h) { h->api->draw_target(h->api->ctx, NULL); }

sap_handle *sap_init(const sap_host_api *api)
{
    if(!api) return NULL;

    sap_handle *h = calloc(1, sizeof(sap_handle));

    if(!h) return NULL;

    h->api = api;

    return h;
}

void sap_exit(sap_handle *h)
{
    if(!h) return;
    free(h);
}

int sap_exec(sap_handle *h, const char *path)
{
    if(!h || !h->api->exec || !path) return -1;
    return h->api->exec(h->api->ctx, path);
}

int sap_exec_wait(sap_handle *h, const char *path)
{
    if(!h || !h->api->exec_wait || !path) return -1;
    return h->api->exec_wait(h->api->ctx, path);
}

int64_t sap_exec_dos(sap_handle *h, const char *path, const char *command_line, const char *prompt)
{
    if(!h || !h->api->exec_dos || !path) return -1;
    return h->api->exec_dos(h->api->ctx, path, command_line, prompt);
}

void sap_desktop_redraw(sap_handle *h)
{
    if(!h || !h->api->desktop_redraw) return;
    h->api->desktop_redraw(h->api->ctx);
}

void sap_menu_set_hover(sap_handle *h, bool on)
{
    if(!h || !h->api->menu_hover) return;
    h->api->menu_hover(h->api->ctx, on);
}

void sap_pointer_shape(sap_handle *h, int shape)
{
    if(!h || !h->api->pointer_shape) return;
    h->api->pointer_shape(h->api->ctx, shape);
}

void sap_pointer_custom(sap_handle *h, int hot_x, int hot_y, const uint16_t *masks)
{
    if(!h || !h->api->pointer_custom || !masks) return;
    h->api->pointer_custom(h->api->ctx, hot_x, hot_y, masks);
}

sap_surface *sap_draw_screen(sap_handle *h)
{
    if(!h || !h->api->draw_screen) return NULL;
    return h->api->draw_screen(h->api->ctx);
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
    if(!h || !h->api->draw_clip) return;
    bool off = target_begin(h, s);
    h->api->draw_clip(h->api->ctx, r);
    if(off) target_end(h);
}

void sap_draw_unclip(sap_handle *h, sap_surface *s)
{
    if(!h || !h->api->draw_unclip) return;
    bool off = target_begin(h, s);
    h->api->draw_unclip(h->api->ctx);
    if(off) target_end(h);
}

void sap_draw_pixel(sap_handle *h, sap_surface *s, int x, int y, sap_colour colour)
{
    if(!h || !h->api->draw_pixel) return;
    bool off = target_begin(h, s);
    h->api->draw_pixel(h->api->ctx, x, y, colour);
    if(off) target_end(h);
}

void sap_draw_fill(sap_handle *h, sap_surface *s, sap_rect r, sap_colour colour)
{
    if(!h || !h->api->draw_fill) return;
    bool off = target_begin(h, s);
    h->api->draw_fill(h->api->ctx, r, colour);
    if(off) target_end(h);
}

void sap_draw_hline(sap_handle *h, sap_surface *s, int x, int y, int w, sap_colour colour)
{
    if(!h || !h->api->draw_hline) return;
    bool off = target_begin(h, s);
    h->api->draw_hline(h->api->ctx, x, y, w, colour);
    if(off) target_end(h);
}

void sap_draw_vline(sap_handle *h, sap_surface *s, int x, int y, int height, sap_colour colour)
{
    if(!h || !h->api->draw_vline) return;
    bool off = target_begin(h, s);
    h->api->draw_vline(h->api->ctx, x, y, height, colour);
    if(off) target_end(h);
}

void sap_draw_frame(sap_handle *h, sap_surface *s, sap_rect r, int thickness, sap_colour colour)
{
    if(!h || !h->api->draw_frame) return;
    bool off = target_begin(h, s);
    h->api->draw_frame(h->api->ctx, r, thickness, colour);
    if(off) target_end(h);
}

void sap_draw_line(sap_handle *h, sap_surface *s, int x0, int y0, int x1, int y1, sap_colour colour)
{
    if(!h || !h->api->draw_line) return;
    bool off = target_begin(h, s);
    h->api->draw_line(h->api->ctx, x0, y0, x1, y1, colour);
    if(off) target_end(h);
}

void sap_draw_line_styled(sap_handle *h, sap_surface *s, int x0, int y0, int x1, int y1, sap_colour colour,
                          sap_line_style style, int width)
{
    if(!h) return;

    bool off = target_begin(h, s);

    /* A host without styled lines draws the line as it can: solid and one pixel wide. */
    if(h->api->draw_line_styled) h->api->draw_line_styled(h->api->ctx, x0, y0, x1, y1, colour, style, width);
    else if(h->api->draw_line) h->api->draw_line(h->api->ctx, x0, y0, x1, y1, colour);

    if(off) target_end(h);
}

void sap_draw_round_box(sap_handle *h, sap_surface *s, sap_rect r, int radius, sap_colour colour)
{
    if(!h || !h->api->draw_round_box) return;
    bool off = target_begin(h, s);
    h->api->draw_round_box(h->api->ctx, r, radius, colour);
    if(off) target_end(h);
}

void sap_draw_disc(sap_handle *h, sap_surface *s, int cx, int cy, int r, sap_colour colour)
{
    if(!h || !h->api->draw_disc) return;
    bool off = target_begin(h, s);
    h->api->draw_disc(h->api->ctx, cx, cy, r, colour);
    if(off) target_end(h);
}

void sap_draw_circle(sap_handle *h, sap_surface *s, int cx, int cy, int r, sap_colour colour)
{
    if(!h || !h->api->draw_circle) return;
    bool off = target_begin(h, s);
    h->api->draw_circle(h->api->ctx, cx, cy, r, colour);
    if(off) target_end(h);
}

void sap_draw_ellipse(sap_handle *h, sap_surface *s, sap_rect r, sap_colour colour)
{
    if(!h || !h->api->draw_ellipse) return;
    bool off = target_begin(h, s);
    h->api->draw_ellipse(h->api->ctx, r, colour);
    if(off) target_end(h);
}

void sap_draw_polygon(sap_handle *h, sap_surface *s, const sap_point *points, int count, sap_colour colour)
{
    if(!h || !h->api->draw_polygon) return;
    bool off = target_begin(h, s);
    h->api->draw_polygon(h->api->ctx, points, count, colour);
    if(off) target_end(h);
}

void sap_draw_polyline(sap_handle *h, sap_surface *s, const sap_point *points, int count, sap_colour colour)
{
    if(!h || !h->api->draw_polyline) return;
    bool off = target_begin(h, s);
    h->api->draw_polyline(h->api->ctx, points, count, colour);
    if(off) target_end(h);
}

void sap_draw_invert(sap_handle *h, sap_surface *s, sap_rect r)
{
    if(!h || !h->api->draw_invert) return;
    bool off = target_begin(h, s);
    h->api->draw_invert(h->api->ctx, r);
    if(off) target_end(h);
}

sap_bitmap *sap_draw_bitmap_new(sap_handle *h, int w, int height)
{
    if(!h || !h->api->draw_bitmap_new) return NULL;
    return h->api->draw_bitmap_new(h->api->ctx, w, height);
}

void sap_draw_bitmap_free(sap_handle *h, sap_bitmap *b)
{
    if(!h || !h->api->draw_bitmap_free) return;
    h->api->draw_bitmap_free(h->api->ctx, b);
}

sap_surface *sap_draw_bitmap_surface(sap_handle *h, sap_bitmap *b)
{
    if(!h || !h->api->draw_bitmap_surface) return NULL;
    return h->api->draw_bitmap_surface(h->api->ctx, b);
}

void sap_draw_copy(sap_handle *h, sap_surface *to, int x, int y, sap_surface *from, sap_rect r)
{
    if(!h) return;

    /* A host without the copy between surfaces has no surface but the screen's. */
    if(h->api->draw_copy_between) h->api->draw_copy_between(h->api->ctx, to, x, y, from, r);
    else if(h->api->draw_copy) h->api->draw_copy(h->api->ctx, x, y, r);
}

int sap_draw_text(sap_handle *h, sap_surface *s, sap_font *font, int x, int y, const char *text, size_t length,
                  sap_colour foreground, sap_colour background)
{
    if(!h || !h->api->draw_text) return x;
    bool off = target_begin(h, s);
    int result = h->api->draw_text(h->api->ctx, font, x, y, text, length, foreground, background);
    if(off) target_end(h);
    return result;
}

void sap_draw_text_measure(sap_handle *h, sap_font *font, const char *text, size_t length, int *w, int *height)
{
    if(!h || !h->api->draw_text_measure)
    {
        if(w) *w = 0;
        if(height) *height = 0;
        return;
    }
    h->api->draw_text_measure(h->api->ctx, font, text, length, w, height);
}

int sap_draw_text_ex(sap_handle *h, sap_surface *s, sap_font *font, int x, int y, const char *text,
                     size_t length, sap_colour foreground, sap_colour background, const sap_text_attr *attr)
{
    if(!h || !h->api->draw_text_ex) return x;
    bool off = target_begin(h, s);
    int result = h->api->draw_text_ex(h->api->ctx, font, x, y, text, length, foreground, background, attr);
    if(off) target_end(h);
    return result;
}

void sap_draw_text_measure_ex(sap_handle *h, sap_font *font, const char *text, size_t length, int *w,
                              int *height, const sap_text_attr *attr)
{
    if(!h || !h->api->draw_text_measure_ex)
    {
        if(w) *w = 0;
        if(height) *height = 0;
        return;
    }
    h->api->draw_text_measure_ex(h->api->ctx, font, text, length, w, height, attr);
}

void sap_draw_flush(sap_handle *h, sap_rect r)
{
    if(!h || !h->api->draw_flush) return;
    h->api->draw_flush(h->api->ctx, r);
}

// ----- Additional operations for MAXVIEW's compatibility layer (D402)

sap_colour sap_draw_get_pixel(sap_handle *h, sap_surface *s, int x, int y)
{
    if(!h || !h->api->draw_get_pixel) return (sap_colour){0, 0, 0, 0xFF};
    bool off = target_begin(h, s);
    sap_colour c = h->api->draw_get_pixel(h->api->ctx, x, y);
    if(off) target_end(h);
    return c;
}

void sap_draw_pattern_fill(sap_handle *h, sap_surface *s, sap_rect r, const sap_pattern *pattern,
                           sap_colour foreground, sap_colour background)
{
    if(!h || !h->api->draw_pattern_fill) return;
    bool off = target_begin(h, s);
    h->api->draw_pattern_fill(h->api->ctx, r, pattern, foreground, background);
    if(off) target_end(h);
}

void sap_draw_pattern_fill_over(sap_handle *h, sap_surface *s, sap_rect r, const sap_pattern *pattern,
                                sap_colour foreground)
{
    if(!h || !h->api->draw_pattern_fill_over) return;
    bool off = target_begin(h, s);
    h->api->draw_pattern_fill_over(h->api->ctx, r, pattern, foreground);
    if(off) target_end(h);
}

/* ----- Pattern-filled shapes (D462), composed program-side from the host's primitives: the table has no
 * pattern-shape calls, so these walk the shape scanline by scanline and fill each span with
 * sap_draw_pattern_fill(), which aligns the pattern to the surface, so neighbouring spans meet. All the
 * math is integer, in doubled coordinates where halves would appear, so no floating point and no sqrt. */

/** The integer square root of @p v, rounded down. */
static uint64_t shape_isqrt64(uint64_t v)
{
    uint64_t root = 0, bit = 1ULL << 62;

    while(bit > v) bit >>= 2;

    while(bit)
    {
        if(v >= root + bit)
        {
            v    -= root + bit;
            root  = (root >> 1) + bit;
        }
        else
            root >>= 1;

        bit >>= 2;
    }

    return root;
}

void sap_draw_pattern_polygon(sap_handle *h, sap_surface *s, const sap_point *points, int count,
                              const sap_pattern *pattern, sap_colour foreground, sap_colour background)
{
    if(!h || !h->api->draw_pattern_fill || !points || count < 3) return;

    int min_y = points[0].y, max_y = points[0].y;

    for(int i = 1; i < count; i++)
    {
        if(points[i].y < min_y) min_y = points[i].y;
        if(points[i].y > max_y) max_y = points[i].y;
    }

    for(int y = min_y; y <= max_y; y++)
    {
        int xs[128], n = 0;

        /* The edges' crossings with the scanline's middle, half-open in y so each crossing counts once. */
        for(int i = 0; i < count && n < 128; i++)
        {
            sap_point a = points[i], b = points[(i + 1) % count];

            if(a.y == b.y) continue;

            int y0 = a.y < b.y ? a.y : b.y, y1 = a.y < b.y ? b.y : a.y;

            if(2 * y + 1 < 2 * y0 || 2 * y + 1 >= 2 * y1) continue;

            /* x at the scanline's middle, in doubled coordinates, rounded. */
            int64_t num = (int64_t)(2 * b.x - 2 * a.x) * (2 * y + 1 - 2 * a.y);
            int64_t den = 2 * (int64_t)(b.y - a.y);
            int     x   = (int)((2 * a.x * den + num) / den);

            xs[n++] = (x + 1) / 2;
        }

        for(int i = 1; i < n; i++)
        {
            int v = xs[i], j = i - 1;

            while(j >= 0 && xs[j] > v)
            {
                xs[j + 1] = xs[j];
                j--;
            }

            xs[j + 1] = v;
        }

        for(int i = 0; i + 1 < n; i += 2)
            if(xs[i + 1] > xs[i])
                sap_draw_pattern_fill(h, s, (sap_rect){xs[i], y, xs[i + 1] - xs[i], 1}, pattern, foreground,
                                       background);
    }

    (void)s;
}

void sap_draw_pattern_ellipse(sap_handle *h, sap_surface *s, sap_rect r, const sap_pattern *pattern,
                              sap_colour foreground, sap_colour background)
{
    if(!h || !h->api->draw_pattern_fill || r.w <= 0 || r.h <= 0) return;

    /* Doubled coordinates: the centre at (2x + w, 2y + h), the radii w and h. */
    int64_t cx2 = 2 * (int64_t)r.x + r.w, cy2 = 2 * (int64_t)r.y + r.h;
    int64_t rx2 = r.w, ry2 = r.h;

    for(int y = r.y; y < r.y + r.h; y++)
    {
        int64_t dy2 = 2 * (int64_t)y + 1 - cy2;
        int64_t num = rx2 * rx2 * ry2 * ry2 - dy2 * dy2 * rx2 * rx2;

        if(num <= 0) continue;

        int64_t dx2 = (int64_t)shape_isqrt64((uint64_t)(num / (ry2 * ry2)));
        int     x0  = (int)((cx2 - dx2) / 2), x1 = (int)((cx2 + dx2) / 2);

        if(x1 > x0)
            sap_draw_pattern_fill(h, s, (sap_rect){x0, y, x1 - x0, 1}, pattern, foreground, background);
    }

    (void)s;
}

/** The corner radius clamped to what the rectangle can hold. */
static int shape_clamp_radius(sap_rect r, int radius)
{
    int m = r.w < r.h ? r.w : r.h;

    if(radius < 0) radius = 0;
    if(radius > m / 2) radius = m / 2;

    return radius;
}

/** How far a rounded corner inset the scanline @p y of a box at @p r with radius @p radius, 0 in the middle: the
 *  rows of the corners' circles, centred as sap_draw_round_box_outline() centres them, so the fill keeps inside the
 *  outline. */
static int shape_round_inset(sap_rect r, int radius, int y)
{
    int d;

    if(y < r.y + radius)
        d = r.y + radius - y;
    else if(y > r.y + r.h - 1 - radius)
        d = y - (r.y + r.h - 1 - radius);
    else return 0;

    if(d < 0 || d > radius) return radius;

    return radius - (int)shape_isqrt64((uint64_t)radius * radius - (uint64_t)d * d);
}

void sap_draw_pattern_round_box(sap_handle *h, sap_surface *s, sap_rect r, int radius,
                                const sap_pattern *pattern, sap_colour foreground, sap_colour background)
{
    if(!h || !h->api->draw_pattern_fill || r.w <= 0 || r.h <= 0) return;

    radius = shape_clamp_radius(r, radius);

    for(int y = r.y; y < r.y + r.h; y++)
    {
        int inset = shape_round_inset(r, radius, y);

        if(r.w - 2 * inset > 0)
            sap_draw_pattern_fill(h, s, (sap_rect){r.x + inset, y, r.w - 2 * inset, 1}, pattern, foreground,
                                   background);
    }

    (void)s;
}

void sap_draw_round_box_outline(sap_handle *h, sap_surface *s, sap_rect r, int radius, sap_colour colour)
{
    if(!h || r.w <= 0 || r.h <= 0) return;

    radius = shape_clamp_radius(r, radius);

    if(radius == 0)
    {
        sap_draw_frame(h, s, r, 1, colour);
        return;
    }

    sap_draw_hline(h, s, r.x + radius, r.y, r.w - 2 * radius, colour);
    sap_draw_hline(h, s, r.x + radius, r.y + r.h - 1, r.w - 2 * radius, colour);
    sap_draw_vline(h, s, r.x, r.y + radius, r.h - 2 * radius, colour);
    sap_draw_vline(h, s, r.x + r.w - 1, r.y + radius, r.h - 2 * radius, colour);

    /* The four quarter arcs, plotted from their circles. */
    const int cx[4] = {r.x + radius, r.x + r.w - 1 - radius, r.x + radius, r.x + r.w - 1 - radius};
    const int cy[4] = {r.y + radius, r.y + radius, r.y + r.h - 1 - radius, r.y + r.h - 1 - radius};
    const int sx[4] = {-1, 1, -1, 1};
    const int sy[4] = {-1, -1, 1, 1};

    for(int c = 0; c < 4; c++)
        for(int i = 0; i <= radius; i++)
        {
            int d = (int)shape_isqrt64((uint64_t)radius * radius - (uint64_t)i * i);

            sap_draw_pixel(h, s, cx[c] + sx[c] * d, cy[c] + sy[c] * i, colour);
            sap_draw_pixel(h, s, cx[c] + sx[c] * i, cy[c] + sy[c] * d, colour);
        }

    (void)s;
}

void sap_draw_dotted_hline(sap_handle *h, sap_surface *s, int x, int y, int w, sap_colour colour)
{
    if(!h || !h->api->draw_dotted_hline) return;
    bool off = target_begin(h, s);
    h->api->draw_dotted_hline(h->api->ctx, x, y, w, colour);
    if(off) target_end(h);
}

int sap_draw_svg(sap_handle *h, sap_surface *s, const char *svg_data, int svg_size,
                 int x, int y, int width, int height)
{
    if(!h || !h->api->draw_svg) return -1;
    bool off = target_begin(h, s);
    int result = h->api->draw_svg(h->api->ctx, svg_data, svg_size, x, y, width, height);
    if(off) target_end(h);
    return result;
}

int sap_draw_png(sap_handle *h, sap_surface *s, const unsigned char *png_data, int png_size,
                 int x, int y, int width, int height)
{
    if(!h || !h->api->draw_png) return -1;
    bool off = target_begin(h, s);
    int result = h->api->draw_png(h->api->ctx, png_data, png_size, x, y, width, height);
    if(off) target_end(h);
    return result;
}

sap_save *sap_draw_save(sap_handle *h, sap_surface *s, sap_rect r)
{
    if(!h || !h->api->draw_save) return NULL;
    bool off = target_begin(h, s);
    sap_save *result = h->api->draw_save(h->api->ctx, r);
    if(off) target_end(h);
    return result;
}

void sap_draw_restore(sap_handle *h, sap_surface *s, sap_save *save, sap_rect r)
{
    if(!h || !h->api->draw_restore) return;
    bool off = target_begin(h, s);
    h->api->draw_restore(h->api->ctx, save, r);
    if(off) target_end(h);
}

void sap_draw_save_free(sap_handle *h, sap_save *save)
{
    if(!h || !h->api->draw_save_free) return;
    h->api->draw_save_free(h->api->ctx, save);
}

sap_bitmap *sap_draw_bitmap_upload(sap_handle *h, const sap_1bit_bitmap *b)
{
    if(!h || !h->api->draw_bitmap_upload) return NULL;
    return h->api->draw_bitmap_upload(h->api->ctx, b);
}

void sap_draw_bitmap_draw(sap_handle *h, sap_surface *s, sap_bitmap *b, int x, int y, sap_colour foreground,
                          sap_colour background)
{
    if(!h || !h->api->draw_bitmap_draw) return;
    bool off = target_begin(h, s);
    h->api->draw_bitmap_draw(h->api->ctx, b, x, y, foreground, background);
    if(off) target_end(h);
}

sap_font *sap_font_upload(sap_handle *h, int height, const uint8_t *glyphs)
{
    if(!h || !h->api->font_upload) return NULL;
    return h->api->font_upload(h->api->ctx, height, glyphs);
}

sap_font *sap_font_load(sap_handle *h, const char *path, int size)
{
    if(!h || !h->api->font_load || !path) return NULL;
    return h->api->font_load(h->api->ctx, path, size);
}

int sap_font_enumerate(sap_handle *h, sap_font_info *out, int max)
{
    if(!h || !h->api->font_enumerate) return -1;
    return h->api->font_enumerate(h->api->ctx, out, max);
}

bool sap_font_render(sap_handle *h, sap_font *font, const char *text, size_t length, const sap_text_attr *attr,
                     uint8_t *coverage, int width, int height)
{
    if(!h || !h->api->font_render || !coverage) return false;
    return h->api->font_render(h->api->ctx, font, text, length, attr, coverage, width, height) != 0;
}

void sap_font_free(sap_handle *h, sap_font *f)
{
    if(!h || !h->api->font_free) return;
    h->api->font_free(h->api->ctx, f);
}

// ----- Windows and events

sap_window *sap_window_create(sap_handle *h, sap_rect r, const char *title)
{
    if(!h || !h->api->window_create) return NULL;
    return h->api->window_create(h->api->ctx, r, title);
}

void sap_window_destroy(sap_handle *h, sap_window *w)
{
    if(!h || !h->api->window_destroy) return;
    h->api->window_destroy(h->api->ctx, w);
}

void sap_window_show(sap_handle *h, sap_window *w, bool show)
{
    if(!h || !h->api->window_show) return;
    h->api->window_show(h->api->ctx, w, show);
}

void sap_window_top(sap_handle *h, sap_window *w)
{
    if(!h || !h->api->window_top) return;
    h->api->window_top(h->api->ctx, w);
}

void sap_window_lower(sap_handle *h, sap_window *w)
{
    if(!h || !h->api->window_lower) return;
    h->api->window_lower(h->api->ctx, w);
}

void sap_window_set_plain(sap_handle *h, sap_window *w, bool plain)
{
    if(!h || !h->api->window_set_plain) return;
    h->api->window_set_plain(h->api->ctx, w, plain);
}

void sap_window_move(sap_handle *h, sap_window *w, int x, int y)
{
    if(!h || !h->api->window_move) return;
    h->api->window_move(h->api->ctx, w, x, y);
}

void sap_window_size(sap_handle *h, sap_window *w, int width, int height)
{
    if(!h || !h->api->window_size) return;
    h->api->window_size(h->api->ctx, w, width, height);
}

void sap_window_set_title(sap_handle *h, sap_window *w, const char *title)
{
    if(!h || !h->api->window_set_title) return;
    h->api->window_set_title(h->api->ctx, w, title);
}

void sap_window_set_info(sap_handle *h, sap_window *w, const char *info)
{
    if(!h || !h->api->window_set_info) return;
    h->api->window_set_info(h->api->ctx, w, info);
}

void sap_window_set_vscroll(sap_handle *h, sap_window *w, sap_scroll scroll)
{
    if(!h || !h->api->window_set_vscroll) return;
    h->api->window_set_vscroll(h->api->ctx, w, scroll);
}

void sap_window_set_hscroll(sap_handle *h, sap_window *w, sap_scroll scroll)
{
    if(!h || !h->api->window_set_hscroll) return;
    h->api->window_set_hscroll(h->api->ctx, w, scroll);
}

void sap_window_zoom(sap_handle *h, sap_window *w)
{
    if(!h || !h->api->window_zoom) return;
    h->api->window_zoom(h->api->ctx, w);
}

sap_rect sap_window_content(sap_handle *h, sap_window *w)
{
    if(!h || !h->api->window_content) return (sap_rect){0, 0, 0, 0};
    return h->api->window_content(h->api->ctx, w);
}

sap_rect sap_desktop_rect(sap_handle *h)
{
    if(!h || !h->api->desktop_rect) return (sap_rect){0, 0, 0, 0};
    return h->api->desktop_rect(h->api->ctx);
}

void sap_event_wait(sap_handle *h, sap_event *e, unsigned milliseconds)
{
    if(!h || !e) return;
    e->kind = SAP_EVENT_NONE;
    if(!h->api->event_wait) return;
    h->api->event_wait(h->api->ctx, e, milliseconds);
}

void sap_event_timer(sap_handle *h, int timer_id, unsigned milliseconds)
{
    if(!h || !h->api->event_timer) return;
    h->api->event_timer(h->api->ctx, timer_id, milliseconds);
}

void sap_send_message(sap_handle *h, sap_window *target, const void *data, int size)
{
    if(!h || !h->api->send_message) return;
    h->api->send_message(h->api->ctx, target, data, size);
}

void sap_draw_set_window(sap_handle *h, sap_window *w)
{
    if(!h || !h->api->draw_set_window) return;
    h->api->draw_set_window(h->api->ctx, w);
}

void sap_draw_clear_window(sap_handle *h)
{
    if(!h || !h->api->draw_clear_window) return;
    h->api->draw_clear_window(h->api->ctx);
}

// ----- Controls

void sap_menu_bar_set(sap_handle *h, const sap_object *tree)
{
    if(!h || !h->api->menu_bar_set) return;
    h->api->menu_bar_set(h->api->ctx, tree);
}

int sap_dialog_run(sap_handle *h, sap_object *tree)
{
    if(!h || !tree || !h->api->dialog_run) return -1;
    return h->api->dialog_run(h->api->ctx, tree);
}

int sap_dialog_alert(sap_handle *h, int icon, const char *text, const char *buttons, int default_button)
{
    if(!h || !h->api->dialog_alert) return -1;
    return h->api->dialog_alert(h->api->ctx, icon, text, buttons, default_button);
}

// ----- Resources

const char *sap_resource_string(sap_handle *h, int table_id, int string_id)
{
    if(!h || !h->api->resource_string) return NULL;
    return h->api->resource_string(h->api->ctx, table_id, string_id);
}

const void *sap_resource_data(sap_handle *h, sap_resource_type type, int number, size_t *size)
{
    if(!h || !h->api->resource_data)
    {
        if(size) *size = 0;
        return NULL;
    }
    return h->api->resource_data(h->api->ctx, type, number, size);
}

sap_font *sap_resource_font(sap_handle *h, int resource_id)
{
    if(!h || !h->api->resource_font) return NULL;
    return h->api->resource_font(h->api->ctx, resource_id);
}

void sap_resource_font_free(sap_handle *h, sap_font *f)
{
    if(!h || !h->api->resource_font_free) return;
    h->api->resource_font_free(h->api->ctx, f);
}

sap_bitmap *sap_resource_image(sap_handle *h, int resource_id)
{
    if(!h || !h->api->resource_image) return NULL;
    return h->api->resource_image(h->api->ctx, resource_id);
}

sap_bitmap *sap_resource_icon(sap_handle *h, int icon_id, int width, int height)
{
    if(!h || !h->api->resource_icon) return NULL;
    return h->api->resource_icon(h->api->ctx, icon_id, width, height);
}

const sap_theme *sap_theme_get(sap_handle *h)
{
    if(!h || !h->api->theme_get) return NULL;
    return h->api->theme_get(h->api->ctx);
}

const char *sap_theme_name(sap_handle *h)
{
    if(!h || !h->api->theme_name) return NULL;
    return h->api->theme_name(h->api->ctx);
}

bool sap_theme_set(sap_handle *h, const sap_theme *theme, const char *name)
{
    if(!h || !h->api->theme_set) return false;
    return h->api->theme_set(h->api->ctx, theme, name);
}

int sap_theme_preset_count(sap_handle *h)
{
    if(!h || !h->api->theme_preset_count) return 0;
    return h->api->theme_preset_count(h->api->ctx);
}

const char *sap_theme_preset_name(sap_handle *h, int index)
{
    if(!h || !h->api->theme_preset_name) return NULL;
    return h->api->theme_preset_name(h->api->ctx, index);
}

bool sap_theme_preset(sap_handle *h, int index, sap_theme *theme)
{
    if(!h || !h->api->theme_preset) return false;
    return h->api->theme_preset(h->api->ctx, index, theme);
}

void sap_clipboard_clear(sap_handle *h)
{
    if(!h || !h->api->clipboard_clear) return;
    h->api->clipboard_clear(h->api->ctx);
}

bool sap_clipboard_offer(sap_handle *h, const char *name, const void *data, int size)
{
    if(!h || !h->api->clipboard_offer) return false;
    return h->api->clipboard_offer(h->api->ctx, name, data, size);
}

int sap_clipboard_count(sap_handle *h)
{
    if(!h || !h->api->clipboard_count) return 0;
    return h->api->clipboard_count(h->api->ctx);
}

const char *sap_clipboard_name(sap_handle *h, int index)
{
    if(!h || !h->api->clipboard_name) return NULL;
    return h->api->clipboard_name(h->api->ctx, index);
}

int sap_clipboard_get(sap_handle *h, const char *name, void *buffer, int size)
{
    if(!h || !h->api->clipboard_get) return 0;
    return h->api->clipboard_get(h->api->ctx, name, buffer, size);
}

int sap_file_selector(sap_handle *h, const char *title, const char *dir, const char *pattern,
                      char *out_path, int out_size)
{
    if(!h || !h->api->file_selector) return 0;
    return h->api->file_selector(h->api->ctx, title, dir, pattern, out_path, out_size);
}

int sap_file_selector_save(sap_handle *h, const char *title, const char *dir, const char *pattern,
                           char *out_path, int out_size)
{
    if(!h || !h->api->file_selector_save) return 0;
    return h->api->file_selector_save(h->api->ctx, title, dir, pattern, out_path, out_size);
}
