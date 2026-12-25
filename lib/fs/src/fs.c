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
 * @file fs.c
 * @brief Filesystem helpers common to every driver.
 */

#include <base/string.h>

#include <fs/fs.h>

const char *fs_status_text(fs_status status)
{
    switch(status)
    {
        case FS_OK:
            return "success";
        case FS_END:
            return "no more entries";
        case FS_NOT_FS:
            return "unknown filesystem";
        case FS_IO_ERROR:
            return "read or write error";
        case FS_CORRUPT:
            return "filesystem damaged";
        case FS_NOT_FOUND:
            return "not found";
        case FS_NOT_DIRECTORY:
            return "not a directory";
        case FS_IS_DIRECTORY:
            return "is a directory";
        case FS_EXISTS:
            return "already exists";
        case FS_NOT_EMPTY:
            return "directory not empty";
        case FS_NO_SPACE:
            return "no space left";
        case FS_READ_ONLY:
            return "read only";
        case FS_NAME_INVALID:
            return "invalid name";
        case FS_NO_MEMORY:
            return "out of memory";
        case FS_UNSUPPORTED:
            return "not supported";
        case FS_NOT_READY:
            return "not ready";
        case FS_LOCKED:
            return "locked";
        case FS_BAD_PASSWORD:
            return "invalid password";
        case FS_SHARING_VIOLATION:
            return "sharing violation";
        case FS_LOCK_VIOLATION:
            return "lock violation";
    }

    return "unknown error";
}

fs_status fs_mount(const fs_device *device, const fs_driver *const *drivers, fs_volume **volume)
{
    for(; *drivers; drivers++)
    {
        fs_status status = (*drivers)->mount(device, volume);

        if(status != FS_NOT_FS) return status;
    }

    return FS_NOT_FS;
}

void fs_unmount(fs_volume *volume)
{
    if(volume) volume->driver->unmount(volume);
}

void fs_set_codepage(fs_volume *volume, const nls_codepage *codepage)
{ volume->device.codepage = codepage ? codepage : nls_codepage_find(437); }

/** Whether a listed entry's short name has the bytes of @p typed, a name the user gave converted to its 8.3 form. */
static bool same_short(const fs_entry *entry, const uint8_t typed[FS_SHORT_NAME], const nls_codepage *codepage)
{
    uint8_t listed[FS_SHORT_NAME];

    return entry->short_name[0] && fs_short_name_parse(entry->short_name, codepage, listed) &&
           !base_memcmp(listed, typed, FS_SHORT_NAME);
}

fs_status fs_lookup(fs_volume *volume, const fs_entry *directory, const char *name, fs_entry *entry)
{
    if(!(directory->attributes & FS_ATTR_DIRECTORY)) return FS_NOT_DIRECTORY;

    fs_dir   *dir;
    fs_status status = volume->driver->dir_open(volume, directory, &dir);

    if(status != FS_OK) return status;

    // As on DOS, a name typed as an 8.3 name is upper-cased with the code page's own table and compared as bytes.
    uint8_t typed[FS_SHORT_NAME];
    bool    short_typed = fs_short_name_parse(name, volume->device.codepage, typed);

    // A long name wins over another entry's short name, which after a code page change may read the same. On a file
    // system whose names are case-sensitive, a server's, of two names that differ only in case the one written as
    // given wins, the first otherwise.
    fs_entry by_short, by_long;
    bool     found_short = false, found_long = false;

    while((status = volume->driver->dir_read(dir, entry)) == FS_OK)
    {
        if(!nls_utf8_casecmp(entry->name, name))
        {
            if(!base_strcmp(entry->name, name)) break;

            if(!found_long)
            {
                by_long    = *entry;
                found_long = true;
            }

            continue;
        }

        if(!found_short && ((entry->short_name[0] && !nls_utf8_casecmp(entry->short_name, name)) ||
                            (short_typed && same_short(entry, typed, volume->device.codepage))))
        {
            by_short    = *entry;
            found_short = true;
        }
    }

    volume->driver->dir_close(dir);

    if(status == FS_END && (found_long || found_short))
    {
        *entry = found_long ? by_long : by_short;
        return FS_OK;
    }

    return status == FS_END ? FS_NOT_FOUND : status;
}

fs_status fs_walk(fs_volume *volume, const char *path, fs_entry *entry)
{ return fs_walk_named(volume, path, entry, NULL, 0); }

