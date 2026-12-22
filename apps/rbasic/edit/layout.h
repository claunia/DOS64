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
 * @file layout.h
 * @brief The View and Immediate windows' rows, and Alt+Plus and Alt+Minus, which change them (D336).
 *
 * QBasic 1.1 starts with the View window above the Immediate window, which has a title and two rows; Split makes two
 * View windows of half the rows each. Alt+Plus (the keypad's) makes the active window a row taller and Alt+Minus a
 * row shorter, the row taken from or given to the window below it, or for the last window the one above it. A View
 * window keeps a row of text at least, the Immediate window may keep its title alone, and has ten rows at most.
 */

#ifndef RBASIC_EDIT_LAYOUT_H
#define RBASIC_EDIT_LAYOUT_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define RBE_IMMEDIATE_MAX 10  ///< The Immediate window's most rows of text.

    /** The windows' rows of text: the View windows', one or two, and the Immediate window's. */
    typedef struct
    {
        int views;    ///< 1, or 2 when split.
        int view[2];  ///< Each View window's rows of text, its title left out.
        int immediate;
    } rbe_layout;

    /** QBasic's start for a screen of @p rows rows (the menu bar and the status line on two of them). */
    void rbe_layout_init(rbe_layout *l, int rows);
    /** Split: two View windows of half the rows each, or one again of them both. */
    void rbe_layout_split(rbe_layout *l, bool split);
    /**
     * Alt+Plus (@p rows 1) and Alt+Minus (-1) on window @p active: 0 or 1 a View window, 2 the Immediate window.
     * False when it cannot change.
     */
    bool rbe_layout_grow(rbe_layout *l, int active, int rows);

#ifdef __cplusplus
}
#endif

#endif