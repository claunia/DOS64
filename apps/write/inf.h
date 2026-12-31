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
 * @file inf.h
 * @brief WRITE.APP's personalization file WRITE.INF: the user's name (D518).
 *
 * GEM Write kept its personalization in a binary WRITE.INF beside the program; ours is our own
 * text format, read and written by this pure-logic module (no Sapphire calls, so the host's unit
 * tests exercise it directly). The name feeds the about box's "Licensed to:" line; the original
 * also asked the machine's drives, which ours does not need. GEM Write's binary WRITE.INF is not
 * read.
 */

#ifndef WRITE_INF_H
#define WRITE_INF_H

#ifdef __cplusplus
extern "C"
{
#endif

    /** The longest name the personalization takes, as the original's name field. */
#define WT_INF_NAME_MAX 25

    typedef struct
    {
        char name[WT_INF_NAME_MAX + 1]; /**< The user's name, empty when not yet given. */
    } wt_inf;

    /**
     * Loads path into inf. Returns 1 on success; 0 when the file is missing, unreadable or not one
     * of ours, in which case inf's name is empty.
     */
    int wt_inf_load(const char *path, wt_inf *inf);

    /** Saves inf to path. Returns 1 on success, 0 when the file cannot be written. */
    int wt_inf_save(const char *path, const wt_inf *inf);

#ifdef __cplusplus
}
#endif

#endif