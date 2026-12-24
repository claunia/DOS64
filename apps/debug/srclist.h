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
 * @file srclist.h
 * @brief DEBUG's .SRC (D379): the source lines around where the program stopped, or around a place, with their
 * numbers, the line of the frame chosen and the breakpoints marked; repeated, it lists the lines after, as U does.
 */

#ifndef DOS64_DEBUG_SRCLIST_H
#define DOS64_DEBUG_SRCLIST_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "bp.h"
#include "source.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define SRC_LIST_LINES 10  ///< The lines one .SRC lists.

    /** What .SRC listed last, for the next one to go on from. */
    typedef struct
    {
        char     path[SRC_PATH_SIZE];  ///< The file, as the debugging information names it.
        uint32_t next;                 ///< The line the next .SRC lists from; 0 before any.
        uint64_t at;                   ///< Where the program was then: a .SRC with it elsewhere starts there again.
    } src_listing;

    /** Where the program is: the frame chosen's address and its line. */
    typedef struct
    {
        uint64_t    address;  ///< 0 when no program is stopped.
        const char *file;     ///< NULL when the address has no line.
        uint32_t    line;
    } src_here;

    /**
     * Runs .SRC with @p args, the text after the word: nothing for the lines around @p here, or after the last ones
     * listed while the program is still there; a file:line, a function's name or a C number for those around it.
     * The breakpoints of @p table are marked. False when @p args are no such place's.
     */
    bool src_list_command(src_listing *listing, const src_session *session, const bp_table *table, const src_here *here,
                          const char *args, FILE *out);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DEBUG_SRCLIST_H