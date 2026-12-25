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
 * @file sap_compat.c
 * @brief MAXVIEW's compatibility layer: its gfx_* and input_* interfaces carried to SAPPHIRE.EXE over the bindings
 * (D402, D403).
 *
 * Each gfx_* call maps to the Sapphire binding of the same operation, with MAXVIEW's 16-colour index translated
 * through the palette to the RGBA the bindings take. Text and bitmaps are uploaded to the host on first use and
 * drawn by handle thereafter. Events come from sap_event_wait(); the double-click detection MAXVIEW's input.c did
 * with dos64_ticks() is done here on the event stream.
 */

#include <stdlib.h>
#include <string.h>

#include <sapphire/sapphire.h>

#include "sap_compat.h"

/* ----- The palette: GFX_* index to Sapphire RGBA. GEM's 16 colours. */

static const sap_colour gem_palette[16] = {
    {0x00, 0x00, 0x00, 0xFF},  // GFX_BLACK
    {0x00, 0x00, 0xAA, 0xFF},  // GFX_BLUE
    {0x00, 0xAA, 0x00, 0xFF},  // GFX_GREEN
    {0x00, 0xAA, 0xAA, 0xFF},  // GFX_CYAN
    {0xAA, 0x00, 0x00, 0xFF},  // GFX_RED
    {0xAA, 0x00, 0xAA, 0xFF},  // GFX_MAGENTA
    {0xAA, 0x55, 0x00, 0xFF},  // GFX_BROWN
    {0xAA, 0xAA, 0xAA, 0xFF},  // GFX_LIGHT_GRAY
    {0x55, 0x55, 0x55, 0xFF},  // GFX_DARK_GRAY
    {0x55, 0x55, 0xFF, 0xFF},  // GFX_LIGHT_BLUE
    {0x55, 0xFF, 0x55, 0xFF},  // GFX_LIGHT_GREEN
    {0x55, 0xFF, 0xFF, 0xFF},  // GFX_LIGHT_CYAN
    {0xFF, 0x55, 0x55, 0xFF},  // GFX_LIGHT_RED
    {0xFF, 0x55, 0xFF, 0xFF},  // GFX_LIGHT_MAGENTA
    {0xFF, 0xFF, 0x55, 0xFF},  // GFX_YELLOW
    {0xFF, 0xFF, 0xFF, 0xFF},  // GFX_WHITE
};

const gfx_pattern gfx_solid = {{0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}};
const gfx_pattern gfx_half  = {{0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55}};

/** The connection and screen surface, for the input side. */
static sap_handle  *the_handle;
static sap_surface *the_screen;

static sap_colour to_sap(uint8_t index) { return gem_palette[index & 0x0F]; }

static sap_rect to_sap_rect(gfx_rect r) { return (sap_rect){r.x, r.y, r.w, r.h}; }

bool gfx_open(gfx_surface *s, sap_handle *h, int width, int height)
{
    memset(s, 0, sizeof(*s));

    s->h      = h;
    s->screen = sap_draw_screen(h);

    if(!s->screen) return false;

    s->width  = width;
    s->height = height;
    s->clip   = (gfx_rect){0, 0, width, height};

    memcpy(s->palette, gem_palette, sizeof(gem_palette));

    the_handle = h;
    the_screen = s->screen;

    return true;
}

void gfx_close(gfx_surface *s)
{
    (void)s;
    the_handle = NULL;
    the_screen = NULL;
}

void gfx_init(gfx_surface *s, uint8_t *pixels, int pitch, int width, int height)
{
    /* Not used in the .APP: the host owns the screen. Kept for the interface. */
    (void)pixels;
    (void)pitch;
    s->width  = width;
    s->height = height;
    s->clip   = (gfx_rect){0, 0, width, height};
}

