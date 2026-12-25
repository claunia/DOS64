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
 * @file ui.c
 * @brief MAXVIEW's window frames and colour themes, as the ViewMAX User Guide describes them.
 *
 * The look is ViewMAX/2's on VGA: raised things have a black border, a light top and left edge, a dark bottom and
 * right edge and a patterned face; title bars bear their title in a white box; underlined letters have a red bar
 * under them (D229). Drawing goes through Sapphire's sap_draw_* bindings (D402).
 */

#include <stdlib.h>
#include <string.h>

#include "ui.h"

#define BOX          17  ///< Close, resize and scroll arrow boxes, and scroll bars' width.

/** The transparent colour, for text backgrounds that leave what is under them (gfx_text's background -1). */
#define TRANS ((sap_colour){0, 0, 0, 0})

/** Ensures @p font is uploaded to the host and returns its handle, uploading on first use as gfx_text did. */
static sap_font *ensure_font(gfx_surface *g, const gfx_font *font)
{
    gfx_font *f = (gfx_font *)font;

    if(!f->handle && f->glyphs)
        f->handle = sap_font_upload(g->h, f->height, f->glyphs);

    return f->handle;
}

ui_theme ui_default_theme(void)
{
    // ViewMAX's Color scheme in GEM's palette, which MAXVIEW loads (schemes.c), as its colour set 1 gives it.
    return (ui_theme){
        .text         = GFX_BLACK,
        .paper        = GFX_WHITE,
        .mnemonic     = GFX_LIGHT_RED,
        .highlight    = GFX_WHITE,
        .shadow       = GFX_DARK_GRAY,
        .desktop      = {SAP_PATTERN_HALF, GFX_LIGHT_BLUE, GFX_LIGHT_GRAY},
        .face         = {SAP_PATTERN_HALF, GFX_LIGHT_CYAN, GFX_LIGHT_GRAY},
        .title        = {{{0xAA, 0x77, 0xAA, 0xDD, 0xAA, 0x77, 0xAA, 0xDD}}, GFX_LIGHT_BLUE, GFX_LIGHT_CYAN},
        .inactive     = {SAP_PATTERN_HALF, GFX_LIGHT_CYAN,      GFX_WHITE},
        .info         = {SAP_PATTERN_HALF, GFX_LIGHT_GRAY,      GFX_WHITE},
        .track        = {{{0x00, 0x55, 0x00, 0x55, 0x00, 0x55, 0x00, 0x55}}, GFX_LIGHT_CYAN, GFX_LIGHT_GRAY},
        .dialog_title = {{{0x44, 0x00, 0x11, 0x00, 0x44, 0x00, 0x11, 0x00}},      GFX_BLACK,      GFX_WHITE},
    };
}

/** Fills @p r with the ui_fill @p f, through Sapphire (D402). */
static void fill(ui *u, gfx_rect r, const ui_fill *f)
{
    gfx_surface *g  = u->g;
    sap_handle  *sh = g->h;
    sap_surface *ss = g->screen;

    sap_draw_pattern_fill(sh, ss, (sap_rect){r.x, r.y, r.w, r.h}, &f->pattern, g->palette[f->foreground & 0x0F],
                          g->palette[f->background & 0x0F]);
}

/** Greys out what was drawn in @p r in colour @p ink: every other one of its pixels becomes @p paper. */
static void dim(ui *u, gfx_rect r, uint8_t ink, uint8_t paper)
{
    gfx_surface *g  = u->g;
    sap_handle  *sh = g->h;
    sap_surface *ss = g->screen;
    sap_colour   ink_c   = g->palette[ink & 0x0F];
    sap_colour   paper_c = g->palette[paper & 0x0F];

    sap_rect c = sap_rect_intersect((sap_rect){r.x, r.y, r.w, r.h},
                                    (sap_rect){g->clip.x, g->clip.y, g->clip.w, g->clip.h});

    for(int y = c.y; y < c.y + c.h; y++)
        for(int x = c.x; x < c.x + c.w; x++)
        {
            sap_colour px = sap_draw_get_pixel(sh, ss, x, y);

            if(px.r == ink_c.r && px.g == ink_c.g && px.b == ink_c.b && ((x + y) & 1))
                sap_draw_pixel(sh, ss, x, y, paper_c);
        }
}

