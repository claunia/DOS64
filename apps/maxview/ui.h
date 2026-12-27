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
 * @file ui.h
 * @brief MAXVIEW's colour themes and what drawing needs, as the ViewMAX User Guide describes them.
 *
 * Menus, dialogs and window frames are Sapphire's (D344, D402, D253): the host draws them from the system
 * theme (D269). This file keeps the theme MAXVIEW reads its colours from and the surface context its
 * drawing calls read. The look is ViewMAX/2's on VGA (D229).
 */

#ifndef MAXVIEW_UI_H
#define MAXVIEW_UI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "surface.h"

#include <sapphire/draw.h>

#ifdef __cplusplus
extern "C"
{
#endif

/** The system font's line height in Sapphire pixels, queried from the host at startup (D269). Text uses the
 *  system's default font, never an uploaded one; the menu bar's height is this plus the room the mnemonic
 *  underline and the border take below the text (D427). */
extern int ui_line_h;

#define UI_MENU_HEIGHT (ui_line_h + 5)  ///< The menu bar's height, as the host derives it.

    /** A pattern in two colours. */
    typedef struct
    {
        sap_pattern pattern;
        sap_colour  foreground, background;  ///< True colour, from the system theme.
    } ui_fill;

    /** The colours and patterns things are drawn with: the system theme (D269), read from the host whenever
     *  the contents are drawn, plus the dialog title bar MAXVIEW derives from it. */
    typedef struct
    {
        sap_colour text, paper;        ///< Text, and the white of windows, menus and dialogs' insides.
        sap_colour mnemonic;           ///< The bar under an underlined letter.
        sap_colour highlight, shadow;  ///< The light and dark edges of raised things.
        ui_fill desktop;            ///< Between the windows.
        ui_fill face;               ///< Raised things: buttons, boxes, sliders, dialogs' frames.
        ui_fill title;              ///< An active window's title bar.
        ui_fill inactive;           ///< Other windows' title bars, under a white checker that dims them.
        ui_fill info;               ///< Information lines.
        ui_fill track;              ///< Scroll bars, under the slider.
        ui_fill dialog_title;       ///< A dialog's title bar.
    } ui_theme;

    /** What drawing needs, and what the user prefers. */
    typedef struct
    {
        surface    *g;
        ui_theme        theme;
        bool            click_menus;  ///< Menus drop down when their title is clicked, not touched.
        void (*present)(sap_rect r);  ///< Shows what was drawn; NULL in the tests.
    } ui;

#ifdef __cplusplus
}
#endif

#endif  // MAXVIEW_UI_H
