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
 * @file wobble.h
 * @brief How a dragged window wobbles (D450): its title bar follows the pointer and the rest hangs from it on a
 *        spring, pure so the host unit tests can check it.
 */

#ifndef SAPPHIRE_HOST_WOBBLE_H
#define SAPPHIRE_HOST_WOBBLE_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define WOBBLE_FRAME_MS 16     ///< The time a wobble_step() stands for.
#define WOBBLE_MAX      40.0F  ///< The farthest the bottom edge lags, in Sapphire pixels.

    /** One axis of the wobble: how far the window's bottom edge is from where the title bar's place puts it, in
     *  Sapphire pixels, and its speed. */
    typedef struct
    {
        float lag, speed;
    } wobble;

    /** The title bar moved by @p by: the bottom edge stays behind. */
    static inline void wobble_pull(wobble *w, int by)
    {
        w->lag -= (float)by;

        if(w->lag > WOBBLE_MAX) w->lag = WOBBLE_MAX;
        if(w->lag < -WOBBLE_MAX) w->lag = -WOBBLE_MAX;
    }

    /** A frame of the spring: the lag swings to both sides of 0, less each time. False once it has settled. */
    static inline bool wobble_step(wobble *w)
    {
        w->speed = (w->speed - 0.12F * w->lag) * 0.86F;
        w->lag += w->speed;

        if(w->lag < 0.5F && w->lag > -0.5F && w->speed < 0.25F && w->speed > -0.25F)
        {
            w->lag = w->speed = 0.0F;
            return false;
        }

        return true;
    }

    /** How far row @p row of a window of @p height rows is from its place, in rows' units, when the bottom edge is
     *  @p lag away: nothing at the title bar, more and more towards the bottom. */
    static inline int wobble_at(float lag, int row, int height)
    {
        float part = height > 1 ? (float)row / (float)(height - 1) : 0.0F;
        float at   = lag * part * part;

        return (int)(at < 0.0F ? at - 0.5F : at + 0.5F);
    }

#ifdef __cplusplus
}
#endif

#endif  // SAPPHIRE_HOST_WOBBLE_H