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
 * @file graphics.h
 * @brief Graphics modes: surfaces in memory scaled onto the display, and the display itself.
 *
 * Used by the video syscalls, and by the text screen to hand over drawing while a graphics mode is set.
 */

#ifndef DOS64_KERNEL_CONSOLE_GRAPHICS_H
#define DOS64_KERNEL_CONSOLE_GRAPHICS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * Leaves the text screen for a surface of @p width by @p height pixels of @p bits bits (1, 2, 4 or 8), one byte a
 * pixel, cleared to colour 0; or, with @p bits 32, for the display itself. False without memory, or when the surface
 * does not fit on the display.
 */
bool graphics_enter(uint32_t width, uint32_t height, uint32_t bits);

/** Ends the graphics mode: unmaps the surface from every program and frees it. The caller sets a text mode. */
void graphics_leave(void);

/** Whether a surface would fit on the display at least once. */
bool graphics_fits(uint32_t width, uint32_t height);

bool     graphics_active(void);
bool     graphics_native(void);  ///< The display itself rather than a surface.
uint32_t graphics_width(void);
uint32_t graphics_height(void);
uint32_t graphics_bits(void);

/** The surface's memory, for mapping it into programs: its physical address, pitch and size in pages. */
uint64_t graphics_physical(void);
uint32_t graphics_pitch(void);
uint64_t graphics_pages(void);

/** Character cells of the mode: 8 pixels wide, 8 lines high with 200 lines, 14 with 350 and 16 otherwise. */
uint32_t graphics_columns(void);
uint32_t graphics_rows(void);
uint32_t graphics_cell_height(void);

/**
 * Sets a pixel: a palette colour, or 0xRRGGBB in the native mode. With @p xor the colour is combined with what is
 * there. Pixels off the surface are ignored.
 */
void graphics_set_pixel(uint32_t x, uint32_t y, uint32_t colour, bool xor);

/** A pixel's colour; in the native mode the pixel as the framebuffer holds it. */
uint32_t graphics_get_pixel(uint32_t x, uint32_t y);

/** Draws a character in a cell, in a palette colour on colour 0, or combined with what is there with @p xor. */
void graphics_draw_char(uint32_t column, uint32_t row, uint8_t character, uint8_t colour, bool xor);

/** The character in a cell, found by comparing its pixels with the font, and its colour; 0 when none matches. */
uint16_t graphics_read_char(uint32_t column, uint32_t row);

/** Scrolls a window of cells up by @p lines, or down when negative; 0 clears it. New lines get @p colour. */
void graphics_scroll(uint32_t left, uint32_t top, uint32_t right, uint32_t bottom, int lines, uint8_t colour);

void graphics_set_cursor(uint32_t column, uint32_t row);
void graphics_get_cursor(uint32_t *column, uint32_t *row);

/** Writes a character at the cursor as the BIOS teletype did: CR, LF, BS and BEL, wrapping and scrolling. */
void graphics_teletype(uint8_t character, uint8_t colour);

/** Console output in a graphics mode. */
void graphics_write(const char *text, size_t length, uint8_t colour);

/** The palette, DAC or border changed: everything is drawn again. */
void graphics_invalidate(void);

/**
 * The mouse cursor (D066): 16x16 pixels from @p x, @p y of the surface, the pixels under it ANDed with the screen mask,
 * @p masks' first 16 rows, then XORed with the cursor mask, the last 16, as white. Drawn on the display over the
 * surface, which keeps its pixels; not in the native mode. Hidden when not @p shown.
 */
void graphics_set_pointer(bool shown, int32_t x, int32_t y, const uint16_t masks[32]);

/** Draws the lines of the surface that changed since the last time onto the display. */
void graphics_flush(void);

#endif  // DOS64_KERNEL_CONSOLE_GRAPHICS_H