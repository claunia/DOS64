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
 * @brief MAXVIEW's windows and colour themes, as the ViewMAX User Guide describes them.
 *
 * Menus and dialogs are Sapphire object trees (D344, D402); this file keeps the window frame drawing, the scroll
 * bars' geometry and the colour themes. The look is ViewMAX/2's on VGA: raised things have a black border, a light
 * top and left edge, a dark bottom and right edge and a patterned face; title bars bear their title in a white box
 * (D229).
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
 *  system's default font, never an uploaded one; the menu bar's height is this plus a pixel above and below. */
extern int ui_line_h;

#define UI_MENU_HEIGHT (ui_line_h + 2)  ///< The menu bar's height, as the host derives it.
#define UI_LINE        ui_line_h         ///< A line of text in the system font.

    /** A pattern in two colours. */
    typedef struct
    {
        sap_pattern pattern;
        uint8_t     foreground, background;  ///< GFX_* indices, mapped through the surface's palette.
    } ui_fill;

    /** The colours and patterns things are drawn with, which the colour schemes change. */
    typedef struct
    {
        uint8_t text, paper;        ///< Text, and the white of windows, menus and dialogs' insides.
        uint8_t mnemonic;           ///< The bar under an underlined letter.
        uint8_t highlight, shadow;  ///< The light and dark edges of raised things.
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

    /** The default theme, ViewMAX's Colour scheme: blue desktop, cyan and grey raised things, black on white. */
    ui_theme ui_default_theme(void);

    // ----- Windows

    /** What a scroll bar shows: @p first of @p total lines, @p visible at once. */
    typedef struct
    {
        int total, visible, first;
    } ui_scroll;

    typedef enum
    {
        UI_NOWHERE,
        UI_TITLE,
        UI_CLOSE,
        UI_RESIZE,
        UI_INFO,
        UI_UP,
        UI_DOWN,
        UI_PAGE_UP,
        UI_PAGE_DOWN,
        UI_VSLIDER,
        UI_LEFT,
        UI_RIGHT,
        UI_PAGE_LEFT,
        UI_PAGE_RIGHT,
        UI_HSLIDER,
        UI_CONTENT
    } ui_part;

    typedef struct
    {
        sap_rect    r;
        const char *title;
        const char *info;  ///< The information line under the title, or NULL for none.
        bool        active;
        bool        close, resize;  ///< Its boxes.
        bool        vbar, hbar;     ///< Its scroll bars.
        ui_scroll   v, h;
    } ui_window;

    /** Where a window shows its contents. */
    sap_rect ui_window_content(const ui_window *w);

    ui_part ui_window_part(const ui_window *w, int x, int y);

    /** Where a scroll bar's slider is in a @p track pixels long, and how long it is. */
    void ui_slider(int track, ui_scroll s, int *start, int *length);

    /** The first line a slider dragged to @p start shows. */
    int ui_slider_first(int track, ui_scroll s, int start);

    /** Draws a window's frame, title, information line and scroll bars; its contents are the caller's. */
    void ui_window_draw(ui *u, const ui_window *w);

#ifdef __cplusplus
}
#endif

#endif  // MAXVIEW_UI_H
