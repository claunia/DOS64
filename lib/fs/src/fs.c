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

fs_status fs_lookup(fs_volume *volume, const fs_entry *directory, const char *name, fs_entry *entry)
{
    if(!(directory->attributes & FS_ATTR_DIRECTORY)) return FS_NOT_DIRECTORY;

    fs_dir   *dir;
    fs_status status = volume->driver->dir_open(volume, directory, &dir);

    if(status != FS_OK) return status;

    while((status = volume->driver->dir_read(dir, entry)) == FS_OK)
        if(!nls_utf8_casecmp(entry->name, name) || (entry->short_name[0] && !nls_utf8_casecmp(entry->short_name, name)))
            break;

    volume->driver->dir_close(dir);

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