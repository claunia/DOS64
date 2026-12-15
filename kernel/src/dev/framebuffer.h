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
 * @file framebuffer.h
 * @brief Drawing on the linear framebuffer the loader set up.
 *
 * Colours are given as 0xRRGGBB and converted to the framebuffer's pixel format.
 */

#ifndef DOS64_KERNEL_DEV_FRAMEBUFFER_H
#define DOS64_KERNEL_DEV_FRAMEBUFFER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Takes the framebuffer from the boot information. Returns false when there is none. */
bool framebuffer_init(void);

/** True when framebuffer_init() found a framebuffer. */
bool framebuffer_available(void);

uint32_t framebuffer_width(void);
uint32_t framebuffer_height(void);
uint32_t framebuffer_pitch(void);  ///< Bytes from one row to the next.

/** Where the framebuffer is, for mapping it into a program, and its size in bytes. */
uint64_t framebuffer_physical(void);
uint64_t framebuffer_size(void);

/** The bit positions of red, green and blue in a pixel. */
void framebuffer_shifts(uint8_t *red, uint8_t *green, uint8_t *blue);

/** Where pixel (x, y) is; the caller keeps inside the framebuffer. */
uint32_t *framebuffer_pixel(uint32_t x, uint32_t y);

/**
 * Maps the framebuffer write-combining through the VMM instead of the direct map, which makes drawing much faster.
 * Call once virtual memory is up.
 */
void framebuffer_map_write_combining(void);

/** Converts 0xRRGGBB to the framebuffer's pixel format. */
uint32_t framebuffer_color(uint32_t rgb);

/** Writes @p count pixels, already in the framebuffer's format, at (x, y), clipped to the screen. */
void framebuffer_write_span(uint32_t x, uint32_t y, const uint32_t *pixels, uint32_t count);

/** Fills a rectangle, clipped to the screen. */
void framebuffer_fill(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t rgb);

/** Draws a character cell of the built-in font with its top-left corner at (x, y), clipped to the screen. */
void framebuffer_draw_char(uint32_t x, uint32_t y, unsigned char c, uint32_t foreground, uint32_t background);

#endif  // DOS64_KERNEL_DEV_FRAMEBUFFER_H