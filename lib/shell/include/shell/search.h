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
 * @file search.h
 * @brief Text searches, as FFIND and LIST make them: with 4DOS wildcards, or literal.
 *
 * A search pattern matches anywhere in the text: * stands for any characters, ? for one and brackets for one from a set
 * or range ([a-c], [!aeiou]). Letters are compared without regard to their case, unless asked.
 */

#ifndef DOS64_SHELL_SEARCH_H
#define DOS64_SHELL_SEARCH_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

    enum
    {
        SHELL_SEARCH_CASE    = 1,  ///< Letters must have the same case.
        SHELL_SEARCH_LITERAL = 2,  ///< *, ? and [ are characters, not wildcards.
        SHELL_SEARCH_LAST    = 4,  ///< The last place it is found, not the first.
    };

    /**
     * Finds @p pattern (@p pattern_length bytes) in @p text (@p length bytes; either may hold any byte). The offset
     * of the first place, or the last with SHELL_SEARCH_LAST, or -1 when it is not there; @p found receives how many
     * bytes matched, when not NULL.
     */
    long shell_search(const char *pattern, size_t pattern_length, const char *text, size_t length, unsigned flags,
                      size_t *found);

    /**
     * Reads /X's argument: pairs of hexadecimal digits, blanks between them allowed. The number of bytes written to
     * @p out (at most @p size), or -1 when it is not hexadecimal.
     */
    long shell_search_hex(const char *text, unsigned char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SHELL_SEARCH_H