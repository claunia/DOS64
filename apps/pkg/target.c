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
 * @file target.c
 * @brief PKG's drive: lib/pkg's file calls over DOS64's system calls.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>

#include "pkg.h"

typedef struct
{
    int64_t handle;
    bool    failed;
} open_file;

/** "X:\path" for the target's drive. */
static void full(void *context, const char *path, char *out)
{ snprintf(out, PKG_PATH_MAX + 4, "%c:\\%s", *(char *)context, path); }

static bool exists(void *context, const char *path, bool *directory)
{
    char    p[PKG_PATH_MAX + 4];
    int64_t attributes;

    full(context, path, p);
    attributes = dos64_get_attributes(p);

    if(attributes < 0) return false;

    *directory = attributes & 0x10;
    return true;
}

static bool make_directory(void *context, const char *path)
{
    char p[PKG_PATH_MAX + 4];

    full(context, path, p);
    return dos64_mkdir(p) >= 0;
}

static bool remove_directory(void *context, const char *path)
{
    char p[PKG_PATH_MAX + 4];

    full(context, path, p);
    return dos64_rmdir(p) >= 0;
}

static bool remove_file(void *context, const char *path)
{
    char p[PKG_PATH_MAX + 4];

    full(context, path, p);

    // Read-only, hidden or system: it goes all the same.
    dos64_set_attributes(p, 0);
    return dos64_delete(p) >= 0;
}

static void *open_with(void *context, const char *path, unsigned flags)
{
    char       p[PKG_PATH_MAX + 4];
    open_file *f = malloc(sizeof(*f));

    if(!f) return NULL;

    full(context, path, p);
    f->handle = dos64_open(p, flags, 0);
    f->failed = false;

    if(f->handle < 0)
    {
        free(f);
        return NULL;
    }

    return f;
}

static void *create(void *context, const char *path)
{ return open_with(context, path, DOS64_OPEN_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_TRUNCATE); }

static void *open_file_to_read(void *context, const char *path) { return open_with(context, path, DOS64_OPEN_READ); }

static bool write_file(void *file, const void *data, size_t size)
{
    open_file *f = file;

    if(dos64_write(f->handle, data, size) != (int64_t)size) f->failed = true;

    return !f->failed;
}

static bool finish(void *file)
{
    open_file *f  = file;
    bool       ok = !f->failed && dos64_close(f->handle) >= 0;

    free(f);
    return ok;
}

static bool read_file(void *file, void *buffer, size_t size, size_t *done)
{
    int64_t got = dos64_read(((open_file *)file)->handle, buffer, size);

    *done = got > 0 ? (size_t)got : 0;
    return got >= 0;
}

static void close_file(void *file)
{
    dos64_close(((open_file *)file)->handle);
    free(file);
}

static bool list(void *context, const char *directory, bool (*found)(void *argument, const char *name), void *argument)
{
    char             pattern[PKG_PATH_MAX + 8];
    dos64_find_data *data = malloc(sizeof(*data));

    if(!data) return false;

    snprintf(pattern, sizeof(pattern), "%c:\\%s\\*", *(char *)context, directory);

    int64_t search = dos64_find_first(pattern, 0x06, data);

    if(search < 0)
    {
        free(data);
        return search == -DOS64_E_FILE_NOT_FOUND || search == -DOS64_E_NO_MORE_FILES;
    }

    do
        if(!(data->info.attributes & 0x18) && !found(argument, data->name)) break;
    while(dos64_find_next(search, data) >= 0);

    dos64_find_close(search);
    free(data);
    return true;
}

void pkg_dos64_target(pkg_target *t, char *drive)
{
    *t = (pkg_target){.context          = drive,
                      .exists           = exists,
                      .make_directory   = make_directory,
                      .remove_directory = remove_directory,
                      .remove           = remove_file,
                      .create           = create,
                      .write            = write_file,
                      .finish           = finish,
                      .open             = open_file_to_read,
                      .read             = read_file,
                      .close            = close_file,
                      .list             = list};
}