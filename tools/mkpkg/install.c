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
 * @file install.c
 * @brief Installs packages of a repository into a directory of the host, with lib/pkg, as PKG installs them on a drive.
 *
 * The images are made from these directories: the live image with every package installed, the installer's with DOS64
 * alone. The index is the build's own, so its signature is not checked.
 */

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <pkg/index.h>
#include <pkg/install.h>
#include <pkg/resolve.h>

#include "install.h"

/** The host path of a drive's @p path, its backslashes turned to slashes, below the root @p context. */
static char *host_path(void *context, const char *path)
{
    static char out[PKG_PATH_MAX * 4];

    snprintf(out, sizeof(out), "%s/%s", (const char *)context, path);

    for(char *p = out; *p; p++)
        if(*p == '\\') *p = '/';

    return out;
}

static bool host_exists(void *c, const char *p, bool *directory)
{
    struct stat st;

    if(stat(host_path(c, p), &st) != 0) return false;

    *directory = S_ISDIR(st.st_mode);
    return true;
}

static bool host_mkdir(void *c, const char *p) { return mkdir(host_path(c, p), 0755) == 0; }

static bool host_rmdir(void *c, const char *p) { return rmdir(host_path(c, p)) == 0; }

static bool host_remove(void *c, const char *p) { return unlink(host_path(c, p)) == 0; }

static void *host_create(void *c, const char *p) { return fopen(host_path(c, p), "wb"); }

static bool host_write(void *f, const void *d, size_t n) { return fwrite(d, 1, n, f) == n; }

static bool host_finish(void *f) { return fclose(f) == 0; }

static void *host_open(void *c, const char *p) { return fopen(host_path(c, p), "rb"); }

static bool host_read(void *f, void *b, size_t n, size_t *done)
{
    *done = fread(b, 1, n, f);
    return !ferror(f);
}

static void host_close(void *f) { fclose(f); }

static bool host_list(void *c, const char *p, bool (*found)(void *, const char *), void *a)
{
    DIR *dir = opendir(host_path(c, p));

    if(!dir) return false;

    for(struct dirent *e; (e = readdir(dir));)
        if(e->d_type == DT_REG && !found(a, e->d_name)) break;

    closedir(dir);
    return true;
}

static bool read_at(void *context, uint64_t offset, void *buffer, size_t size)
{ return fseeko(context, (off_t)offset, SEEK_SET) == 0 && fread(buffer, 1, size, context) == size; }

static bool fail(char *error, size_t size, const char *format, const char *a, const char *b)
{
    snprintf(error, size, format, a, b);
    return false;
}

static char *read_text(const char *path)
{
    FILE *f = fopen(path, "rb");

    if(!f) return NULL;

    fseek(f, 0, SEEK_END);

    long  size = ftell(f);
    char *text = size >= 0 ? malloc((size_t)size + 1) : NULL;

    fseek(f, 0, SEEK_SET);

    if(text && fread(text, 1, (size_t)size, f) != (size_t)size)
    {
        free(text);
        text = NULL;
    }

    if(text) text[size] = '\0';

    fclose(f);
    return text;
}

/** Installs the package of @p e, from the repository's directory. */
static bool install_one(const char *repository, const pkg_target *target, pkg_db *db, const pkg_index_entry *e,
                        char *error, size_t size)
{
    char path[PKG_PATH_MAX * 3];

    snprintf(path, sizeof(path), "%s/%s", repository, e->file);

    FILE *f = fopen(path, "rb");

    if(!f) return fail(error, size, "%s cannot be read%s", path, "");

    struct stat st;
    pkg_zip     zip;

    if(fstat(fileno(f), &st) != 0 || pkg_zip_open(&zip, read_at, f, (uint64_t)st.st_size) != PKG_ZIP_OK)
    {
        fclose(f);
        return fail(error, size, "%s is not a package%s", path, "");
    }

    pkg_options options = {0};
    pkg_report  report;
    pkg_status  status = pkg_install(target, db, &zip, e->kind, e->name, &options, &report);

    pkg_zip_close(&zip);
    fclose(f);

    if(status != PKG_OK)
        fail(error, size, "%s: %s", e->name, report.failed[0] ? report.failed : pkg_message(status));
    else
        printf("mkpkg: %s %s installed\n", e->name, e->version);

    pkg_report_free(&report);
    return status == PKG_OK;
}

bool mkpkg_install(const char *repository, const char *root, const char *const *names, int count, char *error,
                   size_t error_size)
{
    char path[PKG_PATH_MAX * 2];

    snprintf(path, sizeof(path), "%s/%s", repository, PKG_INDEX_FILE);

    char     *text = read_text(path);
    pkg_index index;

    pkg_index_init(&index);

    if(!text) return fail(error, error_size, "%s cannot be read%s", path, "");

    bool parsed = pkg_index_parse(text, &index, error, error_size);

    free(text);

    if(!parsed) return false;

    mkdir(root, 0755);

    pkg_target target = {(void *)root, host_exists, host_mkdir, host_rmdir, host_remove, host_create,
                         host_write,   host_finish, host_open,  host_read,  host_close,  host_list};
    pkg_db     db;

    if(pkg_db_load(&target, &db) != PKG_OK)
    {
        pkg_index_free(&index);
        return fail(error, error_size, "the records in %s cannot be read%s", root, "");
    }

    // Every package of the index when none is named.
    const char **wanted    = calloc(index.count + 1, sizeof(char *));
    pkg_info    *available = calloc(index.count + 1, sizeof(pkg_info));
    pkg_info    *installed = calloc(db.count + 1, sizeof(pkg_info));
    uint32_t    *order = calloc(index.count + 1, sizeof(uint32_t)), order_count = 0, wanted_count = 0;
    bool         ok = wanted && available && installed && order;

    for(uint32_t i = 0; ok && i < index.count; i++)
    {
        const pkg_index_entry *e = &index.entries[i];

        available[i] = (pkg_info){.depends        = e->depends,
                                  .conflicts      = e->conflicts,
                                  .depend_count   = e->depend_count,
                                  .conflict_count = e->conflict_count};
        snprintf(available[i].name, sizeof(available[i].name), "%s", e->name);
        snprintf(available[i].version, sizeof(available[i].version), "%s", e->version);

        if(!count) wanted[wanted_count++] = e->name;
    }

    for(int i = 0; ok && i < count; i++) wanted[wanted_count++] = names[i];

    for(uint32_t i = 0; ok && i < db.count; i++) installed[i] = pkg_info_of(&db.records[i].manifest);

    pkg_problem        problem;
    pkg_resolve_status status = ok ? pkg_resolve_install(available, index.count, installed, db.count, wanted,
                                                         wanted_count, order, &order_count, &problem)
                                   : PKG_RESOLVE_NO_MEMORY;

    if(status != PKG_RESOLVE_OK)
    {
        pkg_resolve_message(status, &problem, error, error_size);
        ok = false;
    }

    for(uint32_t i = 0; ok && i < order_count; i++)
        ok = install_one(repository, &target, &db, &index.entries[order[i]], error, error_size);

    free(wanted);
    free(available);
    free(installed);
    free(order);
    pkg_db_free(&db);
    pkg_index_free(&index);
    return ok;
}