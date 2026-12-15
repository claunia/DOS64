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
 * @file framebuffer.c
 * @brief Drawing on the linear framebuffer the loader set up.
 */

#include "dev/framebuffer.h"
#include "core/kernel.h"
#include "dev/font.h"
#include "mm/vmm.h"

static struct
{
    uint8_t *pixels;
    uint32_t width;
    uint32_t height;
    uint32_t pitch;
    uint32_t format;
    uint8_t  shift[3];  ///< Bit positions of red, green and blue for DOS64_FRAMEBUFFER_BITMASK.
} fb;

static uint8_t lowest_bit(uint32_t mask)
{
    uint8_t bit = 0;

    while(mask && !(mask & 1))
    {
        mask >>= 1;
        bit++;
    }

    return bit;
}

bool framebuffer_init(void)
{
    const dos64_framebuffer *info = &boot_info->framebuffer;

    if(info->format == DOS64_FRAMEBUFFER_NONE || !info->base || !info->width || !info->height) return false;

    fb.pixels   = phys_to_virt(info->base);
    fb.width    = info->width;
    fb.height   = info->height;
    fb.pitch    = info->pitch;
    fb.format   = info->format;
    fb.shift[0] = lowest_bit(info->red_mask);
    fb.shift[1] = lowest_bit(info->green_mask);
    fb.shift[2] = lowest_bit(info->blue_mask);

    return true;
}

bool framebuffer_available(void) { return fb.pixels != NULL; }

uint32_t framebuffer_width(void) { return fb.width; }

uint32_t framebuffer_height(void) { return fb.height; }

uint32_t framebuffer_pitch(void) { return fb.pitch; }

uint64_t framebuffer_physical(void) { return boot_info->framebuffer.base; }

uint64_t framebuffer_size(void) { return boot_info->framebuffer.size; }

void framebuffer_shifts(uint8_t *red, uint8_t *green, uint8_t *blue)
{
    uint32_t r = framebuffer_color(0xFF0000), g = framebuffer_color(0x00FF00), b = framebuffer_color(0x0000FF);

    *red   = lowest_bit(r);
    *green = lowest_bit(g);
    *blue  = lowest_bit(b);
}

uint32_t *framebuffer_pixel(uint32_t x, uint32_t y) { return (uint32_t *)(fb.pixels + (uint64_t)y * fb.pitch) + x; }

/** Converts 0xRRGGBB to the framebuffer's pixel format. Bitmask formats are assumed to use 8 bits per colour. */
uint32_t framebuffer_color(uint32_t rgb)
{
    uint32_t r = (rgb >> 16) & 0xFF, g = (rgb >> 8) & 0xFF, b = rgb & 0xFF;

    switch(fb.format)
    {
        case DOS64_FRAMEBUFFER_RGBX:
            return r | g << 8 | b << 16;
        case DOS64_FRAMEBUFFER_BGRX:
            return b | g << 8 | r << 16;
        default:
            return r << fb.shift[0] | g << fb.shift[1] | b << fb.shift[2];
    }
}

void framebuffer_fill(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t rgb)
{
    if(!fb.pixels || x >= fb.width || y >= fb.height) return;

    if(width > fb.width - x) width = fb.width - x;
    if(height > fb.height - y) height = fb.height - y;

    uint32_t value = framebuffer_color(rgb);

    for(uint32_t row = 0; row < height; row++)
    {
        volatile uint32_t *line = (volatile uint32_t *)(fb.pixels + (uint64_t)(y + row) * fb.pitch) + x;

        for(uint32_t column = 0; column < width; column++) line[column] = value;
    }
}

void framebuffer_draw_char(uint32_t x, uint32_t y, unsigned char c, uint32_t foreground, uint32_t background)
{
    if(!fb.pixels) return;

    const uint8_t *glyph = font_glyph(c);
    uint32_t       fg    = framebuffer_color(foreground);
    uint32_t       bg    = framebuffer_color(background);

    for(uint32_t row = 0; row < FONT_HEIGHT && y + row < fb.height; row++)
    {
        volatile uint32_t *line = (volatile uint32_t *)(fb.pixels + (uint64_t)(y + row) * fb.pitch) + x;

        for(uint32_t column = 0; column < FONT_WIDTH && x + column < fb.width; column++)
            line[column] = glyph[row] & (0x80 >> column) ? fg : bg;
    }
}

void framebuffer_map_write_combining(void)
{
    if(!fb.pixels) return;

    uint8_t *mapped =
        vmm_map_device(boot_info->framebuffer.base, boot_info->framebuffer.size, VMM_WRITE | VMM_WRITE_COMBINING);

    if(mapped) fb.pixels = mapped;
}

void framebuffer_write_span(uint32_t x, uint32_t y, const uint32_t *pixels, uint32_t count)
{
    if(!fb.pixels || x >= fb.width || y >= fb.height) return;

    if(count > fb.width - x) count = fb.width - x;

    volatile uint32_t *line = (volatile uint32_t *)(fb.pixels + (uint64_t)y * fb.pitch) + x;

    for(uint32_t i = 0; i < count; i++) line[i] = pixels[i];
}