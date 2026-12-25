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
 * @file listing.h
 * @brief The names and paths DOS64's programs show of the entries they find, in the active code page.
 *
 * A long name with characters the active code page lacks is shown by its 8.3 alias, which can be typed back and finds
 * the entry, rather than with ? for each character (D392); with a code page that spells it, by the name itself. These
 * ask DOS64 for the code page and the 8.3 forms, and leave the choice to shell/encoding.h's functions. Only DOS64's
 * programs have them: build src/listing.c with src/encoding.c and lib/nls's code pages and pairs.
 */

#ifndef DOS64_SHELL_LISTING_H
#define DOS64_SHELL_LISTING_H

#include <stddef.h>

#include <dos64.h>
#include <nls/codepage.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** The active code page, a double-byte one's pairs loaded from \\DOS64\\DBCS.SYS of COMSPEC's drive. */
    const nls_codepage *shell_listing_codepage(void);

    /** The name a listing shows of an entry a search found: its long name, or its alias where it is not spelled. */
    const char *shell_list_entry(const dos64_find_data *data);

    /**
     * @p path, relative or not, as a listing shows it, in @p out (always terminated): as it is, with each name the
     * code page does not spell given by its alias. Names not there yet, as the copy about to be made, stay as they are.
     * @return @p out.
     */
    const char *shell_list_path(const char *path, char *out, size_t size);

    /**
     * shell_list_path() for a file about to be made, a copy or a file restored, whose last name is not there yet and
     * so has no alias: that name, where the code page does not spell it, by @p alias, the alias of the file it is made
     * from, which a copy's alias is but for a clash in its directory. @return @p out.
     */
    const char *shell_list_new_path(const char *path, const char *alias, char *out, size_t size);

    /**
     * shell_list_path() for a path whose last names are not there yet, as directories and a file about to be restored
     * or put back: each of those the code page does not spell by the alias it will get, made as DOS64's file systems
     * make them, unique in its directory where that directory is there (shell_made_alias()). Build src/listmade.c,
     * with src/madealias.c and lib/fs's names.c, for it. @return @p out.
     */
    const char *shell_list_made_path(const char *path, char *out, size_t size);

    /** The full path of @p path, as DOS64_SYS_TRUENAME gives it, as a listing shows it, in @p out; @return @p out. */
    const char *shell_list_full_path(const char *path, char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SHELL_LISTING_H