/** A raised box: a black border, the light and dark edges, and the face; corners rounded when asked. */
static void raised(ui *u, gfx_rect r, bool round)
{
    gfx_surface *g  = u->g;
    sap_handle  *sh = g->h;
    sap_surface *ss = g->screen;
    const ui_theme *t = &u->theme;
    sap_colour text_c      = g->palette[t->text & 0x0F];
    sap_colour highlight_c = g->palette[t->highlight & 0x0F];
    sap_colour shadow_c    = g->palette[t->shadow & 0x0F];
    sap_colour paper_c     = g->palette[t->paper & 0x0F];

    fill(u, (gfx_rect){r.x + 1, r.y + 1, r.w - 2, r.h - 2}, &t->face);
    sap_draw_frame(sh, ss, (sap_rect){r.x, r.y, r.w, r.h}, 1, text_c);
    sap_draw_hline(sh, ss, r.x + 1, r.y + 1, r.w - 3, highlight_c);
    sap_draw_vline(sh, ss, r.x + 1, r.y + 1, r.h - 3, highlight_c);
    sap_draw_hline(sh, ss, r.x + 1, r.y + r.h - 2, r.w - 2, shadow_c);
    sap_draw_vline(sh, ss, r.x + r.w - 2, r.y + 1, r.h - 2, shadow_c);

    if(round)
    {
        // The corners are left to what is under them.
        sap_draw_pixel(sh, ss, r.x, r.y, paper_c);
        sap_draw_pixel(sh, ss, r.x + r.w - 1, r.y, paper_c);
        sap_draw_pixel(sh, ss, r.x, r.y + r.h - 1, paper_c);
        sap_draw_pixel(sh, ss, r.x + r.w - 1, r.y + r.h - 1, paper_c);
    }
}

/** A title in a white box centred in @p r, dimmed when @p dimmed. */
static void boxed_title(ui *u, gfx_rect r, const char *title, bool boxed, bool dimmed)
{
    gfx_surface *g  = u->g;
    sap_handle  *sh = g->h;
    sap_surface *ss = g->screen;
    const ui_theme *t = &u->theme;
    sap_colour text_c  = g->palette[t->text & 0x0F];
    sap_colour paper_c = g->palette[t->paper & 0x0F];

    int w = (int)strlen(title) * 8, x = r.x + (r.w - w) / 2, y = r.y + (r.h - UI_LINE) / 2;

    if(boxed) sap_draw_fill(sh, ss, (sap_rect){x - 4, r.y, w + 8, r.h}, paper_c);

    sap_draw_text(sh, ss, ensure_font(g, u->font), x, y, title, strlen(title), text_c, TRANS);

    if(dimmed) dim(u, (gfx_rect){x, y, w, UI_LINE}, t->text, t->paper);
}

// ----- Windows

static int title_height(void) { return BOX; }

gfx_rect ui_window_content(const ui_window *w)
{
    int top   = 1 + title_height() + 1 + (w->info ? BOX + 1 : 0);
    int right = w->vbar ? BOX : 0, bottom = w->hbar ? BOX : 0;

    return (gfx_rect){w->r.x + 1, w->r.y + top, w->r.w - 2 - right, w->r.h - top - 1 - bottom};
}

void ui_slider(int track, ui_scroll s, int *start, int *length)
{
    if(s.total <= s.visible || s.total <= 0)
    {
        *start  = 0;
        *length = track;
        return;
    }

    *length = (int)((long long)track * s.visible / s.total);

    if(*length < 8) *length = 8;
    if(*length > track) *length = track;

    int room  = track - *length;
    int first = s.first < 0 ? 0 : s.first > s.total - s.visible ? s.total - s.visible : s.first;

    *start = (int)((long long)room * first / (s.total - s.visible));
}

int ui_slider_first(int track, ui_scroll s, int start)
{
    int length, dummy;

    ui_slider(track, s, &dummy, &length);

    int room = track - length;

    if(room <= 0 || s.total <= s.visible) return 0;

    if(start < 0) start = 0;
    if(start > room) start = room;

    return (int)(((long long)start * (s.total - s.visible) + room / 2) / room);
}

