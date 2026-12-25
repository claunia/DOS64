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
 * @file graphics.c
 * @brief Graphics modes: surfaces in memory scaled onto the display, and the display itself.
 *
 * The classic modes are surfaces of one byte a pixel, whatever their depth, that graphics_flush() scales and centres
 * onto the display, drawing only the lines that changed since its last copy. Colours of 16-colour and smaller modes go
 * through the palette registers into the DAC; 256-colour modes index the DAC directly. 640x200 modes have their lines
 * doubled, for the shape of their pixels. The native mode is the framebuffer itself. Text in graphics modes is drawn
 * into the pixels with the screen's fonts, as the BIOS did.
 */

#include <base/string.h>

#include "audio/beep.h"
#include "console/graphics.h"
#include "console/screen.h"
#include "core/kernel.h"
#include "dev/framebuffer.h"
#include "mm/pmm.h"
#include "proc/umem.h"

#define MAX_SPAN 8192  ///< The widest display drawn.

static struct
{
    bool     active;
    bool     native;
    uint32_t width;
    uint32_t height;
    uint32_t bits;
    uint32_t cell_height;
    uint8_t *pixels;  ///< The surface, or NULL in the native mode.
    uint8_t *shadow;  ///< What the display shows of the surface.
    uint64_t physical;
    uint64_t pages;
    uint32_t scale_x;
    uint32_t scale_y;
    uint32_t origin_x;
    uint32_t origin_y;
    uint32_t cursor_column;
    uint32_t cursor_row;
    bool     everything;  ///< Draw every line and the border at the next flush.
    uint32_t colours[256];
} g;

static uint32_t span[MAX_SPAN];
static uint8_t  covered[MAX_SPAN];  ///< A line with the mouse cursor over it.

#define POINTER_SIZE 16

/// The mouse cursor (D066): 16x16 pixels, ANDed with the screen mask and XORed with the cursor mask, drawn over the
/// surface on the display without changing it. Lines it covered at the last flush are drawn again.
static struct
{
    volatile bool shown;
    int32_t       x, y;
    uint16_t      masks[32];
    volatile bool changed;  ///< Since the last flush.
    bool          drawn;
    int32_t       drawn_y;
} pointer;

bool graphics_active(void) { return g.active; }

bool graphics_native(void) { return g.native; }

uint32_t graphics_width(void) { return g.width; }

uint32_t graphics_height(void) { return g.height; }

uint32_t graphics_bits(void) { return g.bits; }

uint64_t graphics_physical(void) { return g.native ? framebuffer_physical() : g.physical; }

uint32_t graphics_pitch(void) { return g.native ? framebuffer_pitch() : g.width; }

uint64_t graphics_pages(void) { return g.native ? (framebuffer_size() + PAGE_SIZE - 1) / PAGE_SIZE : g.pages; }

uint32_t graphics_cell_height(void) { return g.cell_height; }

uint32_t graphics_columns(void) { return g.width / 8; }

uint32_t graphics_rows(void) { return g.height / g.cell_height; }

/** Lines are doubled in 640x200 modes, whose pixels are twice as tall as wide. */
static uint32_t line_factor(uint32_t width, uint32_t height) { return width == 640 && height == 200 ? 2 : 1; }

bool graphics_fits(uint32_t width, uint32_t height)
{
    return framebuffer_available() && width <= framebuffer_width() && width <= MAX_SPAN &&
           height * line_factor(width, height) <= framebuffer_height();
}

static void release(void)
{
    if(g.native)
        umem_unmap_physical(framebuffer_physical());
    else if(g.pixels)
    {
        umem_unmap_physical(g.physical);
        pmm_free(g.physical, g.pages);
        pmm_free(virt_to_phys(g.shadow), g.pages);
    }

    g.pixels = g.shadow = NULL;
    g.native = g.active = false;
}

