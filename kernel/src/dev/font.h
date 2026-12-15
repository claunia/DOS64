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
 * @file font.h
 * @brief Built-in bitmap font.
 */

#ifndef DOS64_KERNEL_DEV_FONT_H
#define DOS64_KERNEL_DEV_FONT_H

#include <stdint.h>

#define FONT_WIDTH  8
#define FONT_HEIGHT 16
#define FONT_FIRST  0x20  ///< First character in font8x16_ascii.
#define FONT_GLYPHS 95    ///< Printable ASCII, 0x20 to 0x7E.

extern const uint8_t font8x16_ascii[FONT_GLYPHS][FONT_HEIGHT];
extern const uint8_t font8x16_replacement[FONT_HEIGHT];

/** Returns the glyph of a character, or the replacement glyph when the font has none. */
static inline const uint8_t *font_glyph(unsigned char c)
{ return c >= FONT_FIRST && c < FONT_FIRST + FONT_GLYPHS ? font8x16_ascii[c - FONT_FIRST] : font8x16_replacement; }

#endif  // DOS64_KERNEL_DEV_FONT_H