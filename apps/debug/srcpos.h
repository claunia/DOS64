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
 * @file srcpos.h
 * @brief Where an address is in the program's source, for DEBUG's stepping and stops (D379).
 */

#ifndef DOS64_DEBUG_SRCPOS_H
#define DOS64_DEBUG_SRCPOS_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "source.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** Where an address is in the source. */
    typedef struct
    {
        const src_image    *image;     ///< The image holding it, or NULL.
        const dbg_function *function;  ///< The innermost function or inlined call holding it, or NULL.
        bool                has_line;  ///< line is valid.
        dbg_line            line;
    } src_position;

    /** The source position of @p address in @p session. */
    void src_position_of(const src_session *session, uint64_t address, src_position *out);

    /**
     * Whether a step by line from the line of @p from stops at @p to: at the start of a statement's row of another
     * line, as the line table marks it, rather than in the middle of a line or on the same one.
     */
    bool src_stops_at(const src_position *from, uint64_t address, const src_position *to);

    /** Whether @p function is an inlined call into @p outer, directly or through others. */
    bool src_inlined_into(const dbg_info *info, const dbg_function *function, const dbg_function *outer);

    /**
     * Writes where @p address is: its address, function and file:line, the calls inlined there, and the line's text
     * when its file is found: at its path, or by its name beside the program, or in the current directory.
     */
    void src_show(const src_session *session, uint64_t address, FILE *out);

    /** Opens the source file @p path to read: as it is, else its name beside the program, else in the current
     * directory. */
    FILE *src_open_source(const src_session *session, const char *path);

#ifdef __cplusplus
}
#endif

#endif