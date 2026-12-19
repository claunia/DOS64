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
 * @file gfx.c
 * @brief MAXVIEW's drawing: rectangles, lines, patterns, text and bitmaps on a 16-colour surface, clipped.
 */

#include <string.h>

#include "gfx.h"

const gfx_pattern gfx_solid = {
    {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}
};
const gfx_pattern gfx_half = {
    {0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55}
};

void gfx_init(gfx_surface *s, uint8_t *pixels, int pitch, int width, int height)
{
    s->pixels = pixels;
    s->pitch  = pitch;
    s->width  = width;
    s->height = height;
    gfx_unclip(s);
}

void gfx_unclip(gfx_surface *s) { s->clip = (gfx_rect){0, 0, s->width, s->height}; }

gfx_rect gfx_intersect(gfx_rect a, gfx_rect b)
{
    int left = a.x > b.x ? a.x : b.x, top = a.y > b.y ? a.y : b.y;
    int right = a.x + a.w < b.x + b.w ? a.x + a.w : b.x + b.w, bottom = a.y + a.h < b.y + b.h ? a.y + a.h : b.y + b.h;

    if(right <= left || bottom <= top) return (gfx_rect){left, top, 0, 0};

    return (gfx_rect){left, top, right - left, bottom - top};
}

bool gfx_contains(gfx_rect r, int x, int y) { return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h; }

void gfx_clip(gfx_surface *s, gfx_rect r) { s->clip = gfx_intersect(r, (gfx_rect){0, 0, s->width, s->height}); }

void gfx_pixel(gfx_surface *s, int x, int y, uint8_t colour)
{
    if(gfx_contains(s->clip, x, y)) s->pixels[(size_t)y * s->pitch + x] = colour;
}

void gfx_fill(gfx_surface *s, gfx_rect r, uint8_t colour)
{
    r = gfx_intersect(r, s->clip);

    for(int y = r.y; y < r.y + r.h; y++) memset(s->pixels + (size_t)y * s->pitch + r.x, colour, (size_t)r.w);
}

void gfx_hline(gfx_surface *s, int x, int y, int w, uint8_t colour) { gfx_fill(s, (gfx_rect){x, y, w, 1}, colour); }

void gfx_vline(gfx_surface *s, int x, int y, int h, uint8_t colour) { gfx_fill(s, (gfx_rect){x, y, 1, h}, colour); }

void gfx_frame(gfx_surface *s, gfx_rect r, int thickness, uint8_t colour)
{
    gfx_fill(s, (gfx_rect){r.x, r.y, r.w, thickness}, colour);
    gfx_fill(s, (gfx_rect){r.x, r.y + r.h - thickness, r.w, thickness}, colour);
    gfx_fill(s, (gfx_rect){r.x, r.y, thickness, r.h}, colour);
    gfx_fill(s, (gfx_rect){r.x + r.w - thickness, r.y, thickness, r.h}, colour);
}

void gfx_pattern_fill(gfx_surface *s, gfx_rect r, const gfx_pattern *pattern, uint8_t foreground, uint8_t background)
{
    r = gfx_intersect(r, s->clip);

    for(int y = r.y; y < r.y + r.h; y++)
    {
        uint8_t  row = pattern->rows[y & 7];
        uint8_t *at  = s->pixels + (size_t)y * s->pitch;

        for(int x = r.x; x < r.x + r.w; x++) at[x] = row & (0x80 >> (x & 7)) ? foreground : background;
    }
}

void gfx_pattern_fill_over(gfx_surface *s, gfx_rect r, const gfx_pattern *pattern, uint8_t foreground)
{
    r = gfx_intersect(r, s->clip);

    for(int y = r.y; y < r.y + r.h; y++)
    {
        uint8_t  row = pattern->rows[y & 7];
        uint8_t *at  = s->pixels + (size_t)y * s->pitch;

        for(int x = r.x; x < r.x + r.w; x++)
            if(row & (0x80 >> (x & 7))) at[x] = foreground;
    }
}

void gfx_invert(gfx_surface *s, gfx_rect r)
{
    r = gfx_intersect(r, s->clip);

    for(int y = r.y; y < r.y + r.h; y++)
    {
        uint8_t *at = s->pixels + (size_t)y * s->pitch;

        for(int x = r.x; x < r.x + r.w; x++) at[x] ^= 0x0F;
    }
}

/** Draws @p rows of 8-pixel rows, @p bytes a row, from @p x, @p y: @p mask's set pixels, foreground where @p image's
 *  are set. A NULL mask draws every pixel; a negative background leaves the clear ones. */
