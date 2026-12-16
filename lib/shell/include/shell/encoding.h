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
 * @file encoding.h
 * @brief Lines of command text as UTF-8, whether they were written in UTF-8 or in a code page.
 *
 * COMMAND.COM keeps its lines in UTF-8, as DOS64's interfaces do (D053). A line it reads from a batch file, a file of
 * aliases, a command line or redirected input may have been written by a DOS program in the bytes of a code page, so
 * a line that is valid UTF-8 is taken as it is and any other line as bytes of the active code page (D057). The choice
 * is made for each line on its own, so a file may mix them.
 */

#ifndef DOS64_SHELL_ENCODING_H
#define DOS64_SHELL_ENCODING_H

#include <stdbool.h>
#include <stddef.h>

#include <nls/codepage.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** Whether @p length bytes of @p text are valid UTF-8 throughout; text in ASCII is. */
    bool shell_is_utf8(const char *text, size_t length);

    /**
     * @p length bytes of a line as UTF-8: as they are when they are valid UTF-8, or else each byte 80h-FFh taken as
     * the character it is in @p codepage (code page 437 when NULL). At most @p size - 1 bytes go to @p out, which is
     * always terminated, without cutting a character; @p size must be at least 1.
     * @return The bytes written.
     */
    size_t shell_line_to_utf8(const char *line, size_t length, const nls_codepage *codepage, char *out, size_t size);

    /**
     * A whole text as UTF-8, each of its lines (up to a line feed) converted on its own as shell_line_to_utf8() does,
     * with the line ends kept.
     * @return The text, malloc()ed and terminated, with its length in @p converted; NULL when memory ran out.
     */
    char *shell_text_to_utf8(const char *text, size_t length, const nls_codepage *codepage, size_t *converted);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SHELL_ENCODING_H