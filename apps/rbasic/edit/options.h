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
 * @file options.h
 * @brief The IDE's options and RBASIC.INI, where they are kept, as QBasic keeps its own in QBASIC.INI (D330).
 *
 * Options, Display sets QBasic's three colours (normal text, the current statement and breakpoint lines), the scroll
 * bars and the tab stops; RBASIC's adds the colour of each syntax class and whether lines are coloured by them
 * (D329). Options, Help Path and Syntax Checking are QBasic's too. RBASIC.INI is a text file of sections and
 * key=value lines; what it lacks keeps its default, and what this file does not know is ignored.
 */

#ifndef RBASIC_EDIT_OPTIONS_H
#define RBASIC_EDIT_OPTIONS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define RBE_CLASSES 11  ///< The syntax classes, tui_syntax_class's.

    typedef struct
    {
        uint8_t  normal;      ///< Normal text: 0x17, white on blue.
        uint8_t  current;     ///< The current statement: 0x1F, bright white on blue.
        uint8_t  breakpoint;  ///< Breakpoint lines: 0x47, white on red.
        uint8_t  syntax[RBE_CLASSES];
        bool     highlight;        ///< Lines coloured by their syntax.
        bool     scroll_bars;      ///< Scroll bars on the View windows.
        bool     syntax_checking;  ///< Lines checked as the cursor leaves them.
        unsigned tab_stops;        ///< 1 to 99.
        char     help_path[128];
    } rbe_options;

    /**
     * QBasic's defaults, with @p syntax's colours for the classes (lib/tui's tui_syntax_colours, which this part does
     * not link); monochrome (/B) when @p mono, in black and white.
     */
    void rbe_options_default(rbe_options *o, const uint8_t *syntax, bool mono);

    /** Reads RBASIC.INI's text over @p o: the keys it has, in the sections they belong to. */
    void rbe_options_parse(rbe_options *o, const char *text, size_t len);

    /** Writes @p o as RBASIC.INI's text, in @p buf of @p size bytes, NUL-terminated; its length. */
    size_t rbe_options_format(const rbe_options *o, char *buf, size_t size);

    /** The key of each syntax class's colour in RBASIC.INI ("Keywords"). */
    extern const char *const rbe_class_keys[RBE_CLASSES];

#ifdef __cplusplus
}
#endif

#endif