static void draw_bits(gfx_surface *s, int x, int y, int width, int rows, const uint8_t *mask, const uint8_t *image,
                      int foreground, int background)
{
    int bytes = (width + 7) / 8;

    for(int row = 0; row < rows; row++)
    {
        int py = y + row;

        if(py < s->clip.y || py >= s->clip.y + s->clip.h) continue;

        for(int column = 0; column < width; column++)
        {
            int     px  = x + column;
            uint8_t bit = (uint8_t)(0x80 >> (column & 7));
            size_t  at  = (size_t)row * bytes + column / 8;

            if(px < s->clip.x || px >= s->clip.x + s->clip.w) continue;

            if(mask && !(mask[at] & bit)) continue;

            if(image[at] & bit)
                s->pixels[(size_t)py * s->pitch + px] = (uint8_t)foreground;
            else if(background >= 0)
                s->pixels[(size_t)py * s->pitch + px] = (uint8_t)background;
        }
    }
}

int gfx_text(gfx_surface *s, const gfx_font *font, int x, int y, const char *text, size_t length, int foreground,
             int background)
{
    for(size_t i = 0; i < length; i++, x += 8)
        draw_bits(s, x, y, 8, font->height, NULL, font->glyphs + (size_t)(uint8_t)text[i] * font->height, foreground,
                  background);

    return x;
}

void gfx_bitmap_draw(gfx_surface *s, const gfx_bitmap *b, int x, int y, uint8_t foreground, uint8_t background)
{ draw_bits(s, x, y, b->width, b->height, b->mask, b->image, foreground, background); }

void gfx_copy(gfx_surface *s, gfx_rect r, int x, int y)
{
    r = gfx_intersect(r, (gfx_rect){0, 0, s->width, s->height});

    gfx_rect to = gfx_intersect((gfx_rect){x, y, r.w, r.h}, (gfx_rect){0, 0, s->width, s->height});

    // Rows in the order that does not overwrite those still to copy.
    int dx = to.x - x, dy = to.y - y, w = to.w, h = to.h;

    if(y <= r.y)
        for(int row = 0; row < h; row++)
            memmove(s->pixels + (size_t)(to.y + row) * s->pitch + to.x,
                    s->pixels + (size_t)(r.y + dy + row) * s->pitch + r.x + dx, (size_t)w);
    else
        for(int row = h - 1; row >= 0; row--)
            memmove(s->pixels + (size_t)(to.y + row) * s->pitch + to.x,
                    s->pixels + (size_t)(r.y + dy + row) * s->pitch + r.x + dx, (size_t)w);
}

size_t gfx_save_size(gfx_rect r) { return r.w > 0 && r.h > 0 ? (size_t)r.w * (size_t)r.h : 0; }

void gfx_save(const gfx_surface *s, gfx_rect r, uint8_t *buffer)
{
    for(int y = 0; y < r.h; y++)
        for(int x = 0; x < r.w; x++)
        {
            int px = r.x + x, py = r.y + y;

            buffer[(size_t)y * r.w + x] =
                px >= 0 && py >= 0 && px < s->width && py < s->height ? s->pixels[(size_t)py * s->pitch + px] : 0;
        }
}

void gfx_restore(gfx_surface *s, gfx_rect r, const uint8_t *buffer)
{
    for(int y = 0; y < r.h; y++)
        for(int x = 0; x < r.w; x++)
        {
            int px = r.x + x, py = r.y + y;

            if(px >= 0 && py >= 0 && px < s->width && py < s->height)
                s->pixels[(size_t)py * s->pitch + px] = buffer[(size_t)y * r.w + x];
        }
}

void gfx_dotted_hline(gfx_surface *s, int x, int y, int w, uint8_t colour)
{
    for(int i = 0; i < w; i += 2) gfx_pixel(s, x + i, y, colour);
}

void gfx_disc(gfx_surface *s, int cx, int cy, int r, uint8_t colour)
{
    for(int dy = -r; dy <= r; dy++)
        for(int dx = -r; dx <= r; dx++)
            if(dx * dx + dy * dy <= r * r + r) gfx_pixel(s, cx + dx, cy + dy, colour);
}

void gfx_circle(gfx_surface *s, int cx, int cy, int r, uint8_t colour)
{
    for(int dy = -r; dy <= r; dy++)
        for(int dx = -r; dx <= r; dx++)
        {
            int d = dx * dx + dy * dy;

            if(d <= r * r + r && d > (r - 1) * (r - 1) + (r - 1)) gfx_pixel(s, cx + dx, cy + dy, colour);
        }
}