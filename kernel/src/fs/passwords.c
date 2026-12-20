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
 * @file passwords.c
 * @brief The passwords of files and directories, as DR-DOS 6 checks them (D239).
 */

#include <base/string.h>
#include <nls/codepage.h>

#include "fs/passwords.h"

static bool separator(char c) { return c == '\\' || c == '/'; }

/** Copies at most @p size - 1 bytes of @p length at @p from to @p to, with a terminator. */
static void copy(char *to, size_t size, const char *from, size_t length)
{
    if(length >= size) length = size - 1;

    base_memcpy(to, from, length);
    to[length] = '\0';
}

bool passwords_split(const char *path, char *clean, size_t size, passwords_given *given,
                     bool (*exists)(void *context, const char *path), void *context)
{
    base_memset(given, 0, sizeof(*given));

    if(base_strlen(path) >= size) return false;

    if(!base_strchr(path, ';'))
    {
        base_strlcpy(clean, path, size);
        return true;
    }

    size_t      out = 0;
    const char *p   = path;

    clean[0] = '\0';

    while(*p)
    {
        // A separator is copied as it is; a name runs to the next one.
        if(separator(*p))
        {
            clean[out++] = *p++;
            clean[out]   = '\0';
            continue;
        }

        const char *end = p;

        while(*end && !separator(*end)) end++;

        size_t      length = (size_t)(end - p);
        const char *semi   = NULL;

        for(const char *c = p; c < end; c++)
            if(*c == ';') semi = c;

        base_memcpy(clean + out, p, length);
        clean[out + length] = '\0';

        // The name as it is written, when there is an entry of that name, or else the name before its last ';'.
        if(semi && semi > p && !(exists && exists(context, clean)))
        {
            const char *password = semi + 1;
            size_t      kept     = (size_t)(semi - p);
            size_t      typed    = (size_t)(end - password);

            if(!*end)
                copy(given->last, sizeof(given->last), password, typed);
            else if(given->count < PASSWORDS_GIVEN)
            {
                copy(given->directories[given->count].name, PASSWORDS_NAME, p, kept);
                copy(given->directories[given->count].password, sizeof(given->directories[0].password), password,
                     typed);
                given->count++;
            }

            length              = kept;
            clean[out + length] = '\0';
        }

        out += length;
        p = end;
    }

    return true;
}

/** The password given after a directory's name, or NULL. */
static const char *given_for(const passwords_given *given, const fs_entry *entry)
{
    for(int i = 0; given && i < given->count; i++)
        if(!nls_utf8_casecmp(given->directories[i].name, entry->name) ||
           (entry->short_name[0] && !nls_utf8_casecmp(given->directories[i].name, entry->short_name)))
            return given->directories[i].password;

    return NULL;
}

/** The next name of a path from @p *at, in @p name; false at its end. */
static bool next_name(const char **at, char *name, size_t size)
{
    const char *p = *at;

    while(separator(*p)) p++;

    if(!*p) return false;

    const char *end = p;

    while(*end && !separator(*end)) end++;

    copy(name, size, p, (size_t)(end - p));
    *at = end;
    return true;
}

fs_status passwords_check(fs_volume *volume, const char *path, const char *current, uint16_t needs,
                          const passwords_given *given, const char *last, const char *global)
{
    fs_entry  directory, entry;
    char      name[FS_NAME_MAX], here[FS_NAME_MAX];
    fs_status status = volume->driver->root(volume, &directory);

    // Whether the names so far are those of the current directory, or of one above it.
    bool on_current = current != NULL;

    while(status == FS_OK && next_name(&path, name, sizeof(name)))
    {
        const char *rest    = path;
        bool        is_last = !next_name(&rest, here, sizeof(here));

        if(fs_lookup(volume, &directory, name, &entry) != FS_OK) return FS_OK;

        if(on_current)
            on_current = next_name(&current, here, sizeof(here)) &&
                         (!nls_utf8_casecmp(here, entry.name) ||
                          (entry.short_name[0] && !nls_utf8_casecmp(here, entry.short_name)));

        uint16_t wanted = is_last ? needs : FS_DRDOS_NEEDS_READ;

        if(wanted == FS_DRDOS_NEEDS_READ && (entry.attributes & FS_ATTR_DIRECTORY) && on_current) wanted = 0;

        if(wanted)
        {
            fs_password kept;

            if((status = fs_password_get(volume, &directory, &entry, &kept)) != FS_OK) return status;

            if((kept.rights & wanted) && !(is_last && fs_password_matches(&kept, last)) &&
               !fs_password_matches(&kept, given_for(given, &entry)) && !fs_password_matches(&kept, global))
                return FS_BAD_PASSWORD;
        }

        if(is_last) break;

        if(!(entry.attributes & FS_ATTR_DIRECTORY)) return FS_OK;

        directory = entry;
    }

    return status;
}