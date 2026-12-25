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
 * @file listmade.c
 * @brief Paths whose last names are not there yet, as listings show them, by the aliases those names will get.
 *
 * Apart from listing.c, as it takes lib/fs's names.c, which only the programs that list names about to be made link.
 */

#include <stdio.h>
#include <string.h>

#include <dos64.h>
#include <shell/encoding.h>
#include <shell/listing.h>

/** Room for a path in UTF-8, each of 260 characters taking up to four bytes. */
#define MADE_PATH_BYTES 1040

/** Whether an alias is taken in the directory, a path: any name it finds, as an alias or a long name, takes it. */
static bool taken_in(void *context, const char *alias)
{
    const char *directory = context;
    char        path[MADE_PATH_BYTES];
    size_t      n = strlen(directory);

    snprintf(path, sizeof(path), "%s%s%s", directory, n && directory[n - 1] != '\\' ? "\\" : "", alias);
    return dos64_get_attributes(path) >= 0;
}

const char *shell_list_made_path(const char *path, char *out, size_t size)
{
    const nls_codepage *codepage = shell_listing_codepage();
    char                there[MADE_PATH_BYTES];
    size_t              length = strlen(path);

    if(!size) return out;

    if(!codepage || nls_codepage_spells_utf8(codepage, NULL, path, length) || length >= sizeof(there))
    {
        snprintf(out, size, "%s", path);
        return out;
    }

    // The longest part of it that is there; the root of a drive always is.
    memcpy(there, path, length + 1);

    while(dos64_get_attributes(there) < 0)
    {
        char *slash = strrchr(there, '\\'), *other = strrchr(there, '/');

        if(other > slash) slash = other;

        if(!slash) break;

        if(slash == there + 2 && there[1] == ':')
        {
            slash[1] = '\0';
            break;
        }

        *slash = '\0';
    }

    length = strlen(there);

    if(!path[length]) return shell_list_path(path, out, size);

    shell_list_path(there, out, size);

    // Each name after it, the directory it goes in growing as they are added.
    char        directory[MADE_PATH_BYTES];
    const char *name = path + length;
    size_t      n    = strlen(out);

    memcpy(directory, there, length + 1);

    while(*name && n + 1 < size)
    {
        // The separator, unless the part there ends in one, as the root does.
        if(*name == '\\' || *name == '/')
        {
            if(n && out[n - 1] != '\\' && out[n - 1] != '/') out[n++] = *name;

            name++;
            continue;
        }

        size_t span = strcspn(name, "\\/");
        char   one[MADE_PATH_BYTES], alias[64];

        snprintf(one, sizeof(one), "%.*s", (int)span, name);

        const char *shown = one;

        if(!nls_codepage_spells_utf8(codepage, NULL, one, span) &&
           shell_made_alias(one, codepage, taken_in, directory, alias, sizeof(alias)))
            shown = alias;

        snprintf(out + n, size - n, "%s", shown);
        n = strlen(out);

        size_t d = strlen(directory);

        snprintf(directory + d, sizeof(directory) - d, "%s%s", d && directory[d - 1] != '\\' ? "\\" : "", one);
        name += span;
    }

    out[n < size ? n : size - 1] = '\0';
    return out;
}