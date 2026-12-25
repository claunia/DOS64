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
 * @file names.h
 * @brief DOS file names: 8.3 short names, aliases of long names, and wildcards.
 *
 * Names given to these functions are UTF-8. Short names are kept as on disk: 11 bytes in the OEM code page, name and
 * extension padded with spaces, upper case.
 */

#ifndef DOS64_FS_NAMES_H
#define DOS64_FS_NAMES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <nls/codepage.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define FS_SHORT_NAME 11  ///< Bytes of a short name on disk.
#define FS_SHORT_TEXT 13  ///< Bytes of "NAME.EXT" with its terminator.
/// Bytes of a short name in UTF-8, with its terminator: a byte may stand for a letter and its marks (D059).
#define FS_SHORT_UTF8 (FS_SHORT_TEXT * NLS_SEQUENCE_UTF8_MAX)

    /** True for bytes DOS allows in short names: letters, digits, !#$%&'()-@^_`{}~ and everything from 0x80 up. */
    bool fs_short_char_valid(uint8_t byte);

    /**
     * Converts a name that is a valid 8.3 name to its on-disk form, upper case in the code page.
     * @return false when the name cannot be a short name: too long, more than one dot, a character the code page lacks
     * or DOS does not allow, or empty.
     */
    bool fs_short_name_parse(const char *name, const nls_codepage *codepage, uint8_t out[FS_SHORT_NAME]);

    /** Formats an on-disk short name as UTF-8 "NAME.EXT" (no dot without an extension). Returns the length. */
    size_t fs_short_name_format(const uint8_t name[FS_SHORT_NAME], const nls_codepage *codepage, char *out,
                                size_t size);

    /** True when a name needs a long name entry: it is not a valid 8.3 name already in upper case. */
    bool fs_name_needs_long(const char *name, const nls_codepage *codepage);

    /** Tells whether a short name is taken in the directory where an alias is being made. */
    typedef bool (*fs_name_exists)(void *context, const uint8_t name[FS_SHORT_NAME]);

    /**
     * Makes the short alias of a long name the way Windows does: characters that cannot be in short names are dropped
     * or become '_', the first six characters of the name get a "~1" tail (fewer when the number grows) and the
     * extension is the first three characters after the last dot.
     * @return false when every numeric tail up to ~999999 is taken.
     */
    bool fs_alias_make(const char *name, const nls_codepage *codepage, fs_name_exists exists, void *context,
                       uint8_t out[FS_SHORT_NAME]);

    /**
     * Converts a DOS wildcard pattern such as "*.TXT" or "A?C.*" to the 11-byte form the classic find functions match
     * short names with: '*' fills the rest of its part with '?'.
     * @return false when the pattern is not a valid short name pattern.
     */
    bool fs_pattern_to_fcb(const char *pattern, const nls_codepage *codepage, uint8_t out[FS_SHORT_NAME]);

    /** Matches an 11-byte pattern from fs_pattern_to_fcb() against a short name; '?' matches any byte. */
    bool fs_fcb_match(const uint8_t pattern[FS_SHORT_NAME], const uint8_t name[FS_SHORT_NAME]);

    /**
     * Matches a long name against a pattern without regard to case, by Windows' rules for long names: '*' matches any
     * run of characters, but one a dot follows stops at the name's last dot, so "*.TXT" takes the last extension; '?'
     * matches any one character, or nothing at a dot or at the end, so "FO??" matches FO; a dot that '*', '?' or the
     * end follows also matches the end of a name without an extension, so "FOO.*" and "FOO." match FOO. As on DOS,
     * "*.*" matches every name and "*." the names without an extension.
     */
    bool fs_wildcard_match(const char *pattern, const char *name);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_FS_NAMES_H