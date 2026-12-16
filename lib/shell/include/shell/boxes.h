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
 * @file boxes.h
 * @brief Code page 437's line drawing characters, as the lines that meet in them.
 *
 * Each character is the arms it has, up, down, left and right, each none, single or double. Drawing a line over the
 * screen joins it to what is there by adding its arms to the character's and taking the character that has them all,
 * as 4DOS's DRAWHLINE and DRAWVLINE do; code page 437 has not got every mix, and some are drawn as near as it has.
 */

#ifndef DOS64_SHELL_BOXES_H
#define DOS64_SHELL_BOXES_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** A character's arms: 0 none, 1 single, 2 double. */
    typedef struct
    {
        unsigned char up, down, left, right;
    } shell_arms;

    /** The arms of @p character; false when it is not a line drawing character. */
    bool shell_box_arms(unsigned char character, shell_arms *arms);

    /** The character with @p arms, or the nearest code page 437 has; 0 for no arms. */
    unsigned char shell_box_character(shell_arms arms);

    /** The character that joins @p wanted to the line drawing character already in a cell, @p existing. */
    unsigned char shell_box_join(unsigned char existing, shell_arms wanted);

    /**
     * For code pages that lack some of code page 437's line drawing characters: the nearest to @p character that
     * @p has accepts, trying the character itself, then its arms all double, then all single. 0 when there is none, or
     * @p character is not a line drawing character and @p has refuses it.
     */
    unsigned char shell_box_nearest(unsigned char character, bool (*has)(unsigned char character, void *context),
                                    void         *context);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SHELL_BOXES_H