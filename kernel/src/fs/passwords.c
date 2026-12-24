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
#include <fs/path.h>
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

/** Writes @p directory, a path from the root, and @p name joined to @p out. */
static bool join(const char *directory, const char *name, char *out, size_t size)
{
    size_t length = base_strlen(directory);

    if(length + base_strlen(name) + 2 > size) return false;

    base_strlcpy(out, directory, size);

    if(!length || out[length - 1] != '\\') base_strlcat(out, "\\", size);

    base_strlcat(out, name, size);
    return true;
}

/** Splits a path from the root into its directory and its last name; false for the root. */
static bool split_path(const char *path, char *directory, size_t size, const char **name)
{
    const char *last = base_strrchr(path, '\\');

    if(!last || !last[1]) return false;

    size_t length = last == path ? 1 : (size_t)(last - path);

    if(length >= size) return false;

    base_memcpy(directory, path, length);
    directory[length] = '\0';
    *name             = last + 1;
    return true;
}

/** The password file of a directory: its bytes, none when it is not there. */
static fs_status load(const passwords_volume *v, const char *directory, uint8_t **data, size_t *size)
{
    char path[FS_PATH_MAX];

    *data = NULL;
    *size = 0;

    if(!join(directory, FS_PASSWORD_FILE, path, sizeof(path))) return FS_NAME_INVALID;

    fs_status status = v->read(v->context, path, data, size);

    return status == FS_NOT_FOUND ? FS_OK : status;
}

/** Writes the password file of a directory anew, or deletes it when no record is left. */
static fs_status store(const passwords_volume *v, const char *directory, const uint8_t *data, size_t size)
{
    char path[FS_PATH_MAX];

    if(!join(directory, FS_PASSWORD_FILE, path, sizeof(path))) return FS_NAME_INVALID;

    return v->write(v->context, path, data, size);
}

/** The password of @p entry, in @p directory. */
static fs_status password_of(const passwords_volume *v, const char *directory, const fs_entry *entry, fs_password *out)
{
    base_memset(out, 0, sizeof(*out));

    if(entry->drdos_rights)
    {
        out->rights     = entry->drdos_rights;
        out->drdos      = true;
        out->drdos_hash = entry->drdos_hash;
        return FS_OK;
    }

    if(v->drdos) return FS_OK;

    uint8_t  *data;
    size_t    size;
    fs_status status = load(v, directory, &data, &size);

    if(status == FS_OK) status = fs_password_file_find(data, size, entry->name, out);

    if(data) v->release(data);

    return status;
}

fs_status passwords_check(const passwords_volume *volume, const char *path, const char *current, uint16_t needs,
                          const passwords_given *given, const char *last, const char *global)
{
    fs_entry  entry;
    char      name[FS_NAME_MAX], here[FS_NAME_MAX], directory[FS_PATH_MAX] = "\\", walked[FS_PATH_MAX];
    fs_status status = FS_OK;

    // Whether the names so far are those of the current directory, or of one above it.
    bool on_current = current != NULL;

    while(status == FS_OK && next_name(&path, name, sizeof(name)))
    {
        const char *rest    = path;
        bool        is_last = !next_name(&rest, here, sizeof(here));

        if(!join(directory, name, walked, sizeof(walked)) || volume->lookup(volume->context, walked, &entry) != FS_OK)
            return FS_OK;

        if(on_current)
            on_current = next_name(&current, here, sizeof(here)) &&
                         (!nls_utf8_casecmp(here, entry.name) ||
                          (entry.short_name[0] && !nls_utf8_casecmp(here, entry.short_name)));

        uint16_t wanted = is_last ? needs : FS_DRDOS_NEEDS_READ;

        if(wanted == FS_DRDOS_NEEDS_READ && (entry.attributes & FS_ATTR_DIRECTORY) && on_current) wanted = 0;

        if(wanted)
        {
            fs_password kept;

            if((status = password_of(volume, directory, &entry, &kept)) != FS_OK) return status;

            if((kept.rights & wanted) && !(is_last && fs_password_matches(&kept, last)) &&
               !fs_password_matches(&kept, given_for(given, &entry)) && !fs_password_matches(&kept, global))
                return FS_BAD_PASSWORD;
        }

        if(is_last) break;

        if(!(entry.attributes & FS_ATTR_DIRECTORY)) return FS_OK;

        base_strlcpy(directory, walked, sizeof(directory));
    }

    return status;
}

