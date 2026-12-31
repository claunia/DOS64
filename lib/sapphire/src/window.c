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
#include "sap_control.h"

/* Grown from MAXVIEW's ui.c (D402). The components live in SAPPHIRE.EXE, the host. */

struct sap_window
{
    sap_rect      r;
    char         *title;
    char         *info;
    int           info_h;  ///< The information strip's height in pixels, its line wrapped (D420); 0 when
                           ///< there is no line. The host keeps it current with the font and the width.
    bool          visible;
    bool          close, size;
    bool          full, min;  ///< The maximize and minimize boxes, beside the close box (D407).
    bool          plain;  ///< No frame, title or bars: the program draws the whole rectangle (D402).
    bool          vbar, hbar;
    sap_scroll    v, h;
    sap_window   *next;

    /* Zoom state (D402): the position and size before Alt+F5 maximised the window. */
    bool          zoomed;
    sap_rect      restore;

    /* Iconified state (D407): the rectangle before the window hid into its icon at the desktop's corner. */
    bool          iconified;
    sap_rect      icon_restore;

    /* The program that owns the window, set by the host; the components never read it (D253). */
    void         *owner;
};

/** The z-order: the first is the top window. */
static sap_window *windows = NULL;

/** The desktop's rectangle, which the host sets. */
static sap_rect desktop = {0, 0, 0, 0};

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
    /* New windows go on top. */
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
    if(!w || windows == w) return;

    /* Takes w out of the list and puts it first. */
    sap_window **at = &windows;

    while(*at && *at != w) at = &(*at)->next;

    if(!*at) return;

    *at = w->next;
    w->next = windows;
    windows = w;
}

void sap_window_bottom(sap_window *w)
{
    if(!w || !windows) return;

    /* Takes w out of the list. */
    sap_window **at = &windows;

    while(*at && *at != w) at = &(*at)->next;

    if(!*at) return;

    *at     = w->next;
    w->next = NULL;

    /* Puts it last, under every other window. */
    if(!windows)
    {
        windows = w;
        return;
    }

    sap_window *tail = windows;

    while(tail->next) tail = tail->next;

    tail->next = w;
}

void sap_window_set_plain(sap_window *w, bool plain)
{
    if(w) w->plain = plain;
}