void gfx_clip(gfx_surface *s, gfx_rect r)
{
    /* Intersect with the current clip, as gfx.c did. */
    gfx_rect c = gfx_intersect(s->clip, r);
    s->clip = c;
    sap_draw_clip(s->h, s->screen, to_sap_rect(c));
}

void gfx_unclip(gfx_surface *s)
{
    s->clip = (gfx_rect){0, 0, s->width, s->height};
    sap_draw_unclip(s->h, s->screen);
}

gfx_rect gfx_intersect(gfx_rect a, gfx_rect b)
{
    int left = a.x > b.x ? a.x : b.x, top = a.y > b.y ? a.y : b.y;
    int right = a.x + a.w < b.x + b.w ? a.x + a.w : b.x + b.w, bottom = a.y + a.h < b.y + b.h ? a.y + a.h : b.y + b.h;

    if(right <= left || bottom <= top) return (gfx_rect){left, top, 0, 0};

    return (gfx_rect){left, top, right - left, bottom - top};
}

bool gfx_contains(gfx_rect r, int x, int y) { return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h; }

void gfx_pixel(gfx_surface *s, int x, int y, uint8_t colour)
{
    if(!gfx_contains(s->clip, x, y)) return;
    sap_draw_pixel(s->h, s->screen, x, y, to_sap(colour));
}

/** Maps an RGBA colour back to the nearest palette index. */
static uint8_t nearest_index(const gfx_surface *s, sap_colour c)
{
    uint8_t best = 0;
    int     best_dist = 0x7FFFFFFF;

    for(int i = 0; i < 16; i++)
    {
        int dr = (int)c.r - (int)s->palette[i].r;
        int dg = (int)c.g - (int)s->palette[i].g;
        int db = (int)c.b - (int)s->palette[i].b;
        int dist = dr * dr + dg * dg + db * db;

        if(dist < best_dist)
        {
            best_dist = dist;
            best = (uint8_t)i;
        }
    }

    return best;
}

uint8_t gfx_get_pixel(gfx_surface *s, int x, int y)
{
    sap_colour c = sap_draw_get_pixel(s->h, s->screen, x, y);
    return nearest_index(s, c);
}

void gfx_fill(gfx_surface *s, gfx_rect r, uint8_t colour)
{
    gfx_rect c = gfx_intersect(s->clip, r);
    if(c.w <= 0 || c.h <= 0) return;
    sap_draw_fill(s->h, s->screen, to_sap_rect(c), to_sap(colour));
}

void gfx_hline(gfx_surface *s, int x, int y, int w, uint8_t colour)
{
    if(y < s->clip.y || y >= s->clip.y + s->clip.h) return;
    int x0 = x < s->clip.x ? s->clip.x : x;
    int x1 = x + w > s->clip.x + s->clip.w ? s->clip.x + s->clip.w : x + w;
    if(x1 <= x0) return;
    sap_draw_hline(s->h, s->screen, x0, y, x1 - x0, to_sap(colour));
}

void gfx_vline(gfx_surface *s, int x, int y, int h, uint8_t colour)
{
    if(x < s->clip.x || x >= s->clip.x + s->clip.w) return;
    int y0 = y < s->clip.y ? s->clip.y : y;
    int y1 = y + h > s->clip.y + s->clip.h ? s->clip.y + s->clip.h : y + h;
    if(y1 <= y0) return;
    sap_draw_vline(s->h, s->screen, x, y0, y1 - y0, to_sap(colour));
}

void gfx_frame(gfx_surface *s, gfx_rect r, int thickness, uint8_t colour)
{
    sap_draw_frame(s->h, s->screen, to_sap_rect(r), thickness, to_sap(colour));
}

void gfx_pattern_fill(gfx_surface *s, gfx_rect r, const gfx_pattern *pattern, uint8_t foreground, uint8_t background)
{
    sap_pattern p;
    memcpy(p.rows, pattern->rows, 8);
    sap_draw_pattern_fill(s->h, s->screen, to_sap_rect(r), &p, to_sap(foreground), to_sap(background));
}