fs_status passwords_get(const passwords_volume *volume, const char *path, fs_password *out)
{
    char        directory[FS_PATH_MAX];
    const char *name;
    fs_entry    entry;

    base_memset(out, 0, sizeof(*out));

    // The root has no entry, and so no password.
    if(!split_path(path, directory, sizeof(directory), &name)) return FS_OK;

    fs_status status = volume->lookup(volume->context, path, &entry);

    return status == FS_OK ? password_of(volume, directory, &entry, out) : status;
}

/** Rewrites a directory's password file: without @p name's record, with @p record's for @p new_name. */
static fs_status edit(const passwords_volume *v, const char *directory, const char *name, const char *new_name,
                      const fs_password *record)
{
    uint8_t  *data, *made;
    size_t    size, made_size;
    fs_status status = load(v, directory, &data, &size);

    if(status == FS_OK)
        status = fs_password_file_edit(data, size, name, new_name, record, v->allocate, v->release, &made, &made_size);

    // Nothing was there, nor is: the file is not written.
    if(status == FS_OK && (size || made_size)) status = store(v, directory, made, made_size);

    if(status == FS_OK && made) v->release(made);

    if(data) v->release(data);

    return status;
}

fs_status passwords_set(const passwords_volume *volume, const char *path, uint16_t rights, const char *password,
                        const uint8_t salt[FS_PASSWORD_SALT])
{
    char        directory[FS_PATH_MAX];
    const char *name;
    fs_entry    entry;
    fs_password made;
    uint8_t     field[FS_DRDOS_PASSWORD_LENGTH];

    if(!split_path(path, directory, sizeof(directory), &name) || fs_password_is_file(name)) return FS_NAME_INVALID;

    if(rights && !fs_drdos_password_field(password, field)) return FS_NAME_INVALID;

    fs_status status = volume->lookup(volume->context, path, &entry);

    if(status != FS_OK) return status;

    if(volume->drdos)
        return volume->set_drdos(volume->context, path, rights ? fs_drdos_password_hash(field) : 0, rights);

    if(rights && (status = fs_password_make(rights, password, salt, &made)) != FS_OK) return status;

    return edit(volume, directory, entry.name, entry.name, rights ? &made : NULL);
}

fs_status passwords_set_level(const passwords_volume *volume, const char *path, uint16_t rights)
{
    char        directory[FS_PATH_MAX];
    const char *name;
    fs_entry    entry;
    fs_password kept;

    if(!rights) return FS_NAME_INVALID;

    if(!split_path(path, directory, sizeof(directory), &name)) return FS_NOT_FOUND;

    fs_status status = volume->lookup(volume->context, path, &entry);

    if(status != FS_OK) return status;

    if(entry.drdos_rights) return volume->set_drdos(volume->context, path, entry.drdos_hash, rights);

    if(volume->drdos) return FS_NOT_FOUND;

    if((status = password_of(volume, directory, &entry, &kept)) != FS_OK) return status;

    if(!kept.rights) return FS_NOT_FOUND;

    kept.rights = rights;
    return edit(volume, directory, entry.name, entry.name, &kept);
}

fs_status passwords_move(const passwords_volume *volume, const char *from, const char *name, const char *to,
                         const char *new_name)
{
    if(volume->drdos || fs_password_is_file(name)) return FS_OK;

    uint8_t    *data;
    size_t      size;
    fs_password kept;
    fs_status   status = load(volume, from, &data, &size);

    if(status == FS_OK) status = fs_password_file_find(data, size, name, &kept);

    if(data) volume->release(data);

    // Nothing to move: the file is not even written.
    if(status != FS_OK || !kept.rights) return status;

    bool same = to && !nls_utf8_casecmp(from, to);

    status = edit(volume, from, name, same ? new_name : NULL, same ? &kept : NULL);

    if(status != FS_OK || !to || same) return status;

    return edit(volume, to, new_name, new_name, &kept);
}