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
 * @file listing.c
 * @brief The names and paths DOS64's programs show of the entries they find, in the active code page.
 *
 * The part of lib/shell's listings that asks DOS64: the active code page, with a double-byte one's pairs, and the 8.3
 * forms of paths. Only DOS64's programs build it; the choice itself is encoding.c's, tested on the host.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <nls/dbcsfile.h>
#include <shell/encoding.h>
#include <shell/listing.h>

/** Room for a path in UTF-8, each of 260 characters taking up to four bytes. */
#define LISTED_PATH_BYTES 1040

const nls_codepage *shell_listing_codepage(void)
{
    int64_t             active   = dos64_syscall(DOS64_SYS_NLS_GET_CODEPAGE, 0, 0, 0, 0, 0, 0);
    const nls_codepage *codepage = nls_codepage_find(active > 0 ? (uint16_t)active : 437);

    // A double-byte code page's pairs are in DBCS.SYS, in \DOS64 on the drive COMMAND.COM was started from.
    if(nls_codepage_is_dbcs(codepage) && !nls_dbcs_registered(codepage->number))
    {
        const char *comspec = getenv("COMSPEC");
        char        path[24];

        if(comspec && comspec[0] && comspec[1] == ':')
        {
            snprintf(path, sizeof(path), "%c:\\DOS64\\DBCS.SYS", comspec[0]);
            nls_dbcs_load(path, codepage->number);
        }
    }

    return codepage;
}

const char *shell_list_entry(const dos64_find_data *data)
{ return shell_listed_name(data->name, data->short_name, shell_listing_codepage()); }

const char *shell_list_path(const char *path, char *out, size_t size)
{
    const nls_codepage *codepage = shell_listing_codepage();
    char                given[LISTED_PATH_BYTES], short_path[LISTED_PATH_BYTES];
    size_t              length = strlen(path);

    // Most paths are spelled, and need no 8.3 form.
    if(!codepage || nls_codepage_spells_utf8(codepage, NULL, path, length) || length >= sizeof(given))
    {
        snprintf(out, size, "%s", path);
        return out;
    }

    // The longest part of it that is there, as names not there yet (a copy about to be made) have no alias.
    memcpy(given, path, length + 1);

    while(dos64_short_name(given, short_path, sizeof(short_path)) < 0)
    {
        char *slash = strrchr(given, '\\'), *other = strrchr(given, '/');

        if(other > slash) slash = other;

        if(!slash || slash <= given + 1 || (slash == given + 2 && given[1] == ':'))
        {
            snprintf(out, size, "%s", path);
            return out;
        }

        *slash = '\0';
        length = (size_t)(slash - given);
    }

    size_t n = shell_listed_given(given, short_path, codepage, out, size);

    snprintf(out + n, size - n, "%s", path + length);
    return out;
}

const char *shell_list_new_path(const char *path, const char *alias, char *out, size_t size)
{
    const char *name = path;
    char        directory[LISTED_PATH_BYTES];

    for(const char *p = path; *p; p++)
        if(*p == '\\' || *p == '/' || *p == ':') name = p + 1;

    if(!alias || !alias[0] || !*name || dos64_get_attributes(path) >= 0 ||
       nls_codepage_spells_utf8(shell_listing_codepage(), NULL, name, strlen(name)))
        return shell_list_path(path, out, size);

    snprintf(directory, sizeof(directory), "%.*s", (int)(name - path), path);
    shell_list_path(directory, out, size);

    size_t n = strlen(out);

    snprintf(out + n, size - n, "%s", alias);
    return out;
}

const char *shell_list_full_path(const char *path, char *out, size_t size)
{
    char long_path[LISTED_PATH_BYTES], short_path[LISTED_PATH_BYTES];

    if(dos64_truename(path, long_path, sizeof(long_path)) < 0)
    {
        snprintf(out, size, "%s", path);
        return out;
    }

    bool has_short = dos64_short_name(path, short_path, sizeof(short_path)) >= 0;

    shell_listed_path(long_path, has_short ? short_path : NULL, shell_listing_codepage(), out, size);
    return out;
}