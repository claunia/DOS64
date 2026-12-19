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
 * @file index.c
 * @brief mkpkg's repository indexes: reading each package of a directory for its entry.
 */

#define _GNU_SOURCE

#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include <pkg/zip.h>

#include "index.h"

static bool read_at(void *context, uint64_t offset, void *buffer, size_t size)
{ return pread(*(int *)context, buffer, size, (off_t)offset) == (ssize_t)size; }

static int by_name(const void *a, const void *b) { return strcasecmp(*(char *const *)a, *(char *const *)b); }

static bool fail(char *error, size_t size, const char *file, const char *what)
{
    snprintf(error, size, "%s: %s", file, what);
    return false;
}

/** The size and SHA-256 of the open file @p fd. */
static bool hash(int fd, uint64_t *size, uint8_t digest[32])
{
    void         *state = pkg_sha256_start();
    unsigned char buffer[1 << 16];
    ssize_t       got;

    if(!state) return false;

    *size = 0;

    while((got = pread(fd, buffer, sizeof(buffer), (off_t)*size)) > 0)
    {
        pkg_sha256_add(state, buffer, (size_t)got);
        *size += (uint64_t)got;
    }

    pkg_sha256_finish(state, digest);
    return got == 0;
}

/** The entry of a DOS64 package, from its manifest. */
static bool add_file(const char *directory, const char *file, pkg_index *index, char *error, size_t size)
{
    char path[PKG_PATH_MAX * 2], name[PKG_NAME_MAX];
    int  fd;

    snprintf(path, sizeof(path), "%s/%s", directory, file);

    // The name is the file's, without its extension, in capitals as DOS64 shows names.
    size_t length = strlen(file) - 4;

    if(length >= sizeof(name)) return fail(error, size, file, "the name is too long for a package's");

    for(size_t i = 0; i < length; i++) name[i] = file[i] >= 'a' && file[i] <= 'z' ? (char)(file[i] - 32) : file[i];

    name[length] = '\0';

    if(!pkg_name_valid(name)) return fail(error, size, file, "a package's name is letters, digits, - and _");

    if((fd = open(path, O_RDONLY)) < 0) return fail(error, size, file, "cannot be read");

    struct stat st;
    pkg_zip     zip;
    bool        dos64 = !strcasecmp(file + length, ".PKG");

    if(fstat(fd, &st) != 0 || pkg_zip_open(&zip, read_at, &fd, (uint64_t)st.st_size) != PKG_ZIP_OK)
    {
        close(fd);
        return fail(error, size, file, "is not a ZIP archive that DOS64 reads");
    }

    pkg_index_entry e;
    char            why[200];
    bool ok = pkg_index_entry_of_zip(&zip, dos64 ? PKG_KIND_DOS64 : PKG_KIND_FREEDOS, name, &e, why, sizeof(why)) ||
              fail(error, size, file, why);

    pkg_zip_close(&zip);

    if(ok && dos64 && pkg_name_compare(e.name, name))
        ok = fail(error, size, file, "the package's file is not named as its manifest names it");

    if(ok && !hash(fd, &e.size, e.sha256)) ok = fail(error, size, file, "cannot be read");

    close(fd);

    if(ok)
    {
        snprintf(e.file, sizeof(e.file), "%s", file);
        ok = pkg_index_add(index, &e) || fail(error, size, file, "there is not enough memory");
    }

    pkg_index_entry_free(&e);
    return ok;
}

bool mkpkg_index_directory(const char *directory, const char *title, pkg_index *index, char *error, size_t error_size)
{
    DIR           *dir = opendir(directory);
    struct dirent *entry;
    char         **names = NULL;
    size_t         count = 0;

    pkg_index_init(index);

    if(!dir) return fail(error, error_size, directory, "cannot be read");

    snprintf(index->title, sizeof(index->title), "%s", title ? title : "");

    while((entry = readdir(dir)))
    {
        size_t n = strlen(entry->d_name);

        if(n > 4 && (!strcasecmp(entry->d_name + n - 4, ".PKG") || !strcasecmp(entry->d_name + n - 4, ".ZIP")))
        {
            names          = realloc(names, (count + 1) * sizeof(char *));
            names[count++] = strdup(entry->d_name);
        }
    }

    closedir(dir);
    qsort(names, count, sizeof(char *), by_name);

    bool ok = true;

    for(size_t i = 0; i < count; i++)
    {
        ok = ok && add_file(directory, names[i], index, error, error_size);
        free(names[i]);
    }

    free(names);

    if(!ok) pkg_index_free(index);

    return ok;
}