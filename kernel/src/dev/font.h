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
 * @brief Built-in fonts.
 *
 * The kernel carries the code page 437 fonts from the FreeDOS CPIDOS package (third_party/cpidos), generated at build
 * time by cpi2c: 8x16 for 25-line text modes and the panic screen, 8x8 for 43 and 50-line modes. Other code pages are
 * loaded from CPI files at run time.
 */

#ifndef DOS64_KERNEL_DEV_FONT_H
#define DOS64_KERNEL_DEV_FONT_H

#include <stdint.h>

#define FONT_WIDTH  8
#define FONT_HEIGHT 16

extern const uint8_t font_cp437_8x16[256][16];
extern const uint8_t font_cp437_8x8[256][8];

/** Returns the 8x16 glyph of a code page 437 character. */
static inline const uint8_t *font_glyph(unsigned char c) { return font_cp437_8x16[c]; }

#endif  // DOS64_KERNEL_DEV_FONT_H