bool graphics_enter(uint32_t width, uint32_t height, uint32_t bits)
{
    release();

    // A program drawing on the screen wants it seen.
    screen_logo_hide();

    if(!framebuffer_available()) return false;

    if(bits == 32)
    {
        // A blank screen cannot hide what the program draws on the display itself (D406).
        screen_set_blank(false);
        g.native = true;
        width    = framebuffer_width();
        height   = framebuffer_height();
    }
    else
    {
        if(!graphics_fits(width, height)) return false;

        uint64_t pages  = ((uint64_t)width * height + PAGE_SIZE - 1) / PAGE_SIZE;
        uint64_t pixels = pmm_alloc(pages), shadow = pixels ? pmm_alloc(pages) : 0;

        if(!shadow)
        {
            if(pixels) pmm_free(pixels, pages);

            return false;
        }

        g.physical = pixels;
        g.pages    = pages;
        g.pixels   = phys_to_virt(pixels);
        g.shadow   = phys_to_virt(shadow);
        base_memset(g.pixels, 0, pages * PAGE_SIZE);

        uint32_t factor = line_factor(width, height);
        uint32_t sx = framebuffer_width() / width, sy = framebuffer_height() / (height * factor);

        g.scale_x  = sx < sy ? sx : sy;
        g.scale_y  = g.scale_x * factor;
        g.origin_x = (framebuffer_width() - width * g.scale_x) / 2;
        g.origin_y = (framebuffer_height() - height * g.scale_y) / 2;
    }

    g.width         = width;
    g.height        = height;
    g.bits          = bits;
    g.cell_height   = height == 200 ? 8 : height == 350 ? 14 : 16;
    g.cursor_column = g.cursor_row = 0;
    g.active                       = true;
    pointer.drawn                  = false;
    g.everything                   = true;

    if(g.native) framebuffer_fill(0, 0, width, height, 0x000000);

    return true;
}

void graphics_leave(void) { release(); }

void graphics_invalidate(void) { g.everything = true; }

/** The value stored for a palette colour: masked to the depth, or the colour's pixel in the native mode. */
static uint32_t pixel_value(uint32_t colour)
{
    if(g.native) return framebuffer_color(screen_dac_rgb(screen_palette_register(colour & 0x0F)));

    return g.bits < 8 ? colour & ((1U << g.bits) - 1) : colour & 0xFF;
}

static void plot(uint32_t x, uint32_t y, uint32_t value, bool xor)
{
    if(x >= g.width || y >= g.height) return;

    if(g.native)
    {
        uint32_t *p = framebuffer_pixel(x, y);

        *p = xor? *p ^ value : value;
    }
    else
    {
        uint8_t *p = &g.pixels[(uint64_t)y * g.width + x];

        *p = (uint8_t)(xor? *p ^ value : value);
    }
}

static uint32_t peek(uint32_t x, uint32_t y)
{
    if(x >= g.width || y >= g.height) return 0;

    return g.native ? *framebuffer_pixel(x, y) : g.pixels[(uint64_t)y * g.width + x];
}

void graphics_set_pixel(uint32_t x, uint32_t y, uint32_t colour, bool xor)
{
    if(!g.active) return;

    uint32_t value = g.native ? framebuffer_color(colour & 0xFFFFFF) : pixel_value(colour);

    plot(x, y, value, xor);
}

uint32_t graphics_get_pixel(uint32_t x, uint32_t y) { return g.active ? peek(x, y) : 0; }

/** Line @p line of a character's glyph in the mode's cell height; the 14-line cells use the middle of the 8x16. */
static uint8_t glyph_line(uint8_t character, uint32_t line)
{
    if(g.cell_height == 8) return screen_glyph(8, character)[line];

    return screen_glyph(16, character)[g.cell_height == 14 ? line + 1 : line];
}

void graphics_draw_char(uint32_t column, uint32_t row, uint8_t character, uint8_t colour, bool xor)
{
    if(!g.active || column >= graphics_columns() || row >= graphics_rows()) return;

    uint32_t fg = pixel_value(colour), bg = pixel_value(0);

    for(uint32_t line = 0; line < g.cell_height; line++)
    {
        uint8_t bits = glyph_line(character, line);

        for(uint32_t bit = 0; bit < 8; bit++)
        {
            bool set = bits & (0x80 >> bit);

            if(xor&&!set) continue;

            plot(column * 8 + bit, row * g.cell_height + line, set ? fg : bg, xor);
        }
    }
}

