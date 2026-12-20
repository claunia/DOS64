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
 * @file select.h
 * @brief 4DOS file selection: wildcards and attribute selection.
 *
 * Wildcards are 4DOS's: * for any characters, ? for one (or none at the end of a name part), and brackets for a
 * character from a set or range ([a-c], [!aeiou]; [] matches the end of the name). As in DOS, *.* matches names
 * without an extension and *. matches only those. Names are compared without regard to the case of ASCII letters.
 *
 * Attribute selection is /A:'s argument: letters R, H, S, D and A that must be set, - before a letter for one that
 * must be clear, and + before a letter for one of several that may be set.
 */

#ifndef DOS64_SHELL_SELECT_H
#define DOS64_SHELL_SELECT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define SHELL_ATTR_READ_ONLY 0x01
#define SHELL_ATTR_HIDDEN    0x02
#define SHELL_ATTR_SYSTEM    0x04
#define SHELL_ATTR_DIRECTORY 0x10
#define SHELL_ATTR_ARCHIVE   0x20

    typedef struct
    {
        uint8_t set;    ///< Attributes that must all be set.
        uint8_t clear;  ///< Attributes that must all be clear.
        uint8_t any;    ///< Attributes of which one must be set, when there are any.
    } shell_attributes;

    /** Whether @p name matches @p pattern. */
    bool shell_wildcard(const char *pattern, const char *name);

    /**
     * The name @p name takes under wildcard target @p pattern, as REN and COPY make it: in the name and in the
     * extension (after the last dot) apart, ? takes the character of the old name at its place and * the rest of
     * that part. False when it does not fit @p size bytes.
     */
    bool shell_wildcard_target(const char *pattern, const char *name, char *out, size_t size);

    /** Whether @p pattern has wildcards in it. */
    bool shell_has_wildcards(const char *pattern);

    /** Reads /A:'s argument, without the /A:. False for a letter that is not an attribute. */
    bool shell_attribute_select(const char *spec, shell_attributes *select);

    /**
     * DR-DOS's XDIR selections, such as +HR or -S: an argument of + and - signs and attribute letters, each letter
     * taking the sign before it. + letters are added to the attributes of which one must be set, - letters to those
     * that must be clear. False, and @p select unchanged, when the argument is not one.
     */
    bool shell_attribute_signs(const char *text, shell_attributes *select);

    /** Whether @p attributes are selected by @p select. */
    bool shell_attributes_match(const shell_attributes *select, uint8_t attributes);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SHELL_SELECT_H