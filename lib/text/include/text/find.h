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
 * @file find.h
 * @brief FIND's command line and its search for a string in a line.
 *
 * The command line is MS-DOS FIND's with DR-DOS FIND's additions: switches anywhere, several in one word (/V/C), the
 * string in double quotes with "" for a quote in it, then the files, which may have wildcards and may be quoted.
 */

#ifndef DOS64_TEXT_FIND_H
#define DOS64_TEXT_FIND_H

#include <stdbool.h>
#include <stddef.h>

#include <text/chars.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** What FIND's command line asked for. */
    typedef struct
    {
        bool   invert;       ///< /V: the lines without the string.
        bool   count;        ///< /C: only how many lines.
        bool   numbers;      ///< /N: line numbers, [n] before each line.
        bool   ignore_case;  ///< /I; /U makes the search case-sensitive again, as DR-DOS's.
        bool   names_only;   ///< /F: only the names of the files with a matching line (DR-DOS).
        bool   subdirs;      ///< /S: the files in subdirectories too (DR-DOS).
        bool   help;         ///< /? or /H.
        char  *string;       ///< The string, without its quotes; malloc()ed.
        size_t length;
        char **files;  ///< The file names, without quotes; malloc()ed.
        size_t file_count;
        char   bad_switch[16];  ///< The switch FIND_INVALID_SWITCH found.
    } find_options;

#define FIND_OK             0
#define FIND_INVALID_SWITCH 1  ///< bad_switch holds it.
#define FIND_FORMAT         2  ///< The string is not in double quotes.
#define FIND_MISSING        3  ///< No string.
#define FIND_NO_MEMORY      4

    /** Reads FIND's @p command_line (what follows the program's name) into @p options. Returns FIND_*. */
    int find_parse(const char *command_line, find_options *options);

    /** Frees what find_parse() allocated. */
    void find_options_free(find_options *options);

    /**
     * Whether @p line has @p string in it, without regard to case when @p ignore_case (characters decoded with
     * @p codepage where they are not UTF-8). An empty string is in no line, so FIND /V /C "" counts every line.
     */
    bool find_in_line(const text_line *line, const char *string, size_t length, bool ignore_case,
                      const nls_codepage *codepage);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_TEXT_FIND_H