/** The vertical scroll bar's track, between its arrows. */
static gfx_rect vtrack(const ui_window *w)
{
    gfx_rect c = ui_window_content(w);

    return (gfx_rect){c.x + c.w, c.y + BOX, BOX, c.h - 2 * BOX};
}

static gfx_rect htrack(const ui_window *w)
{
    gfx_rect c = ui_window_content(w);

    return (gfx_rect){c.x + BOX, c.y + c.h, c.w - 2 * BOX, BOX};
}

ui_part ui_window_part(const ui_window *w, int x, int y)
{
    if(!sap_rect_contains(w->r, x, y)) return UI_NOWHERE;

    gfx_rect title = {w->r.x + 1, w->r.y + 1, w->r.w - 2, title_height()};

    if(sap_rect_contains(title, x, y))
    {
        if(w->close && x < title.x + BOX) return UI_CLOSE;
        if(w->resize && x >= title.x + title.w - BOX) return UI_RESIZE;

        return UI_TITLE;
    }

    gfx_rect c = ui_window_content(w);

    if(w->info && y < c.y) return UI_INFO;

    if(sap_rect_contains(c, x, y)) return UI_CONTENT;

    if(w->vbar && x >= c.x + c.w && y >= c.y && y < c.y + c.h)
    {
        gfx_rect t = vtrack(w);
        int      start, length;

        if(y < t.y) return UI_UP;
        if(y >= t.y + t.h) return UI_DOWN;

        ui_slider(t.h, w->v, &start, &length);

        if(y < t.y + start) return UI_PAGE_UP;
        if(y >= t.y + start + length) return UI_PAGE_DOWN;

        return UI_VSLIDER;
    }

    if(w->hbar && y >= c.y + c.h && x >= c.x && x < c.x + c.w)
    {
        gfx_rect t = htrack(w);
        int      start, length;

        if(x < t.x) return UI_LEFT;
        if(x >= t.x + t.w) return UI_RIGHT;

        ui_slider(t.w, w->h, &start, &length);

        if(x < t.x + start) return UI_PAGE_LEFT;
        if(x >= t.x + start + length) return UI_PAGE_RIGHT;

        return UI_HSLIDER;
    }

    return UI_NOWHERE;
}

/** A box with a glyph drawn in it: the close and resize boxes, the scroll arrows. */
static void glyph_box(ui *u, gfx_rect r, char glyph)
{
    gfx_surface *g  = u->g;
    sap_handle  *sh = g->h;
    sap_surface *ss = g->screen;
    int          cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    sap_colour   ink = g->palette[u->theme.text & 0x0F];

    raised(u, r, false);

    switch(glyph)
    {
        case 'c':  // Close: a small upright bar.
            sap_draw_fill(sh, ss, (sap_rect){cx - 2, cy - 4, 4, 8}, ink);
            break;
        case 'r':  // Resize: a diamond.
            for(int i = 0; i < 4; i++) sap_draw_hline(sh, ss, cx - i, cy - 3 + i, 2 * i + 1, ink);
            for(int i = 0; i < 3; i++) sap_draw_hline(sh, ss, cx - 2 + i, cy + 1 + i, 5 - 2 * i, ink);
            break;
        case 'u':
            for(int i = 0; i < 4; i++) sap_draw_hline(sh, ss, cx - i, cy - 3 + i, 2 * i + 1, ink);
            sap_draw_fill(sh, ss, (sap_rect){cx - 1, cy + 1, 3, 3}, ink);
            break;
        case 'd':
            sap_draw_fill(sh, ss, (sap_rect){cx - 1, cy - 3, 3, 3}, ink);
            for(int i = 0; i < 4; i++) sap_draw_hline(sh, ss, cx - 3 + i, cy + i, 7 - 2 * i, ink);
            break;
        case 'l':
            for(int i = 0; i < 4; i++) sap_draw_vline(sh, ss, cx - 3 + i, cy - i, 2 * i + 1, ink);
            sap_draw_fill(sh, ss, (sap_rect){cx + 1, cy - 1, 3, 3}, ink);
            break;
        case 'g':
            sap_draw_fill(sh, ss, (sap_rect){cx - 3, cy - 1, 3, 3}, ink);
            for(int i = 0; i < 4; i++) sap_draw_vline(sh, ss, cx + i, cy - 3 + i, 7 - 2 * i, ink);
            break;
    }
}

