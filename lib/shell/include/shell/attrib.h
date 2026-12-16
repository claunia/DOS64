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
 * @file attrib.h
 * @brief ATTRIB's attribute changes and its listing, shared by COMMAND.COM's ATTRIB and the external ATTRIB.EXE.
 *
 * A change is +X or -X for the attributes R, H, S and A, as MS-DOS's ATTRIB takes them one at a time; 4DOS also takes
 * several in one argument (+RH-S), an underscore that changes nothing, as @ATTRIB writes them, and D, which makes the
 * change reach directories as well.
 */

#ifndef DOS64_SHELL_ATTRIB_H
#define DOS64_SHELL_ATTRIB_H

#include <stdbool.h>
#include <stdint.h>

#include <shell/select.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct
    {
        uint8_t set;          ///< SHELL_ATTR_* bits to set.
        uint8_t clear;        ///< SHELL_ATTR_* bits to clear.
        bool    directories;  ///< D was given: directories change too.
    } shell_attribute_change;

    /** Whether @p text is an attribute change: + or - and something after it. */
    bool shell_attribute_is_change(const char *text);

    /**
     * Adds the change @p text ("+R", "-H", "+RH-S_") to @p change; a later change of the same attribute wins. False for
     * a letter that is not an attribute.
     */
    bool shell_attribute_change_parse(const char *text, shell_attribute_change *change);

    /** The attributes @p attributes become under @p change. */
    uint8_t shell_attribute_apply(const shell_attribute_change *change, uint8_t attributes);

    /**
     * MS-DOS ATTRIB's columns for @p attributes: A, two blanks, then S, H and R, and five blanks before the name,
     * "A  SHR     ", with blanks where an attribute is clear. @p out takes 12 bytes.
     */
    void shell_attribute_columns(uint8_t attributes, char out[12]);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SHELL_ATTRIB_H