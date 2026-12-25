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
 * is made for each line on its own, so a file may mix them. Names are listed by their 8.3 aliases where the code page
 * does not spell them.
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

    /**
     * UTF-8 @p text in @p codepage's bytes (code page 437's when NULL), for a program that writes the screen's cells
     * itself, which take bytes: a character the code page lacks is a ?, as DOS64's console shows it, and a letter with
     * combining marks takes the byte that stands for both. At most @p size - 1 bytes go to @p out, which is always
     * terminated, without cutting a double-byte character; @p size must be at least 1.
     * @return The bytes written.
     */
    size_t shell_screen_text(const char *text, const nls_codepage *codepage, char *out, size_t size);

    /**
     * The name a listing shows of an entry whose long name is @p name and whose 8.3 alias is @p alias: the long name,
     * or the alias when @p codepage does not spell the long name, which would be shown with ? and could not be typed
     * back, while the alias finds the entry (D392). The long name when there is no alias or no code page.
     */
    const char *shell_listed_name(const char *name, const char *alias, const nls_codepage *codepage);

    /**
     * A full path as a listing shows it, in @p out (always terminated): the long path @p long_path, with each name
     * @p codepage does not spell given by the same name of @p short_path, the path in 8.3 names (NULL when there is
     * none). @p short_path whole when the two do not have the same names.
     * @return The bytes written.
     */
    size_t shell_listed_path(const char *long_path, const char *short_path, const nls_codepage *codepage, char *out,
                             size_t size);

    /**
     * A path as it was given, relative or not, as a listing shows it, in @p out (always terminated): each name
     * @p codepage does not spell given by the same name of @p short_path, the full path in 8.3 names of the same entry
     * (NULL when there is none), the names matched from the end; a slash of @p path separates names, as a backslash. @p
     * path as it is when the two cannot be matched: a name the code page does not spell before a . or .. of it, or more
     * names than @p short_path has.
     * @return The bytes written.
     */
    size_t shell_listed_given(const char *path, const char *short_path, const nls_codepage *codepage, char *out,
                              size_t size);

    /** Tells whether @p alias, an 8.3 name in UTF-8, is taken in the directory where an alias is being made. */
    typedef bool (*shell_alias_taken)(void *context, const char *alias);

    /**
     * The 8.3 alias @p name gets when it is made in a directory, in UTF-8 in @p out (always terminated), as DOS64's
     * file systems make aliases (lib/fs's fs_alias_make(), the way Windows makes them), so that a name not there yet,
     * as a file about to be restored, can be listed by the alias it will have. @p taken (NULL when nothing is taken)
     * tells which 8.3 names the directory has. Built from src/madealias.c with lib/fs's names.c.
     * @return false when no alias can be made, with @p name in @p out.
     */
    bool shell_made_alias(const char *name, const nls_codepage *codepage, shell_alias_taken taken, void *context,
                          char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SHELL_ENCODING_H