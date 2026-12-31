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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file menu_save.h
 * @brief The background a pull-down menu is drawn over, when a repaint of the program has covered part of it (D527).
 */

#ifndef DOS64_SAPPHIRE_MENU_SAVE_H
#define DOS64_SAPPHIRE_MENU_SAVE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** Gives a pull-down's fresh background its old background wherever the repaint left the pixels alone.
     *
     *  @p fresh is what the screen shows under the pull-down now, and @p old what it showed when the pull-down was
     *  drawn over it: both @p w by @p h pixels of @p bpp bytes, in rows from the top, the block's top left corner at
     *  display pixel (@p x, @p y). A pixel inside the keep rectangle (@p kx, @p ky, @p kw by @p kh, in the same
     *  display pixels) is what the repaint drew, and stays in @p fresh; any other is the pull-down's own pixel on the
     *  screen, and is taken from @p old, so closing the pull-down puts back the desktop and not the menu. */
    void menu_save_keep_old(uint8_t *fresh, const uint8_t *old, int x, int y, int w, int h, int bpp, int kx, int ky,
                            int kw, int kh);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SAPPHIRE_MENU_SAVE_H