fs_status fs_walk_named(fs_volume *volume, const char *path, fs_entry *entry, char *named, size_t size)
{
    fs_status status = volume->driver->root(volume, entry);
    size_t    used   = 0;

    if(named && size)
    {
        if(size < 2) return FS_NAME_INVALID;

        named[used++] = '\\';
        named[used]   = '\0';
    }

    while(status == FS_OK && *path)
    {
        while(*path == '\\' || *path == '/') path++;

        if(!*path) break;

        char   name[FS_NAME_MAX];
        size_t length = 0;

        while(*path && *path != '\\' && *path != '/')
        {
            if(length + 1 >= sizeof(name)) return FS_NAME_INVALID;

            name[length++] = *path++;
        }

        name[length] = '\0';

        fs_entry found;

        status = fs_lookup(volume, entry, name, &found);

        if(status != FS_OK) break;

        *entry = found;

        if(!named || !size) continue;

        // The name as it is on disk: the long one, or the short one when that is what was given.
        const char *disk = found.short_name[0] && nls_utf8_casecmp(found.name, name) ? found.short_name : found.name;
        size_t      disk_length = base_strlen(disk);

        if(used + disk_length + (used > 1) + 1 > size) return FS_NAME_INVALID;

        if(used > 1) named[used++] = '\\';

        base_memcpy(named + used, disk, disk_length);
        used += disk_length;
        named[used] = '\0';
    }

    return status;
}

static bool same_entry(const fs_entry *a, const fs_entry *b)
{ return a->id == b->id && a->parent == b->parent && a->position == b->position; }

/**
 * Gives the characters of a name written in code page @p from the characters their bytes have in @p to. The name's
 * bytes are read again as a whole, as pairs of a double-byte code page may begin and end elsewhere in another.
 */
static bool recode_name(const char *name, const nls_codepage *from, const nls_codepage *to, char *out, size_t size)
{
    char   bytes[FS_NAME_MAX];
    size_t count = 0;

    while(*name)
    {
        char   encoded[2];
        size_t n      = 0;
        size_t length = nls_codepage_encode_utf8(from, NULL, name, base_strlen(name), encoded, &n);

        if(!length || count + n >= sizeof(bytes)) return false;

        for(size_t i = 0; i < n; i++) bytes[count++] = encoded[i];

        name += length;
    }

    size_t used = nls_codepage_to_utf8(to, bytes, count, out, size);

    return used + 1 < size || !count;
}

/** Finds entry @p was of @p directory in a listing of it: @p now as it is listed now. */
static fs_status find_same(fs_volume *volume, const fs_entry *directory, const fs_entry *was, fs_entry *now)
{
    fs_dir   *dir;
    fs_status status = volume->driver->dir_open(volume, directory, &dir);

    if(status != FS_OK) return status;

    while((status = volume->driver->dir_read(dir, now)) == FS_OK && !same_entry(was, now)) {}

    volume->driver->dir_close(dir);
    return status == FS_END ? FS_NOT_FOUND : status;
}

fs_status fs_walk_recode(fs_volume *volume, const nls_codepage *from, const char *path, char *out, size_t size)
{
    const nls_codepage *to = volume->device.codepage;
    fs_entry            directory;
    fs_status           status = volume->driver->root(volume, &directory);
    size_t              used   = 0;

    if(!from) from = nls_codepage_find(437);

    if(size < 2) return FS_NAME_INVALID;

    out[used++] = '\\';
    out[used]   = '\0';

    while(status == FS_OK && *path)
    {
        while(*path == '\\' || *path == '/') path++;

        if(!*path) break;

        char   name[FS_NAME_MAX], recoded[FS_NAME_MAX];
        size_t length = 0;

        while(*path && *path != '\\' && *path != '/')
        {
            if(length + 1 >= sizeof(name)) return FS_NAME_INVALID;

            name[length++] = *path++;
        }

        name[length] = '\0';

        // The entry the name gave in the old code page.
        fs_entry was, now;

        volume->device.codepage = from;
        status                  = fs_lookup(volume, &directory, name, &was);
        volume->device.codepage = to;

        if(status != FS_OK) break;

        // A long name still finds it; a short name's characters are those its bytes have now.
        const char *kept = name;

        status = fs_lookup(volume, &directory, name, &now);

        if(status != FS_OK || !same_entry(&was, &now))
        {
            if(!recode_name(name, from, to, recoded, sizeof(recoded))) return FS_NAME_INVALID;

            status = fs_lookup(volume, &directory, recoded, &now);

            if(status == FS_OK && !same_entry(&was, &now)) status = FS_NOT_FOUND;

            // An alias made in the code page, as those of the file systems that keep none: the entry is named by its
            // long name, which no code page changes, or by the alias it has now where DOS cannot take its long name.
            if(status != FS_OK && (status = find_same(volume, &directory, &was, &now)) == FS_OK)
                base_strlcpy(recoded, now.name, sizeof(recoded));

            if(status != FS_OK) break;

            kept = recoded;
        }

        size_t kept_length = base_strlen(kept);

        if(used + kept_length + (used > 1) + 1 > size) return FS_NAME_INVALID;

        if(used > 1) out[used++] = '\\';

        base_memcpy(out + used, kept, kept_length);
        used += kept_length;
        out[used] = '\0';
        directory = now;
    }

    return status;
}