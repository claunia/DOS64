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
 * @file zorder.h
 * @brief The flush cascade: which windows above a drawn one a flush covers (D253), pure so the host
 *        unit tests can check it.
 */

#ifndef SAPPHIRE_HOST_ZORDER_H
#define SAPPHIRE_HOST_ZORDER_H

#include <stdbool.h>

#include "sap_draw.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** A window in the z-order, top first, as the flush cascade sees it (D253). */
    typedef struct
    {
        sap_rect rect;     ///< The window's rectangle, in desktop coordinates.
        sap_rect content;  ///< Its content area, in desktop coordinates.
        bool     visible;  ///< It is shown.
        bool     owned;    ///< It has an owner program to ask for a redraw.
    } zorder_window;

    /**
     * The flush cascade (D253): a program drew @p flushed clipped to its own window's content area,
     * which the windows above it cover. Walks the z-order, top first, up to (not including) the drawn
     * window at index @p below, and collects the visible windows @p flushed hits: each hit window's
     * frame is drawn back at once, and when the hit also reaches its content area and it has an owner,
     * the owner is asked for a redraw. Returns how many windows were hit, up to @p max, their indices
     * written to @p hits and whether each one's owner is asked to @p content_hit.
     */
    int zorder_cascade(const zorder_window *windows, int count, int below, sap_rect flushed,
                       int *hits, bool *content_hit, int max);

#ifdef __cplusplus
}
#endif

#endif  /* SAPPHIRE_HOST_ZORDER_H */