uint16_t graphics_read_char(uint32_t column, uint32_t row)
{
    if(!g.active || column >= graphics_columns() || row >= graphics_rows()) return 0;

    uint8_t  bitmap[16];
    uint32_t background = pixel_value(0), colour = 0;
    bool     found = false;

    // Characters are drawn on colour 0, so pixels of any other colour are the character's, as the BIOS took them.
    for(uint32_t line = 0; line < g.cell_height; line++)
    {
        bitmap[line] = 0;

        for(uint32_t bit = 0; bit < 8; bit++)
        {
            uint32_t pixel = peek(column * 8 + bit, row * g.cell_height + line);

            if(pixel == background) continue;

            bitmap[line] |= (uint8_t)(0x80 >> bit);
            colour = pixel;
            found  = true;
        }
    }

    for(uint32_t c = 0; c < 256; c++)
    {
        bool same = true;

        for(uint32_t line = 0; line < g.cell_height && same; line++)
            same = glyph_line((uint8_t)c, line) == bitmap[line];

        if(same) return (uint16_t)(c | (found && !g.native ? (colour & 0xFF) << 8 : 0));
    }

    return 0;
}

/** Copies a run of pixels from one place to another on the surface or display. */
static void copy_pixels(uint32_t to_x, uint32_t to_y, uint32_t from_x, uint32_t from_y, uint32_t count)
{
    if(g.native)
        base_memmove(framebuffer_pixel(to_x, to_y), framebuffer_pixel(from_x, from_y), count * 4);
    else
        base_memmove(&g.pixels[(uint64_t)to_y * g.width + to_x], &g.pixels[(uint64_t)from_y * g.width + from_x], count);
}

void graphics_scroll(uint32_t left, uint32_t top, uint32_t right, uint32_t bottom, int lines, uint8_t colour)
{
    if(!g.active) return;

    if(right >= graphics_columns()) right = graphics_columns() - 1;
    if(bottom >= graphics_rows()) bottom = graphics_rows() - 1;
    if(left > right || top > bottom) return;

    uint32_t h = g.cell_height;
    uint32_t x = left * 8, width = (right - left + 1) * 8;
    uint32_t y0 = top * h, y1 = (bottom + 1) * h;  // The window's pixel lines, y1 exclusive.
    uint32_t count = (uint32_t)(lines < 0 ? -lines : lines) * h;
    uint32_t fill  = pixel_value(colour);

    if(lines == 0 || count >= y1 - y0)
        count = y1 - y0;
    else if(lines > 0)
        for(uint32_t y = y0; y < y1 - count; y++) copy_pixels(x, y, x, y + count, width);
    else
        for(uint32_t y = y1 - 1; y >= y0 + count; y--) copy_pixels(x, y, x, y - count, width);

    uint32_t from = lines >= 0 ? y1 - count : y0;

    for(uint32_t y = from; y < from + count; y++)
        for(uint32_t i = 0; i < width; i++) plot(x + i, y, fill, false);
}

void graphics_set_cursor(uint32_t column, uint32_t row)
{
    if(column < graphics_columns()) g.cursor_column = column;
    if(row < graphics_rows()) g.cursor_row = row;
}

void graphics_get_cursor(uint32_t *column, uint32_t *row)
{
    *column = g.cursor_column;
    *row    = g.cursor_row;
}

static void next_line(void)
{
    if(++g.cursor_row < graphics_rows()) return;

    g.cursor_row = graphics_rows() - 1;
    graphics_scroll(0, 0, graphics_columns() - 1, graphics_rows() - 1, 1, 0);
}

void graphics_teletype(uint8_t character, uint8_t colour)
{
    if(!g.active) return;

    switch(character)
    {
        case '\r':
            g.cursor_column = 0;
            break;
        case '\n':
            next_line();
            break;
        case '\b':
            if(g.cursor_column) g.cursor_column--;
            break;
        case '\a':
            beep(BEEP_BELL_HZ, BEEP_BELL_MS);
            break;
        default:
            graphics_draw_char(g.cursor_column, g.cursor_row, character, colour, false);

            if(++g.cursor_column >= graphics_columns())
            {
                g.cursor_column = 0;
                next_line();
            }
    }
}

