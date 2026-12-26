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
 * @file clockface.h
 * @brief What Sapphire's Clock accessory shows and how its settings change: the time on a 12-hour dial and the date,
 *        stepped with Up and Down or typed, an impossible date or time refused, as the ViewMAX User Guide's chapter 6
 *        says.
 */

#ifndef SAPPHIRE_CLOCKFACE_H
#define SAPPHIRE_CLOCKFACE_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct
    {
        int year, month, day;  ///< 1980 to 2079, 1 to 12, 1 to 31.
        int hour, minute;      ///< 0 to 23, 0 to 59.
    } face_time;

    /** The settings, in the order Left and Right go through them, then none. */
    enum
    {
        FACE_HOUR,
        FACE_MINUTE,
        FACE_AMPM,
        FACE_DAY,
        FACE_MONTH,
        FACE_YEAR,
        FACE_NONE,
        FACE_FIELDS = FACE_NONE
    };

    bool face_valid(const face_time *t);

    /** Up (+1) or Down (-1) on @p field; false, nothing changed, when the result is not a real date. */
    bool face_step(face_time *t, int field, int delta);

    /**
     * A digit typed in @p field: with the one typed before, @p *typed (-1 for none), when they make a value it can
     * have, else alone. False, nothing changed, when it cannot be typed there (am/pm and the month cannot) or makes
     * no real date.
     */
    bool face_type(face_time *t, int field, int *typed, int digit);

    /** The time line, as " 9 : 17  pm", and the date line, as "19  DEC  26"; where each field is in them, its first
     *  character and its length. */
    void face_text(const face_time *t, char time[16], char date[16], int at[FACE_FIELDS][2]);

#ifdef __cplusplus
}
#endif

#endif  // SAPPHIRE_CLOCKFACE_H