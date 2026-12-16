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
 * @file sort.h
 * @brief SORT's ordering of lines.
 *
 * Lines are compared from a column on, character by character by their collating weights: the country's collating
 * table when there is one, for the characters of its code page, or else text_collate()'s own order, in which case does
 * not matter and accented letters go with their base letters; or, for Windows NT's /L C, byte by byte. Characters the
 * code page lacks sort after those it has, in text_collate()'s order. Lines that compare equal keep the order they
 * came in, in either direction.
 */

#ifndef DOS64_TEXT_SORT_H
#define DOS64_TEXT_SORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <text/chars.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct
    {
        bool                reverse;   ///< /R: from Z to A.
        size_t              column;    ///< /+n: the first character compared, from 1; 0 is the same as 1.
        bool                binary;    ///< /L C: bytes, with no collating table.
        const nls_codepage *codepage;  ///< For bytes that are not UTF-8; NULL for 437.
        const uint8_t      *collate;   ///< The country's weight of each byte of codepage (AX=6506h), or NULL.
    } sort_options;

    /** Negative, zero or positive as @p a sorts before, with or after @p b; /R is not applied. */
    int sort_compare(const text_line *a, const text_line *b, const sort_options *options);

    /** Sorts @p count lines in place, stably. False when there was not enough memory, leaving them unsorted. */
    bool sort_lines(text_line *lines, size_t count, const sort_options *options);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_TEXT_SORT_H