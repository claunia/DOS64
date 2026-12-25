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
 * @file bmp.h
 * @brief Reading BMP pictures and shrinking them to fit the screen, for the start-up logo.
 */

#ifndef DOS64_BOOT_BMP_H
#define DOS64_BOOT_BMP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BMP_MAX_SIDE 4096  ///< The widest and tallest picture read.

/**
 * The size of the picture in @p data: false when it is not a BMP that bmp_decode() reads: 1, 4, 8, 24 or 32 bits a
 * pixel, uncompressed (or 32 bits in the usual bit fields), up to BMP_MAX_SIDE each way.
 */
bool bmp_size(const uint8_t *data, size_t size, uint32_t *width, uint32_t *height);

/**
 * Decodes the picture into @p out, width times height pixels as 0x00RRGGBB, the top row first. A 32-bit picture with
 * an alpha channel is laid over black. False when bmp_size() is.
 */
bool bmp_decode(const uint8_t *data, size_t size, uint32_t *out);

/**
 * The size a @p width by @p height picture is shown at to fit in @p most_width by @p most_height, its proportions
 * kept: unchanged when it fits; a side may come out 0 for a picture far longer one way than the room.
 */
void bmp_fit(uint32_t width, uint32_t height, uint32_t most_width, uint32_t most_height, uint32_t *shown_width,
             uint32_t *shown_height);

/**
 * Shrinks @p pixels, @p width by @p height as bmp_decode() gives them, into @p out, @p shown_width by @p shown_height
 * (neither larger than the picture's, nor 0), each pixel the average of those it covers.
 */
void bmp_shrink(const uint32_t *pixels, uint32_t width, uint32_t height, uint32_t *out, uint32_t shown_width,
                uint32_t shown_height);

#endif  // DOS64_BOOT_BMP_H