static void scroll_bar(ui *u, gfx_rect track, ui_scroll s, bool vertical)
{
    gfx_surface *g  = u->g;
    sap_handle  *sh = g->h;
    sap_surface *ss = g->screen;

    int start, length;

    fill(u, track, &u->theme.track);
    ui_slider(vertical ? track.h : track.w, s, &start, &length);

    gfx_rect slider = vertical ? (gfx_rect){track.x + 2, track.y + start, track.w - 4, length}
                               : (gfx_rect){track.x + start, track.y + 2, length, track.h - 4};

    raised(u, slider, false);
}

void ui_window_draw(ui *u, const ui_window *w)
{
    gfx_surface *g  = u->g;
    sap_handle  *sh = g->h;
    sap_surface *ss = g->screen;
    const ui_theme *t = &u->theme;
    sap_colour text_c  = g->palette[t->text & 0x0F];
    sap_colour paper_c = g->palette[t->paper & 0x0F];

    gfx_rect title = {w->r.x + 1, w->r.y + 1, w->r.w - 2, title_height()};

    sap_draw_frame(sh, ss, (sap_rect){w->r.x, w->r.y, w->r.w, w->r.h}, 1, text_c);

    // The title bar: the active window's in its pattern, with its boxes; others' in theirs, dimmed by a white
    // checker over it, and the title dimmed.
    if(w->active)
        fill(u, title, &t->title);
    else
    {
        fill(u, title, &t->inactive);
        sap_draw_pattern_fill_over(sh, ss, (sap_rect){title.x, title.y, title.w, title.h}, &SAP_PATTERN_HALF,
                                   paper_c);
    }

    gfx_rect space = title;

    if(w->active && w->close)
    {
        glyph_box(u, (gfx_rect){title.x, title.y, BOX, BOX}, 'c');
        sap_draw_vline(sh, ss, title.x + BOX, title.y, BOX, text_c);
        space.x += BOX + 1;
        space.w -= BOX + 1;
    }

    if(w->active && w->resize)
    {
        glyph_box(u, (gfx_rect){title.x + title.w - BOX, title.y, BOX, BOX}, 'r');
        sap_draw_vline(sh, ss, title.x + title.w - BOX - 1, title.y, BOX, text_c);
        space.w -= BOX + 1;
    }

    if(w->title) boxed_title(u, space, w->title, true, !w->active);

    sap_draw_hline(sh, ss, w->r.x, title.y + title.h, w->r.w, text_c);

    gfx_rect c = ui_window_content(w);

    if(w->info)
    {
        gfx_rect info = {w->r.x + 1, title.y + title.h + 1, w->r.w - 2, BOX};

        fill(u, info, &t->info);
        sap_draw_text(sh, ss, ensure_font(g, u->font), info.x + 2, info.y, w->info, strlen(w->info), text_c, TRANS);
        sap_draw_hline(sh, ss, w->r.x, info.y + info.h, w->r.w, text_c);
    }

    if(w->vbar)
    {
        sap_draw_vline(sh, ss, c.x + c.w, c.y, c.h, text_c);
        glyph_box(u, (gfx_rect){c.x + c.w, c.y, BOX, BOX}, 'u');
        glyph_box(u, (gfx_rect){c.x + c.w, c.y + c.h - BOX, BOX, BOX}, 'd');
        scroll_bar(u, vtrack(w), w->v, true);
    }

    if(w->hbar)
    {
        sap_draw_hline(sh, ss, c.x, c.y + c.h, c.w, text_c);
        glyph_box(u, (gfx_rect){c.x, c.y + c.h, BOX, BOX}, 'l');
        glyph_box(u, (gfx_rect){c.x + c.w - BOX, c.y + c.h, BOX, BOX}, 'g');
        scroll_bar(u, htrack(w), w->h, false);
    }
}