void gfx_pattern_fill_over(gfx_surface *s, gfx_rect r, const gfx_pattern *pattern, uint8_t foreground)
{
    sap_pattern p;
    memcpy(p.rows, pattern->rows, 8);
    sap_draw_pattern_fill_over(s->h, s->screen, to_sap_rect(r), &p, to_sap(foreground));
}

void gfx_invert(gfx_surface *s, gfx_rect r)
{
    sap_draw_invert(s->h, s->screen, to_sap_rect(r));
}

int gfx_text(gfx_surface *s, const gfx_font *font, int x, int y, const char *text, size_t length, int foreground,
             int background)
{
    /* Upload the font on first use; the host keeps it by handle. */
    gfx_font *f = (gfx_font *)font;

    if(!f->handle && f->glyphs)
        f->handle = sap_font_upload(s->h, f->height, f->glyphs);

    if(!f->handle)
    {
        /* Fall back to pixel-by-pixel: draw each glyph's set pixels. */
        int cx = x;

        for(size_t i = 0; i < length; i++)
        {
            uint8_t           ch    = (uint8_t)text[i];
            const uint8_t    *glyph = f->glyphs + ch * f->height;

            for(int row = 0; row < f->height; row++)
            {
                uint8_t bits = glyph[row];

                for(int col = 0; col < 8; col++)
                {
                    if(bits & (0x80 >> col))
                        gfx_pixel(s, cx + col, y + row, (uint8_t)foreground);
                    else if(background >= 0)
                        gfx_pixel(s, cx + col, y + row, (uint8_t)background);
                }
            }

            cx += 8;
        }

        return cx;
    }

    return sap_draw_text(s->h, s->screen, f->handle, x, y, text, length, to_sap((uint8_t)foreground),
                         background >= 0 ? to_sap((uint8_t)background) : (sap_colour){0, 0, 0, 0});
}

void gfx_bitmap_draw(gfx_surface *s, const gfx_bitmap *b, int x, int y, uint8_t foreground, uint8_t background)
{
    gfx_bitmap *bm = (gfx_bitmap *)b;

    if(!bm->handle && bm->mask && bm->image)
    {
        sap_1bit_bitmap sb = {bm->width, bm->height, bm->mask, bm->image};
        bm->handle = sap_draw_bitmap_upload(s->h, &sb);
    }

    if(!bm->handle)
    {
        /* Fall back to pixel-by-pixel. */
        int row_bytes = bm->width / 8;

        for(int row = 0; row < bm->height; row++)
        {
            const uint8_t *mask_row  = bm->mask + row * row_bytes;
            const uint8_t *image_row = bm->image + row * row_bytes;

            for(int col = 0; col < bm->width; col++)
            {
                uint8_t mask_bit  = mask_row[col / 8] & (0x80 >> (col % 8));
                uint8_t image_bit = image_row[col / 8] & (0x80 >> (col % 8));

                if(mask_bit)
                    gfx_pixel(s, x + col, y + row, image_bit ? foreground : background);
            }
        }

        return;
    }

    sap_draw_bitmap_draw(s->h, s->screen, bm->handle, x, y, to_sap(foreground), to_sap(background));
}

void gfx_copy(gfx_surface *s, gfx_rect r, int x, int y)
{
    sap_draw_copy(s->h, s->screen, x, y, s->screen, to_sap_rect(r));
}

size_t gfx_save_size(gfx_rect r) { return (size_t)(r.w * r.h); }

void gfx_save(const gfx_surface *s, gfx_rect r, uint8_t *buffer)
{
    /* Read each pixel through the host. Slow, but correct. */
    gfx_surface *sw = (gfx_surface *)s;

    for(int row = 0; row < r.h; row++)
        for(int col = 0; col < r.w; col++)
        {
            sap_colour c = sap_draw_get_pixel(sw->h, sw->screen, r.x + col, r.y + row);
            buffer[row * r.w + col] = nearest_index(sw, c);
        }
}