bool sap_window_is_plain(const sap_window *w)
{
    return w && w->plain;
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

const char *sap_window_title(const sap_window *w)
{
    return w ? w->title : NULL;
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

const char *sap_window_info(const sap_window *w)
{
    return w ? w->info : NULL;
}

void sap_window_set_close(sap_window *w, bool close)
{
    if(w) w->close = close;
}

void sap_window_set_size(sap_window *w, bool size)
{
    if(w) w->size = size;
}

void sap_window_set_full(sap_window *w, bool full)
{
    if(w) w->full = full;
}

void sap_window_set_min(sap_window *w, bool min)
{
    if(w) w->min = min;
}

void sap_window_set_vscroll(sap_window *w, sap_scroll scroll)
{
    if(w)
    {
        w->vbar = scroll.total > 0;  /* A scroll of nothing hides the bar. */
        w->v    = scroll;
    }
}

void sap_window_set_hscroll(sap_window *w, sap_scroll scroll)
{
    if(w)
    {
        w->hbar = scroll.total > 0;
        w->h    = scroll;
    }
}

sap_rect sap_window_content(const sap_window *w)
{
    sap_rect r = {0, 0, 0, 0};

    if(!w) return r;

    /* A plain window has no frame: its content is the whole rectangle. */
    if(w->plain)
    {
        r.w = w->r.w;
        r.h = w->r.h;
        return r;
    }

    /* An iconified window shows no content: the program cannot draw over its icon (D407). */
    if(w->iconified) return r;

    /* As MAXVIEW's ui_window_content: the title bar above, the information line under it when there is one,
     * the vertical scroll bar on the right when there is one, the horizontal one below. The information
     * strip's height is its line wrapped to the window's width (D420), which the host keeps in info_h; one
     * line is assumed until it is first measured. */
    int ih = w->info_h;

    if(w->info && ih <= 0) ih = SAP_WIN_BOX;

    int top    = SAP_WIN_BORDER_TL + SAP_WIN_TITLE + SAP_WIN_GAP + ih + (ih ? 1 : 0);
    int right  = w->vbar ? SAP_WIN_BOX : 0;
    int bottom = w->hbar ? SAP_WIN_BOX : 0;

    r.x = SAP_WIN_BORDER_TL;
    r.y = top;
    r.w = w->r.w - SAP_WIN_BORDER_TL - SAP_WIN_BORDER_BR - right;
    r.h = w->r.h - top - SAP_WIN_BORDER_BR - bottom;

    if(r.w < 0) r.w = 0;
    if(r.h < 0) r.h = 0;

    return r;
}

/** The height the information strip needs for @p w's line in @p font: the line word-wrapped to the
 *  window's inner width, each wrapped line a font line high, with the strip's padding kept (D420). Returns
 *  0 when the window has no information line. The host stores this in the window's info_h. */
int sap_window_info_height(const sap_window *w, const sap_font *font)
{
    if(!w || !w->info || !font) return 0;

    /* The text starts 2 pixels into the strip and keeps 2 pixels clear of its right edge. */
    int width = w->r.w - SAP_WIN_BORDER_TL - SAP_WIN_BORDER_BR - 4;

    if(width < 1) width = 1;

    int    lines = 0;
    size_t pos = 0, off, len;

    while(sap_text_wrap_next(w->info, font, width, &pos, &off, &len)) lines++;

    if(lines < 1) lines = 1;

    int pad = SAP_WIN_BOX - font->height;

    if(pad < 0) pad = 0;

    return lines * font->height + pad;
}

/** Recomputes the window's information strip height for @p font and its current width (D420), storing it
 *  in info_h for sap_window_content(). The host calls this whenever the line, the width or the font can
 *  have changed, before the repaint that broadcasts the redraw. */
void sap_window_rewrap(sap_window *w, const sap_font *font)
{
    if(!w) return;

    w->info_h = sap_window_info_height(w, font);
}

/** The horizontal scroll bar's track, between its arrows, in the window's coordinates. */
static sap_rect htrack(const sap_window *w)
{
    sap_rect c = sap_window_content(w);

    return (sap_rect){c.x + SAP_WIN_BOX, c.y + c.h, c.w - 2 * SAP_WIN_BOX, SAP_WIN_BOX};
}

sap_window_part sap_window_part_at(const sap_window *w, int x, int y)
{
    if(!w) return SAP_PART_NONE;

    /* To the window's own coordinates. */
    int wx = x - w->r.x, wy = y - w->r.y;

    if(wx < 0 || wy < 0 || wx >= w->r.w || wy >= w->r.h) return SAP_PART_NONE;

    /* An iconified window is all icon: a press anywhere on it works its minimize box (D407). */
    if(w->iconified) return SAP_PART_MINIMIZE;

    /* A plain window has no parts: its whole rectangle is content. */
    if(w->plain) return SAP_PART_CONTENT;

    sap_rect title = {SAP_WIN_BORDER_TL, SAP_WIN_BORDER_TL,
                      w->r.w - SAP_WIN_BORDER_TL - SAP_WIN_BORDER_BR, SAP_WIN_TITLE};

    if(wx >= title.x && wy >= title.y && wx < title.x + title.w && wy < title.y + title.h)
    {
        /* The boxes beside the close box pack left to right, each only when it is shown (D407). */
        int bx = title.x;

        if(w->close)
        {
            if(wx < bx + SAP_WIN_BOX) return SAP_PART_CLOSE;
            bx += SAP_WIN_BOX;
        }

        if(w->full)
        {
            if(wx < bx + SAP_WIN_BOX) return SAP_PART_FULL;
            bx += SAP_WIN_BOX;
        }

        if(w->min)
        {
            if(wx < bx + SAP_WIN_BOX) return SAP_PART_MINIMIZE;
            bx += SAP_WIN_BOX;
        }

        if(w->size && wx >= title.x + title.w - SAP_WIN_BOX) return SAP_PART_SIZE;

        return SAP_PART_TITLE;
    }

    sap_rect c = sap_window_content(w);

    /* The information strip is everything between the title bar and the content, which starts below it. */
    if(w->info && wy < c.y) return SAP_PART_INFO;

    if(wx >= c.x && wy >= c.y && wx < c.x + c.w && wy < c.y + c.h) return SAP_PART_CONTENT;

    if(w->vbar && wx >= c.x + c.w && wy >= c.y && wy < c.y + c.h)
    {
        /* The bar beside the content, in the window's coordinates (D430). */
        sap_rect bar = {c.x + c.w, c.y, SAP_WIN_BOX, c.h};

        return sap_vscrollbar_part_at(bar, w->v, wy);
    }

    if(w->hbar && wy >= c.y + c.h && wx >= c.x && wx < c.x + c.w)
    {
        sap_rect t = htrack(w);
        int      start, length;

        if(wx < t.x) return SAP_PART_LEFT;
        if(wx >= t.x + t.w) return SAP_PART_RIGHT;

        sap_window_slider(t.w, w->h, &start, &length);

        if(wx < t.x + start) return SAP_PART_PAGE_LEFT;
        if(wx >= t.x + start + length) return SAP_PART_PAGE_RIGHT;

        return SAP_PART_HSLIDER;
    }

    return SAP_PART_NONE;
}

void sap_window_slider(int track, sap_scroll s, int *start, int *length)
{
    if(s.total <= s.visible || s.total <= 0)
    {
        if(start) *start = 0;
        if(length) *length = track;
        return;
    }

    int len = (int)((long long)track * s.visible / s.total);

    if(len < 8) len = 8;
    if(len > track) len = track;

    int room  = track - len;
    int first = s.first < 0 ? 0 : s.first > s.total - s.visible ? s.total - s.visible : s.first;

    if(start) *start = (int)((long long)room * first / (s.total - s.visible));
    if(length) *length = len;
}

int sap_window_slider_first(int track, sap_scroll s, int start)
{
    int length, dummy;

    sap_window_slider(track, s, &dummy, &length);

    int room = track - length;

    if(room <= 0 || s.total <= s.visible) return 0;

    if(start < 0) start = 0;
    if(start > room) start = room;

    return (int)(((long long)start * (s.total - s.visible) + room / 2) / room);
}

int sap_scroll_step(sap_scroll s, sap_window_part part)
{
    int first = s.first;
    int last  = s.total - s.visible;

    if(last < 0) last = 0;

    switch(part)
    {
        case SAP_PART_UP:        first--; break;
        case SAP_PART_DOWN:      first++; break;
        case SAP_PART_PAGE_UP:   first -= s.visible; break;
        case SAP_PART_PAGE_DOWN: first += s.visible; break;
        case SAP_PART_LEFT:      first--; break;
        case SAP_PART_RIGHT:     first++; break;
        case SAP_PART_PAGE_LEFT: first -= s.visible; break;
        case SAP_PART_PAGE_RIGHT: first += s.visible; break;
        default: return s.first;
    }

    if(first < 0) first = 0;
    if(first > last) first = last;

    return first;
}

sap_window_part sap_vscrollbar_part_at(sap_rect bar, sap_scroll s, int y)
{
    if(y < bar.y + bar.w) return SAP_PART_UP;
    if(y >= bar.y + bar.h - bar.w) return SAP_PART_DOWN;

    /* The track, between the arrows. */
    int track_h = bar.h - 2 * bar.w;
    if(track_h < 0) track_h = 0;

    int ty = y - (bar.y + bar.w);
    int start, length;

    sap_window_slider(track_h, s, &start, &length);

    if(ty < start) return SAP_PART_PAGE_UP;
    if(ty >= start + length) return SAP_PART_PAGE_DOWN;

    return SAP_PART_VSLIDER;
}

/* ----- Window manager (D402). */

sap_window *sap_window_at(int x, int y)
{
    /* The topmost window that contains the point. */
    for(sap_window *w = windows; w; w = w->next)
        if(w->visible && x >= w->r.x && y >= w->r.y && x < w->r.x + w->r.w && y < w->r.y + w->r.h)
            return w;

    return NULL;
}

sap_rect sap_window_rect(const sap_window *w)
{
    return w ? w->r : (sap_rect){0, 0, 0, 0};
}

/** The smallest rectangle covering both (D253). */
sap_rect sap_rect_union(sap_rect a, sap_rect b)
{
    int x = a.x < b.x ? a.x : b.x;
    int y = a.y < b.y ? a.y : b.y;
    int r = (a.x + a.w) > (b.x + b.w) ? (a.x + a.w) : (b.x + b.w);
    int d = (a.y + a.h) > (b.y + b.h) ? (a.y + a.h) : (b.y + b.h);

    return (sap_rect){x, y, r - x, d - y};
}

/** Sets the program that owns the window; the components never read it, the host routes events by it (D253). */
void sap_window_set_owner(sap_window *w, void *owner)
{
    if(w) w->owner = owner;
}

void *sap_window_owner(const sap_window *w)
{
    return w ? w->owner : NULL;
}

bool sap_window_is_visible(const sap_window *w)
{
    return w ? w->visible : false;
}

/** Toggles a window between its own size and the whole desktop (D402). */
void sap_window_zoom(sap_window *w)
{
    if(!w || w->iconified) return;  /* An icon has no size to toggle (D407). */

    if(w->zoomed)
    {
        w->r = w->restore;
        w->zoomed = false;
    }
    else
    {
        w->restore = w->r;
        w->r = desktop;
        w->zoomed = true;
    }
}

/** Hides a window into its icon at @p icon (D407): saves its rectangle, moves it to the icon's and marks it
 *  iconified. The window stays visible and in the z-order, so the host's routing, owner checks and covering
 *  all treat the icon as the window; its content is empty, so the program cannot draw over it. */
void sap_window_iconify(sap_window *w, sap_rect icon)
{
    if(!w || w->iconified) return;

    w->icon_restore = w->r;
    w->r            = icon;
    w->iconified    = true;
}

/** Brings an iconified window back to the rectangle it had before sap_window_iconify() (D407). */
void sap_window_restore(sap_window *w)
{
    if(!w || !w->iconified) return;

    w->r         = w->icon_restore;
    w->iconified = false;
}

bool sap_window_is_iconified(const sap_window *w)
{
    return w && w->iconified;
}

/** The rectangle of the icon of slot @p slot at the desktop's bottom-right corner (D407): slot 0 in the
 *  corner, the next slots to its left along the bottom edge, wrapping up into rows above when a row is
 *  full. @p size is the icon's side, @p gap the space between icons, @p margin the space to the edges. */
sap_rect sap_icon_slot_rect(sap_rect desk, int slot, int size, int gap, int margin)
{
    if(slot < 0) slot = 0;

    int per_row = (desk.w - 2 * margin + gap) / (size + gap);

    if(per_row < 1) per_row = 1;

    int row = slot / per_row;
    int col = slot % per_row;

    return (sap_rect){desk.x + desk.w - margin - size - col * (size + gap),
                      desk.y + desk.h - margin - size - row * (size + gap), size, size};
}

bool sap_window_get_vscroll(const sap_window *w, sap_scroll *out)
{
    if(!w || !w->vbar || !out) return false;

    *out = w->v;
    return true;
}

bool sap_window_get_hscroll(const sap_window *w, sap_scroll *out)
{
    if(!w || !w->hbar || !out) return false;

    *out = w->h;
    return true;
}

void sap_window_set_vscroll_pos(sap_window *w, int first)
{
    if(!w || !w->vbar) return;

    w->v.first = first;
}

void sap_window_set_hscroll_pos(sap_window *w, int first)
{
    if(!w || !w->hbar) return;

    w->h.first = first;
}

sap_window *sap_window_first(void) { return windows; }

sap_window *sap_window_next(const sap_window *w) { return w ? w->next : NULL; }

void sap_window_set_desktop(sap_rect r) { desktop = r; }

sap_rect sap_window_desktop(void) { return desktop; }

/* ----- Window drawing (D402). */

void sap_draw_box3d(sap_surface *s, sap_rect r, const sap_theme *theme, int bezel, unsigned flags)
{
    if(r.w < 2 || r.h < 2) return;

    bool       sunken = (flags & (SAP_BOX_SUNKEN | SAP_BOX_PRESSED)) != 0;
    sap_colour light  = sunken ? theme->shadow : theme->highlight;
    sap_colour dark   = sunken ? theme->highlight : theme->shadow;

    /* The face, then the outline over it: a rounded one leaves its four corner pixels to what is beneath. */
    sap_rect inner = {r.x + 1, r.y + 1, r.w - 2, r.h - 2};

    if(flags & SAP_BOX_PAPER)
        sap_draw_fill(s, inner, theme->paper);
    else
        sap_draw_pattern_fill(s, inner, &theme->face_pattern, theme->face_fg, theme->face_bg);

    if(flags & SAP_BOX_ROUND)
    {
        sap_draw_hline(s, r.x + 1, r.y, r.w - 2, theme->text);
        sap_draw_hline(s, r.x + 1, r.y + r.h - 1, r.w - 2, theme->text);
        sap_draw_vline(s, r.x, r.y + 1, r.h - 2, theme->text);
        sap_draw_vline(s, r.x + r.w - 1, r.y + 1, r.h - 2, theme->text);
    }
    else
        sap_draw_frame(s, r, 1, theme->text);

    /* The bezel's rings, as ViewMAX 2 draws them: the light edge runs along the top and the left and stops
     * one pixel short of the far corners, the dark edge takes the bottom and the right, and the bottom right
     * corner pixel of each ring is light again. */
    for(int i = 0; i < bezel; i++)
    {
        int x0 = inner.x + i, y0 = inner.y + i;
        int x1 = inner.x + inner.w - 1 - i, y1 = inner.y + inner.h - 1 - i;

        if(x1 <= x0 || y1 <= y0) break;

        sap_draw_hline(s, x0, y0, x1 - x0, light);
        sap_draw_vline(s, x0, y0, y1 - y0, light);
        sap_draw_hline(s, x0, y1, x1 - x0, dark);
        sap_draw_vline(s, x1, y0, y1 - y0, dark);
        sap_draw_pixel(s, x1, y1, light);
    }

    /* The three pixels that round the bezel's inner corners. */
    int x0 = inner.x + bezel, y0 = inner.y + bezel;
    int x1 = inner.x + inner.w - 1 - bezel, y1 = inner.y + inner.h - 1 - bezel;

    if(bezel > 0 && x1 - x0 >= 3 && y1 - y0 >= 3)
    {
        sap_draw_pixel(s, x0, y0, light);
        sap_draw_pixel(s, x1, y0, dark);
        sap_draw_pixel(s, x0, y1, dark);
    }
}

/** A raised box of a title bar or a scroll bar: a black outline, a one-pixel bezel and the face (D438). */
static void draw_box(sap_surface *s, sap_rect r, const sap_theme *theme, bool pressed)
{
    sap_draw_box3d(s, r, theme, 1, pressed ? SAP_BOX_PRESSED : 0);
}

/** Draws a left-pointing arrow in a box: the point at the left, the base at the right (D432). */
static void draw_arrow_left(sap_surface *s, sap_rect r, const sap_theme *theme)
{
    int cx = r.x + r.w / 2, cy = r.y + r.h / 2;

    for(int i = 0; i < 4; i++)
    {
        /* Column i from the left: 1, 3, 5, 7 pixels tall, centered vertically. */
        sap_draw_vline(s, cx - 3 + i, cy - i, 2 * i + 1, theme->text);
    }
}

/** Draws a right-pointing arrow in a box: the base at the left, the point at the right (D432). */
static void draw_arrow_right(sap_surface *s, sap_rect r, const sap_theme *theme)
{
    int cx = r.x + r.w / 2, cy = r.y + r.h / 2;

    for(int i = 0; i < 4; i++)
    {
        int height = 2 * (3 - i) + 1;
        sap_draw_vline(s, cx + i, cy - (3 - i), height, theme->text);
    }
}

/** Draws an up-pointing arrow in a box: the point at the top, the base at the bottom (D432). */
static void draw_arrow_up(sap_surface *s, sap_rect r, const sap_theme *theme)
{
    int cx = r.x + r.w / 2, cy = r.y + r.h / 2;

    for(int i = 0; i < 4; i++)
    {
        /* Row i from the top: 1, 3, 5, 7 pixels wide, centered horizontally. */
        sap_draw_hline(s, cx - i, cy - 3 + i, 2 * i + 1, theme->text);
    }
}

/** Draws a down-pointing arrow in a box: the base at the top, the point at the bottom (D432). */
static void draw_arrow_down(sap_surface *s, sap_rect r, const sap_theme *theme)
{
    int cx = r.x + r.w / 2, cy = r.y + r.h / 2;

    for(int i = 0; i < 4; i++)
    {
        int width = 2 * (3 - i) + 1;
        sap_draw_hline(s, cx - (3 - i), cy + i, width, theme->text);
    }
}

/** Draws a vertical scroll bar in @p bar: the up and down arrow boxes, each @p bar.w square, the track
 *  between them and the slider for @p scroll. Shared with the list boxes' own bar (D430). Each part is a
 *  raised box in a black outline, and the slider stands SAP_SLIDER_INSET pixels in from the track's sides,
 *  as ViewMAX 2's (D438). */
void sap_draw_vscrollbar(sap_surface *s, sap_rect bar, const sap_theme *theme, sap_scroll scroll)
{
    /* The up arrow. */
    sap_rect up = {bar.x, bar.y, bar.w, bar.w};
    draw_box(s, up, theme, false);
    draw_arrow_up(s, up, theme);

    /* The down arrow. */
    sap_rect down = {bar.x, bar.y + bar.h - bar.w, bar.w, bar.w};
    draw_box(s, down, theme, false);
    draw_arrow_down(s, down, theme);

    /* The track and slider, between the arrows. */
    sap_rect track = {bar.x, bar.y + bar.w, bar.w, bar.h - 2 * bar.w};
    if(track.h < 0) track.h = 0;

    sap_draw_pattern_fill(s, track, &theme->track_pattern, theme->track_fg, theme->track_bg);
    sap_draw_vline(s, track.x, track.y, track.h, theme->text);
    sap_draw_vline(s, track.x + track.w - 1, track.y, track.h, theme->text);

    int start, length;
    sap_window_slider(track.h, scroll, &start, &length);

    sap_rect slider = {track.x + SAP_SLIDER_INSET, track.y + start, track.w - 2 * SAP_SLIDER_INSET, length};
    draw_box(s, slider, theme, false);
}

/** Draws a horizontal scroll bar in @p bar: the left and right arrow boxes, each @p bar.h square, the
 *  track between them and the slider for @p scroll. The horizontal twin of sap_draw_vscrollbar() (D432). */
void sap_draw_hscrollbar(sap_surface *s, sap_rect bar, const sap_theme *theme, sap_scroll scroll)
{
    /* The left arrow. */
    sap_rect left = {bar.x, bar.y, bar.h, bar.h};
    draw_box(s, left, theme, false);
    draw_arrow_left(s, left, theme);

    /* The right arrow. */
    sap_rect right = {bar.x + bar.w - bar.h, bar.y, bar.h, bar.h};
    draw_box(s, right, theme, false);
    draw_arrow_right(s, right, theme);

    /* The track and slider, between the arrows. */
    sap_rect track = {bar.x + bar.h, bar.y, bar.w - 2 * bar.h, bar.h};
    if(track.w < 0) track.w = 0;

    sap_draw_pattern_fill(s, track, &theme->track_pattern, theme->track_fg, theme->track_bg);
    sap_draw_hline(s, track.x, track.y, track.w, theme->text);
    sap_draw_hline(s, track.x, track.y + track.h - 1, track.w, theme->text);

    int start, length;
    sap_window_slider(track.w, scroll, &start, &length);

    sap_rect slider = {track.x + start, track.y + SAP_SLIDER_INSET, length, track.h - 2 * SAP_SLIDER_INSET};
    draw_box(s, slider, theme, false);
}

/** A box of the title bar: its outline's top and left lines lie on the pixels above and left of it, which
 *  are the frame's outline or the box before it, so that no line is doubled (D438). */
static void draw_title_box(sap_surface *s, sap_rect r, const sap_theme *theme)
{
    draw_box(s, (sap_rect){r.x - 1, r.y - 1, r.w + 1, r.h + 1}, theme, false);
}

void sap_window_draw(sap_surface *s, const sap_window *w, const sap_font *font,
                     const sap_theme *theme, bool active)
{
    if(!w || !w->visible) return;

    /* An iconified window's icon is the host's to draw (D407). */
    if(w->iconified) return;

    /* A plain window has no frame: the program draws its whole rectangle. */
    if(w->plain) return;

    sap_rect r = w->r;

    /* The frame: a black outline all around, with the dark bezel inside it on the bottom and right edges
     * only. A light bezel on the top and left read as a gap between the outline and the title bar, so
     * those edges are just the outline (D435). */
    sap_draw_frame(s, r, 1, theme->text);
    sap_draw_fill(s, (sap_rect){r.x + 1, r.y + r.h - SAP_WIN_BORDER_BR, r.w - 2, SAP_WIN_BORDER_BR - 1},
                  theme->shadow);
    sap_draw_fill(s, (sap_rect){r.x + r.w - SAP_WIN_BORDER_BR, r.y + 1, SAP_WIN_BORDER_BR - 1, r.h - 2},
                  theme->shadow);

    /* The title bar. */
    sap_rect title = {r.x + SAP_WIN_BORDER_TL, r.y + SAP_WIN_BORDER_TL,
                      r.w - SAP_WIN_BORDER_TL - SAP_WIN_BORDER_BR, SAP_WIN_TITLE};
    const sap_pattern *title_pattern = active ? &theme->title_pattern : &theme->inactive_pattern;
    sap_colour          title_fg     = active ? theme->title_fg : theme->inactive_fg;
    sap_colour          title_bg     = active ? theme->title_bg : theme->inactive_bg;

    /* The bar is the theme's title fill, its pattern in its two colours as the desktop is; the fill's
     * colours are the pattern's, not the text's, which is drawn in the theme's text colour over it. */
    sap_draw_pattern_fill(s, title, title_pattern, title_fg, title_bg);

    /* The boxes on the title bar pack left to right from the close box, each only when it is shown (D407). */
    int bx = title.x;

    /* The close box. */
    if(w->close)
    {
        sap_rect close = {bx, title.y, SAP_WIN_BOX, SAP_WIN_TITLE};
        draw_title_box(s, close, theme);

        /* An X. */
        int cx = close.x + SAP_WIN_BOX / 2, cy = close.y + SAP_WIN_TITLE / 2;

        for(int i = -3; i <= 3; i++)
        {
            sap_draw_pixel(s, cx + i, cy + i, theme->text);
            sap_draw_pixel(s, cx + i, cy - i, theme->text);
        }

        bx += SAP_WIN_BOX;
    }

    /* The maximize box: a square, doubled into a restore glyph when the window is zoomed (D407). */
    if(w->full)
    {
        sap_rect full = {bx, title.y, SAP_WIN_BOX, SAP_WIN_TITLE};
        draw_title_box(s, full, theme);

        int cx = full.x + SAP_WIN_BOX / 2, cy = full.y + SAP_WIN_TITLE / 2;

        if(w->zoomed)
        {
            sap_draw_frame(s, (sap_rect){cx - 4, cy - 4, 7, 7}, 1, theme->text);
            sap_draw_pattern_fill(s, (sap_rect){cx - 1, cy - 1, 7, 7}, &theme->face_pattern, theme->face_fg,
                                  theme->face_bg);
            sap_draw_frame(s, (sap_rect){cx - 1, cy - 1, 7, 7}, 1, theme->text);
        }
        else
            sap_draw_frame(s, (sap_rect){cx - 3, cy - 3, 7, 7}, 1, theme->text);

        bx += SAP_WIN_BOX;
    }

    /* The minimize box: a bar near the bottom (D407). */
    if(w->min)
    {
        sap_rect min = {bx, title.y, SAP_WIN_BOX, SAP_WIN_TITLE};
        draw_title_box(s, min, theme);

        int cx = min.x + SAP_WIN_BOX / 2, cy = min.y + SAP_WIN_TITLE / 2;

        sap_draw_hline(s, cx - 3, cy + 3, 7, theme->text);

        bx += SAP_WIN_BOX;
    }

    /* The size box. */
    if(w->size)
    {
        sap_rect size = {title.x + title.w - SAP_WIN_BOX, title.y, SAP_WIN_BOX, SAP_WIN_TITLE};
        draw_title_box(s, size, theme);

        /* A diagonal line. */
        for(int i = 0; i < 6; i++)
            sap_draw_pixel(s, size.x + SAP_WIN_BOX - 4 - i, size.y + SAP_WIN_TITLE - 4 - i, theme->text);
    }

    /* The title text, clear of the boxes on both sides: centered in the space between them on a paper
     *  box, the text in the theme's text colour — black on white as ViewMAX 2 draws it whatever the theme
     *  (D428). The box is as high as the title bar, so that none of the bar's pattern shows above or below
     *  the title, and the text centers in it (D439). */
    if(w->title && font)
    {
        int avail_x = bx + 2;
        int avail_w = title.w - (bx - title.x) - 2 - (w->size ? SAP_WIN_BOX + 2 : 2);

        if(avail_w < 0) avail_w = 0;

        int tw = 0;
        sap_font_measure(font, w->title, strlen(w->title), &tw, NULL);

        int box_w = tw + 16; /* 8 pixels of paper each side of the text, as ViewMAX 2 pads it */
        if(box_w > avail_w) box_w = avail_w;

        int box_x = avail_x + (avail_w - box_w) / 2;
        int text_y = title.y + (SAP_WIN_TITLE - font->height) / 2;

        if(text_y < title.y) text_y = title.y;

        /* Inside the clip there is, which the caller gets back: it may be painting only a part. */
        sap_rect clip = s->clip;

        sap_surface_clip(s, sap_rect_intersect((sap_rect){avail_x, title.y, avail_w, title.h}, clip));
        sap_draw_fill(s, (sap_rect){box_x, title.y, box_w, title.h}, theme->paper);
        sap_draw_text(s, font, box_x + (box_w - tw) / 2, text_y, w->title, strlen(w->title), theme->text,
                      (sap_colour){0, 0, 0, 0});
        s->clip = clip;
    }

    /* The information line, its text word-wrapped to the window's width (D420): the strip grows to hold
     * the wrapped lines, and the content area below shrinks by the same (sap_window_content). */
    sap_rect c = sap_window_content(w);

    /* The frame's interior: the gap, the separator and the information strip are clipped to it, so a window
     *  too small for its title, information line and content cannot paint over its own frame (D435). */
    sap_rect inner = {r.x + SAP_WIN_BORDER_TL, r.y + SAP_WIN_BORDER_TL,
                      r.w - SAP_WIN_BORDER_TL - SAP_WIN_BORDER_BR,
                      r.h - SAP_WIN_BORDER_TL - SAP_WIN_BORDER_BR};

    /* The rows the layout leaves between the title bar, the information strip and the content area are the
     *  frame's to paint: left unpainted, stale pixels show through them as dotted lines cut in the middle
     *  (D425). The row above the content area carries the dotted separator ViewMAX 2 draws across the top of
     *  the contents, the full width of the content. The fill goes before the strip so the strip draws over
     *  its own rows. */
    if(c.h > 0)
    {
        sap_rect gap = sap_rect_intersect(
            (sap_rect){r.x + SAP_WIN_BORDER_TL, title.y + title.h,
                       r.w - SAP_WIN_BORDER_TL - SAP_WIN_BORDER_BR,
                       c.y - SAP_WIN_BORDER_TL - SAP_WIN_TITLE},
            inner);

        if(gap.w > 0 && gap.h > 0) sap_draw_fill(s, gap, theme->paper);

        sap_rect sep = sap_rect_intersect((sap_rect){r.x + c.x, r.y + c.y - 1, c.w, 1}, inner);

        if(sep.w > 0 && sep.h > 0) sap_draw_dotted_hline(s, sep.x, sep.y, sep.w, theme->text);

        /* A dotted line also parts the title bar and its boxes from the rest of the window, whatever comes
         * under them: on the last of the title bar's gap rows, from one side of the frame to the other. With
         * no information line that is the separator's own row, which it then carries over the scroll bar's
         * column too (D440). */
        sap_rect under = sap_rect_intersect(
            (sap_rect){r.x + SAP_WIN_BORDER_TL, title.y + title.h + SAP_WIN_GAP - 1,
                       r.w - SAP_WIN_BORDER_TL - SAP_WIN_BORDER_BR, 1},
            inner);

        if(under.w > 0 && under.h > 0) sap_draw_dotted_hline(s, under.x, under.y, under.w, theme->text);
    }

    if(w->info && font)
    {
        int h = sap_window_info_height(w, font);

        sap_rect info = sap_rect_intersect(
            (sap_rect){r.x + SAP_WIN_BORDER_TL, title.y + title.h + SAP_WIN_GAP,
                       r.w - SAP_WIN_BORDER_TL - SAP_WIN_BORDER_BR, h},
            inner);

        sap_draw_pattern_fill(s, info, &theme->info_pattern, theme->info_fg, theme->info_bg);

        int width = info.w - 4;

        if(width < 1) width = 1;

        int pad = SAP_WIN_BOX - font->height;

        if(pad < 0) pad = 0;

        /* The wrapped lines, vertically centered in the strip as one line was. */
        int    ty  = info.y + pad / 2;
        size_t pos = 0, off, len;
        int    i   = 0;

        /* Clipped to the strip, so the text never draws over the content below. */
        sap_rect save = s->clip;
        s->clip = sap_rect_intersect(info, save);

        while(sap_text_wrap_next(w->info, font, width, &pos, &off, &len))
        {
            sap_draw_text(s, font, info.x + 2, ty + i * font->height, w->info + off, len, theme->text,
                          (sap_colour){0, 0, 0, 0});
            i++;
        }

        s->clip = save;
    }

    /* The vertical scroll bar. */
    if(w->vbar)
    {
        sap_rect bar = {r.x + c.x + c.w, r.y + c.y, SAP_WIN_BOX, c.h};

        sap_draw_vscrollbar(s, bar, theme, w->v);
    }

    /* The horizontal scroll bar. */
    if(w->hbar)
    {
        sap_rect bar = {r.x + c.x, r.y + c.y + c.h, c.w, SAP_WIN_BOX};

        sap_draw_hscrollbar(s, bar, theme, w->h);
    }

    /* The square where the two bars meet, a box of the bars' look. */
    if(w->vbar && w->hbar)
        draw_box(s, (sap_rect){r.x + c.x + c.w, r.y + c.y + c.h, SAP_WIN_BOX, SAP_WIN_BOX}, theme, false);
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
    uint8_t   last_buttons; ///< The buttons of the last mouse event given out, for duplicate moves.
};

sap_event_queue *sap_event_queue_new(void)
{
    sap_event_queue *q = calloc(1, sizeof(sap_event_queue));

    if(!q) return NULL;

    q->double_click_ms = 400;
    q->last_press      = -100000;
    q->last_x          = -1;
    q->last_y          = -1;
    q->last_buttons    = 0xff;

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
    /* The events already given out leave their places, so only the waiting ones fill the queue. */
    if(q->count >= SAP_EVENT_QUEUE_SIZE && q->next > 0)
    {
        q->count -= q->next;
        memmove(q->events, q->events + q->next, (size_t)q->count * sizeof(sap_event));
        q->next = 0;
    }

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

void sap_event_queue_redraw(sap_event_queue *q, sap_rect r, sap_window *w)
{
    if(!q || r.w <= 0 || r.h <= 0) return;

    /* Coalesces with a redraw already waiting, so a repaint storm cannot fill the queue and drop the
     * events that matter (D253): one pending redraw a queue and window, its rectangle the union of all.
     * A redraw that names a window coalesces only with one naming the same window, so a repair of one
     * window is not answered with a redraw of another (D446). */
    for(int i = q->next; i < q->count; i++)
    {
        if(q->events[i].kind == SAP_EVENT_REDRAW && q->events[i].window == w)
        {
            q->events[i].rect = sap_rect_union(q->events[i].rect, r);
            return;
        }
    }

    queue_push(q, (sap_event){.kind = SAP_EVENT_REDRAW, .window = w, .rect = r});
}

bool sap_event_queue_redraw_waits(const sap_event_queue *q, const sap_window *w)
{
    if(!q) return false;

    for(int i = q->next; i < q->count; i++)
        if(q->events[i].kind == SAP_EVENT_REDRAW && (!q->events[i].window || q->events[i].window == w)) return true;

    return false;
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

    q->last_x       = x;
    q->last_y       = y;
    q->last_buttons = buttons;

    queue_push(q, e);
}

void sap_event_queue_release(sap_event_queue *q, int x, int y, uint8_t buttons, uint8_t modifiers)
{
    if(!q) return;

    q->down = false;

    q->last_x       = x;
    q->last_y       = y;
    q->last_buttons = buttons;

    queue_push(q, (sap_event){.kind = SAP_EVENT_MOUSE, .x = x, .y = y, .buttons = buttons, .modifiers = modifiers});
}

void sap_event_queue_move(sap_event_queue *q, int x, int y, uint8_t buttons, uint8_t modifiers)
{
    if(!q) return;

    /* Only an exact duplicate of the last mouse event given out is dropped: a button changing at the same
     * position is a transition (a release at a still pointer) and must be given out. */
    if(x == q->last_x && y == q->last_y && buttons == q->last_buttons) return;

    q->last_x       = x;
    q->last_y       = y;
    q->last_buttons = buttons;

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
