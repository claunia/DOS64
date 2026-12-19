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
 * @file screen.h
 * @brief MAXVIEW's screen: VGA's 640x480 16-colour mode mapped into the program, its fonts and the mouse pointer.
 */

#ifndef MAXVIEW_SCREEN_H
#define MAXVIEW_SCREEN_H

#include <stdbool.h>

#include "gfx.h"

#define SCREEN_WIDTH  640
#define SCREEN_HEIGHT 480

typedef struct
{
    gfx_surface surface;
    gfx_font    font;   ///< The console's 8x16 font, in the code page: menus, titles, dialogs.
    gfx_font    small;  ///< Its 8x8 one: icons' names.
    bool        mouse;  ///< A mouse is there.
} screen;

/** Saves the video state, sets the 640x480 mode and maps it, and shows the mouse pointer. False when it cannot. */
bool screen_open(screen *s);

/** Shows what was drawn in @p r now. */
void screen_present(screen *s, gfx_rect r);

/** Gives the video state back as it was. */
void screen_close(screen *s);

#endif  // MAXVIEW_SCREEN_H