void gfx_restore(gfx_surface *s, gfx_rect r, const uint8_t *buffer)
{
    for(int row = 0; row < r.h; row++)
        for(int col = 0; col < r.w; col++)
            gfx_pixel(s, r.x + col, r.y + row, buffer[row * r.w + col]);
}

void gfx_dotted_hline(gfx_surface *s, int x, int y, int w, uint8_t colour)
{
    sap_draw_dotted_hline(s->h, s->screen, x, y, w, to_sap(colour));
}

void gfx_disc(gfx_surface *s, int cx, int cy, int r, uint8_t colour)
{
    sap_draw_disc(s->h, s->screen, cx, cy, r, to_sap(colour));
}

void gfx_circle(gfx_surface *s, int cx, int cy, int r, uint8_t colour)
{
    sap_draw_circle(s->h, s->screen, cx, cy, r, to_sap(colour));
}

void gfx_present(gfx_surface *s, gfx_rect r)
{
    if(r.w <= 0 || r.h <= 0) return;
    sap_draw_flush(s->h, to_sap_rect(r));
}

/* ----- Events, over sap_event_wait(). */

static int64_t double_click_ms = 400;
#define DOUBLE_NEAR 4

static int     last_x = -1, last_y = -1;
static int64_t last_press = -100000;
static int     press_x, press_y;
static bool    button_down;

void input_open(sap_handle *h)
{
    the_handle = h;
    last_x = last_y = -1;
    last_press = -100000;
    button_down = false;
}

static unsigned translate_modifiers(uint8_t sap_mods)
{
    unsigned shift = 0;
    if(sap_mods & SAP_MOD_SHIFT) shift |= INPUT_SHIFT;
    if(sap_mods & SAP_MOD_CTRL)  shift |= INPUT_CTRL;
    if(sap_mods & SAP_MOD_ALT)   shift |= INPUT_ALT;
    return shift;
}

void input_next(event *e, unsigned milliseconds)
{
    if(!the_handle)
    {
        *e = (event){.kind = EVENT_NONE};
        return;
    }

    sap_event se;
    sap_event_wait(the_handle, &se, milliseconds);

    *e = (event){.kind = EVENT_NONE, .x = last_x, .y = last_y};

    switch(se.kind)
    {
        case SAP_EVENT_KEY:
            e->kind  = EVENT_KEY;
            e->key   = se.key;
            e->shift = translate_modifiers(se.modifiers);
            e->x     = last_x;
            e->y     = last_y;
            break;

        case SAP_EVENT_MOUSE:
            e->x       = se.x;
            e->y       = se.y;
            e->buttons = se.buttons;
            e->shift   = translate_modifiers(se.modifiers);

            /* Detect press, release, double-click and move from the button state change. */
            bool now_down = (se.buttons & SAP_MOUSE_LEFT) != 0;

            if(now_down && !button_down)
            {
                int64_t now = (int64_t)se.x;  /* Placeholder: the host's timer resolution. */

                e->kind = EVENT_PRESS;

                /* Double-click: a second press soon after, near the first. */
                if(last_press > 0 && labs(now - last_press) < (int64_t)double_click_ms &&
                   abs(se.x - press_x) <= DOUBLE_NEAR && abs(se.y - press_y) <= DOUBLE_NEAR)
                {
                    e->kind = EVENT_DOUBLE;
                    last_press = -100000;
                }
                else
                {
                    last_press = now;
                    press_x = se.x;
                    press_y = se.y;
                }
            }
            else if(!now_down && button_down)
                e->kind = EVENT_RELEASE;
            else
                e->kind = EVENT_MOVE;

            button_down = now_down;
            last_x = se.x;
            last_y = se.y;
            break;

        default:
            e->kind = EVENT_NONE;
            break;
    }
}

void input_double_click(unsigned milliseconds) { double_click_ms = milliseconds; }
