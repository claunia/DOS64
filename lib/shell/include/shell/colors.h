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
 * @file colors.h
 * @brief 4DOS colour names: [BRIght] [BLInk] fg ON [BRIght] bg [BORder bc].
 *
 * The colours are Black, Blue, Green, Red, Magenta, Cyan, Yellow and White; they and BRIght, BLInk and BORder may be
 * shortened to their first three letters. A number from 0 to 15 may stand for [BRIght] fg or [BRIght] bg, as in
 * 11 on 1. BLInk may come before or after the foreground's BRIght. The result is a text attribute: background in the
 * high nibble, foreground in the low one, blink in bit 7.
 */

#ifndef DOS64_SHELL_COLORS_H
#define DOS64_SHELL_COLORS_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct
    {
        unsigned char attribute;  ///< The text attribute.
        bool          has_border;
        unsigned char border;  ///< BORder's colour, 0 to 7.
    } shell_colors;

    /**
     * Reads a colour specification at the start of @p text; @p used receives how much of the text it took, blanks
     * after it included. False when there is none, or it is not valid.
     */
    bool shell_parse_colors(const char *text, shell_colors *colors, size_t *used);

    /** Reads a single colour, [BRIght] name or a number: 0 to 15. False when it is not one. */
    bool shell_parse_color(const char *text, int *color, size_t *used);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SHELL_COLORS_H