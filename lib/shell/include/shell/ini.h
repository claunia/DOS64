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
 * @file ini.h
 * @brief INI files, 4DOS.INI among them: reading their sections and directives and the values they take, and setting
 * a key in their text.
 *
 * A directive is name = value; blanks around the = go. A line starting with ; is a comment, and so is the end of a
 * line after a blank and a ; unless the directive takes a string, which the shell says when it asks. Lines before
 * the first section are in the global section, as [4DOS] is.
 */

#ifndef DOS64_SHELL_INI_H
#define DOS64_SHELL_INI_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /**
     * Called for each directive with its section ("4DOS" outside any), its name, its value with any comment left,
     * and its line, from 1. Returns false to stop.
     */
    typedef bool (*shell_ini_directive)(void *context, const char *section, const char *name, const char *value,
                                        unsigned line);

    /** Reads @p text (@p length bytes) and calls @p directive for each directive in it. */
    void shell_ini_parse(const char *text, size_t length, shell_ini_directive directive, void *context);

    /** Takes a trailing comment (blank, ;, anything) off a value that is not a string, in place. */
    void shell_ini_uncomment(char *value);

    /** Yes, No, On, Off, 1 or 0, without regard to case; false when it is none of them. */
    bool shell_ini_bool(const char *value, bool *result);

    /** Whether @p a and @p b are the same, without regard to ASCII's case: names and values compare so. */
    bool shell_ini_same(const char *a, const char *b);

    /** A single character, or its number (Ctrl-X may be given as 24); false when it is neither. */
    bool shell_ini_char(const char *value, char *result);

    /**
     * Writes to @p out the INI text @p text with @p key of @p section set to @p value, or removed when @p value is
     * NULL, as "key=value", or "key = value" when @p spaced. A key found keeps its line's place; a new one goes after
     * the section's last line, or in a new section at the end. Comments and the other lines stay as they were. The new
     * length, or 0 when @p size is too small.
     */
    size_t shell_ini_set(const char *text, size_t length, const char *section, const char *key, const char *value,
                         bool spaced, char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SHELL_INI_H