void graphics_write(const char *text, size_t length, uint8_t colour)
{
    for(size_t i = 0; i < length; i++) graphics_teletype((uint8_t)text[i], colour);
}

void graphics_set_pointer(bool shown, int32_t x, int32_t y, const uint16_t masks[32])
{
    if(shown == pointer.shown &&
       (!shown || (x == pointer.x && y == pointer.y && !base_memcmp(masks, pointer.masks, sizeof(pointer.masks)))))
        return;

    pointer.shown = false;

    if(shown)
    {
        pointer.x = x;
        pointer.y = y;
        base_memcpy(pointer.masks, masks, sizeof(pointer.masks));
        pointer.shown = true;
    }

    pointer.changed = true;
}

/** Whether line @p y has the cursor over it, at @p top. */
static bool pointer_line(int32_t top, uint32_t y) { return (int32_t)y >= top && (int32_t)y < top + POINTER_SIZE; }

/** @p line with the cursor's row @p row over it, in covered. */
static const uint8_t *with_pointer(const uint8_t *line, uint32_t row, int32_t x)
{
    uint8_t white = (uint8_t)(g.bits >= 4 ? 0x0F : (1U << g.bits) - 1);

    base_memcpy(covered, line, g.width);

    for(int32_t bit = 0; bit < POINTER_SIZE; bit++)
    {
        int32_t at = x + bit;

        if(at < 0 || at >= (int32_t)g.width) continue;

        uint16_t mask = (uint16_t)(0x8000 >> bit);

        if(!(pointer.masks[row] & mask)) covered[at] = 0;
        if(pointer.masks[16 + row] & mask) covered[at] ^= white;
    }

    return covered;
}

void graphics_flush(void)
{
    if(!g.active || g.native) return;

    bool    everything = g.everything;
    bool    shown      = pointer.shown;
    int32_t px = pointer.x, py = pointer.y;
    bool    was     = pointer.drawn;
    int32_t was_y   = pointer.drawn_y;
    bool    changed = pointer.changed;

    pointer.changed = false;
    pointer.drawn   = shown;
    pointer.drawn_y = py;

    if(everything)
    {
        g.everything = false;

        for(uint32_t i = 0; i < 256; i++)
        {
            uint8_t entry = g.bits < 8 ? screen_palette_register(i & 0x0F) : (uint8_t)i;

            g.colours[i] = framebuffer_color(screen_dac_rgb(entry));
        }

        uint32_t border = screen_dac_rgb(screen_border());
        uint32_t w = g.width * g.scale_x, h = g.height * g.scale_y;
        uint32_t fw = framebuffer_width(), fh = framebuffer_height();

        framebuffer_fill(0, 0, fw, g.origin_y, border);
        framebuffer_fill(0, g.origin_y + h, fw, fh - g.origin_y - h, border);
        framebuffer_fill(0, g.origin_y, g.origin_x, h, border);
        framebuffer_fill(g.origin_x + w, g.origin_y, fw - g.origin_x - w, h, border);
    }

    for(uint32_t y = 0; y < g.height; y++)
    {
        uint8_t *line = &g.pixels[(uint64_t)y * g.width];
        uint8_t *seen = &g.shadow[(uint64_t)y * g.width];

        bool under  = shown && pointer_line(py, y);
        bool redraw = changed && (under || (was && pointer_line(was_y, y)));

        if(!everything && !redraw && !base_memcmp(line, seen, g.width)) continue;

        base_memcpy(seen, line, g.width);

        if(under) line = (uint8_t *)with_pointer(line, (uint32_t)((int32_t)y - py), px);

        uint32_t at = 0;

        for(uint32_t x = 0; x < g.width; x++)
            for(uint32_t s = 0; s < g.scale_x; s++) span[at++] = g.colours[line[x]];

        for(uint32_t s = 0; s < g.scale_y; s++)
            framebuffer_write_span(g.origin_x, g.origin_y + y * g.scale_y + s, span, at);
    }
}