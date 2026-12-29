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
 * @brief Installed packages: records, and installing, upgrading, removing and verifying packages on a drive.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pkg/groups.h>
#include <pkg/install.h>

#define PIECE (64u * 1024u)

const char *pkg_message(pkg_status status)
{
    switch(status)
    {
        case PKG_OK:
            return "Done";
        case PKG_IO_ERROR:
            return "The drive could not be read or written";
        case PKG_CORRUPT:
            return "The package is damaged";
        case PKG_CONFLICT:
            return "Files of another package, or of none, are in the way";
        case PKG_NO_MEMORY:
            return "There is not enough memory";
        case PKG_STOPPED:
            return "Stopped";
        case PKG_NOT_INSTALLED:
            return "The package is not installed";
        case PKG_PROTECTED:
            return "DOS64 itself can be upgraded but not removed";
        default:
            return "The file is not a package";
    }
}

// ----- Lists of paths

static bool paths_add(pkg_paths *list, const char *path)
{
    char (*bigger)[PKG_PATH_MAX] = realloc(list->paths, (list->count + 1) * sizeof(*list->paths));

    if(!bigger) return false;

    list->paths = bigger;
    snprintf(list->paths[list->count++], PKG_PATH_MAX, "%s", path);
    return true;
}

static bool paths_has(const pkg_paths *list, const char *path)
{
    for(uint32_t i = 0; i < list->count; i++)
        if(!pkg_name_compare(list->paths[i], path)) return true;

    return false;
}

static void paths_free(pkg_paths *list)
{
    free(list->paths);
    list->paths = NULL;
    list->count = 0;
}

void pkg_report_free(pkg_report *report)
{
    paths_free(&report->conflicts);
    paths_free(&report->kept);
    paths_free(&report->renewed);
    paths_free(&report->damaged);
    report->failed[0] = '\0';
}

static pkg_status fail(pkg_report *report, const char *path, pkg_status status)
{
    snprintf(report->failed, sizeof(report->failed), "%s", path);
    return status;
}

// ----- Files on the target

/** A file's SHA-256 on the target; false when it is not there or cannot be read. */
static bool hash_file(const pkg_target *t, const char *path, uint8_t digest[32])
{
    bool directory;

    if(!t->exists(t->context, path, &directory) || directory) return false;

    void *file = t->open(t->context, path);

    if(!file) return false;

    void    *state  = pkg_sha256_start();
    uint8_t *buffer = malloc(PIECE);
    size_t   got    = 0;
    bool     ok     = state && buffer;

    while(ok && (ok = t->read(file, buffer, PIECE, &got)) && got) pkg_sha256_add(state, buffer, got);

    t->close(file);
    free(buffer);

    if(state) pkg_sha256_finish(state, digest);

    return ok;
}

/** Whether the file at @p path is there and as @p file says. */
static bool unchanged(const pkg_target *t, const pkg_file *file)
{
    uint8_t digest[32];

    return hash_file(t, file->path, digest) && !memcmp(digest, file->sha256, 32);
}

/** Makes the directories @p path is in, adding those it makes to @p made when not NULL. */
static bool make_directories(const pkg_target *t, const char *path, pkg_paths *made)
{
    char partial[PKG_PATH_MAX];

    for(const char *slash = strchr(path, '\\'); slash; slash = strchr(slash + 1, '\\'))
    {
        size_t n = (size_t)(slash - path);
        bool   directory;

        if(n >= sizeof(partial)) return false;

        memcpy(partial, path, n);
        partial[n] = '\0';

        if(t->exists(t->context, partial, &directory))
        {
            if(!directory) return false;

            continue;
        }

        if(!t->make_directory(t->context, partial)) return false;

        if(made && !paths_has(made, partial) && !paths_add(made, partial)) return false;
    }

    return true;
}

static bool write_text(const pkg_target *t, const char *path, const char *text)
{
    if(!make_directories(t, path, NULL)) return false;

    void *file = t->create(t->context, path);

    if(!file) return false;

    bool written = t->write(file, text, strlen(text));

    return t->finish(file) && written;
}

static char *read_text(const pkg_target *t, const char *path)
{
    void *file = t->open(t->context, path);

    if(!file) return NULL;

    size_t size = 0, capacity = 16384, got;
    char  *text = malloc(capacity);

    while(text && t->read(file, text + size, capacity - size - 1, &got) && got)
    {
        size += got;

        if(size + 1 == capacity)
        {
            char *bigger = realloc(text, capacity *= 2);

            if(!bigger)
            {
                free(text);
                text = NULL;
            }
            else
                text = bigger;
        }
    }

    t->close(file);

    if(text) text[size] = '\0';

    return text;
}

// ----- Records

static void record_path(const char *name, const char *extension, char *out)
{ snprintf(out, PKG_PATH_MAX, "%s\\%s.%s", PKG_RECORDS, name, extension); }

static void record_free(pkg_record *r)
{
    pkg_manifest_free(&r->manifest);
    free(r->directories);
    memset(r, 0, sizeof(*r));
}

void pkg_db_free(pkg_db *db)
{
    for(uint32_t i = 0; i < db->count; i++) record_free(&db->records[i]);

    free(db->records);
    db->records = NULL;
    db->count   = 0;
}

const pkg_record *pkg_db_find(const pkg_db *db, const char *name)
{
    for(uint32_t i = 0; i < db->count; i++)
        if(!pkg_name_compare(db->records[i].manifest.name, name)) return &db->records[i];

    return NULL;
}

const pkg_record *pkg_db_owner(const pkg_db *db, const char *path)
{
    for(uint32_t i = 0; i < db->count; i++)
        if(pkg_manifest_find_file(&db->records[i].manifest, path)) return &db->records[i];

    return NULL;
}

/** Reads [Installed] and [Directories], which the manifest's reader passes over. */
static bool read_installed(const char *text, pkg_record *r)
{
    enum
    {
        OTHER,
        INSTALLED,
        DIRECTORIES
    } in = OTHER;

    r->kind     = PKG_KIND_DOS64;
    r->complete = false;

    for(const char *at = text; *at;)
    {
        size_t      length = strcspn(at, "\r\n");
        const char *line   = at;

        at += length;
        at += strspn(at, "\r\n");

        if(!length || line[0] == ';') continue;

        if(line[0] == '[')
        {
            in = !strncmp(line, "[Installed]", 11)     ? INSTALLED
                 : !strncmp(line, "[Directories]", 13) ? DIRECTORIES
                                                       : OTHER;
            continue;
        }

        if(in == INSTALLED)
        {
            if(length == 12 && !strncmp(line, "Kind=FreeDOS", 12)) r->kind = PKG_KIND_FREEDOS;

            if(length == 16 && !strncmp(line, "Status=Installed", 16)) r->complete = true;
        }
        else if(in == DIRECTORIES && length < PKG_PATH_MAX)
        {
            char (*bigger)[PKG_PATH_MAX] = realloc(r->directories, (r->directory_count + 1) * sizeof(*r->directories));

            if(!bigger) return false;

            r->directories = bigger;
            memcpy(r->directories[r->directory_count], line, length);
            r->directories[r->directory_count++][length] = '\0';
        }
    }

    return true;
}

typedef struct
{
    const pkg_target *target;
    pkg_db           *db;
    pkg_status        status;
} loading;

static bool load_one(void *argument, const char *name)
{
    loading *l = argument;
    size_t   n = strlen(name);
    char     path[PKG_PATH_MAX];

    if(n < 5 || pkg_name_compare(name + n - 4, ".INI")) return true;

    snprintf(path, sizeof(path), "%s\\%s", PKG_RECORDS, name);

    char *text = read_text(l->target, path);

    if(!text) return true;

    pkg_record r;

    memset(&r, 0, sizeof(r));

    // A record that does not read is passed over: the package it was is unknown.
    if(pkg_manifest_parse(text, &r.manifest, NULL, 0) && read_installed(text, &r))
    {
        pkg_record *bigger = realloc(l->db->records, (l->db->count + 1) * sizeof(pkg_record));

        if(!bigger)
        {
            record_free(&r);
            l->status = PKG_NO_MEMORY;
            free(text);
            return false;
        }

        l->db->records                 = bigger;
        l->db->records[l->db->count++] = r;
    }
    else
        record_free(&r);

    free(text);
    return true;
}

pkg_status pkg_db_load(const pkg_target *target, pkg_db *db)
{
    loading l = {target, db, PKG_OK};
    bool    directory;

    memset(db, 0, sizeof(*db));

    if(!target->exists(target->context, PKG_RECORDS, &directory)) return PKG_OK;

    if(!target->list(target->context, PKG_RECORDS, load_one, &l) && l.status == PKG_OK) return PKG_IO_ERROR;

    return l.status;
}

/** Writes a package's record. */
static bool write_record(const pkg_target *t, const pkg_record *r)
{
    char *manifest = pkg_manifest_format(&r->manifest);

    if(!manifest) return false;

    size_t size = strlen(manifest) + 128 + (size_t)r->directory_count * (PKG_PATH_MAX + 2);
    char  *text = malloc(size);

    if(!text)
    {
        free(manifest);
        return false;
    }

    size_t at =
        (size_t)snprintf(text, size, "%s\r\n[Installed]\r\nKind=%s\r\nStatus=%s\r\n", manifest,
                         r->kind == PKG_KIND_FREEDOS ? "FreeDOS" : "DOS64", r->complete ? "Installed" : "Incomplete");

    if(r->directory_count)
    {
        at += (size_t)snprintf(text + at, size - at, "\r\n[Directories]\r\n");

        for(uint32_t i = 0; i < r->directory_count; i++)
            at += (size_t)snprintf(text + at, size - at, "%s\r\n", r->directories[i]);
    }

    char path[PKG_PATH_MAX];

    record_path(r->manifest.name, "INI", path);

    bool ok = write_text(t, path, text);

    free(text);
    free(manifest);
    return ok;
}

// ----- Installing

/** The manifest of the package in @p zip: a DOS64 package's own, or made from a FreeDOS package's LSM and files. */
static pkg_status package_manifest(const pkg_zip *zip, pkg_kind kind, const char *name, const pkg_options *options,
                                   pkg_manifest *m, char **lsm_text)
{
    pkg_zip_status status;

    pkg_manifest_init(m);
    *lsm_text = NULL;

    if(kind == PKG_KIND_DOS64)
    {
        const pkg_zip_entry *e    = pkg_zip_find(zip, PKG_MANIFEST_FILE);
        char                *text = e ? pkg_zip_extract_text(zip, e, 16u << 20, &status) : NULL;

        if(!text) return PKG_NOT_A_PACKAGE;

        bool ok = pkg_manifest_parse(text, m, NULL, 0);

        free(text);

        if(!ok) return PKG_CORRUPT;

        // Every file the manifest names is in the archive.
        for(uint32_t i = 0; i < m->file_count; i++)
            if(!pkg_zip_find(zip, m->files[i].path)) return PKG_CORRUPT;

        return PKG_OK;
    }

    char                 path[PKG_PATH_MAX];
    const pkg_zip_entry *e = NULL;
    pkg_lsm              lsm;

    snprintf(path, sizeof(path), "APPINFO\\%s.LSM", name);
    e = pkg_zip_find(zip, path);

    if(!e || !(*lsm_text = pkg_zip_extract_text(zip, e, 1u << 20, &status)) || !pkg_lsm_parse(*lsm_text, &lsm))
        return PKG_NOT_A_PACKAGE;

    snprintf(m->name, sizeof(m->name), "%s", name);
    snprintf(m->version, sizeof(m->version), "%s", lsm.version);
    snprintf(m->title, sizeof(m->title), "%s", lsm.title);
    snprintf(m->description, sizeof(m->description), "%s", lsm.description);
    snprintf(m->licenses, sizeof(m->licenses), "%s", lsm.copying);
    snprintf(m->group, sizeof(m->group), "FreeDOS");

    // Its files go in \FREEDOS, their SHA-256 known once written.
    static const uint8_t unknown[32];

    for(uint32_t i = 0; i < zip->count; i++)
    {
        const pkg_zip_entry *f = &zip->entries[i];

        bool source = !pkg_name_compare(f->name, "SOURCE") || !strncmp(f->name, "SOURCE\\", 7) ||
                      !strncmp(f->name, "source\\", 7) || !strncmp(f->name, "Source\\", 7);

        if(f->directory || (source && !options->sources)) continue;

        snprintf(path, sizeof(path), "%s\\%s", PKG_FREEDOS_ROOT, f->name);

        if(!pkg_manifest_add_file(m, path, f->size, unknown, false)) return PKG_NO_MEMORY;
    }

    return PKG_OK;
}

/** The archive's entry of a manifest's file: the same path, or for FreeDOS the path in \FREEDOS. */
static const pkg_zip_entry *entry_of(const pkg_zip *zip, pkg_kind kind, const char *path)
{ return pkg_zip_find(zip, kind == PKG_KIND_FREEDOS ? path + strlen(PKG_FREEDOS_ROOT) + 1 : path); }

typedef struct
{
    const pkg_target  *target;
    void              *file;
    void              *hash;
    const pkg_options *options;
    const char        *path;
    uint64_t          *done, total;
    bool               stopped, failed;
} writing;

static bool sink(void *context, const void *data, size_t size)
{
    writing *w = context;

    pkg_sha256_add(w->hash, data, size);

    if(!w->target->write(w->file, data, size))
    {
        w->failed = true;
        return false;
    }

    *w->done += size;

    if(w->options->progress && !w->options->progress(w->options->context, w->path, *w->done, w->total))
    {
        w->stopped = true;
        return false;
    }

    return true;
}

/** Writes one file of the package to @p to, checking or learning its SHA-256. */
static pkg_status write_file(const pkg_target *t, const pkg_zip *zip, const pkg_zip_entry *e, const char *to,
                             pkg_file *file, bool learn, const pkg_options *options, uint64_t *done, uint64_t total,
                             pkg_paths *made, pkg_report *report)
{
    if(!make_directories(t, to, made)) return fail(report, to, PKG_IO_ERROR);

    // A read-only file there is replaced.
    bool directory;

    if(t->exists(t->context, to, &directory) && !directory) t->remove(t->context, to);

    writing w = {t, t->create(t->context, to), pkg_sha256_start(), options, to, done, total, false, false};

    if(!w.file || !w.hash)
    {
        if(w.file) t->finish(w.file);

        if(w.hash) pkg_sha256_finish(w.hash, file->sha256);

        return fail(report, to, w.file ? PKG_NO_MEMORY : PKG_IO_ERROR);
    }

    pkg_zip_status status = pkg_zip_extract(zip, e, sink, &w);
    bool           kept   = t->finish(w.file);
    uint8_t        digest[32];

    pkg_sha256_finish(w.hash, digest);

    if(w.stopped) return PKG_STOPPED;

    if(w.failed || !kept) return fail(report, to, PKG_IO_ERROR);

    if(status != PKG_ZIP_OK) return fail(report, file->path, status == PKG_ZIP_NO_MEMORY ? PKG_NO_MEMORY : PKG_CORRUPT);

    if(learn)
        memcpy(file->sha256, digest, 32);
    else if(memcmp(digest, file->sha256, 32))
        return fail(report, file->path, PKG_CORRUPT);

    return PKG_OK;
}

/** Puts @p record in @p db, in place of the package's record when there is one. */
static bool db_put(pkg_db *db, pkg_record *record)
{
    for(uint32_t i = 0; i < db->count; i++)
        if(!pkg_name_compare(db->records[i].manifest.name, record->manifest.name))
        {
            record_free(&db->records[i]);
            db->records[i] = *record;
            return true;
        }

    pkg_record *bigger = realloc(db->records, (db->count + 1) * sizeof(pkg_record));

    if(!bigger) return false;

    db->records              = bigger;
    db->records[db->count++] = *record;
    return true;
}

/** The files in the way: another package's, or of no package and not as the package has them. */
static bool find_conflicts(const pkg_target *t, const pkg_db *db, const pkg_record *old, const pkg_manifest *m,
                           pkg_kind kind, bool force, pkg_report *report)
{
    for(uint32_t i = 0; i < m->file_count; i++)
    {
        const pkg_file   *f     = &m->files[i];
        const pkg_record *owner = pkg_db_owner(db, f->path);
        bool              directory;

        if(owner && owner != old)
        {
            if(!paths_add(&report->conflicts, f->path)) return false;

            continue;
        }

        if(owner || force || !t->exists(t->context, f->path, &directory)) continue;

        // A file of no package as the package has it is taken; FreeDOS's hashes are not known before.
        if(directory || kind == PKG_KIND_FREEDOS || !unchanged(t, f))
            if(!paths_add(&report->conflicts, f->path)) return false;
    }

    return true;
}

// ----- MAXVIEW's program groups (D470)

/** Merges a package's group shortcuts into MAXVIEW.INI on the target: into the file when @p remove is
 *  false, out of it when it is true. A package without shortcuts changes nothing, and removing from a
 *  file that is not there is nothing to do. The file is rewritten only when the merge changes it. */
static pkg_status merge_groups(const pkg_target *t, const pkg_manifest *manifest, bool remove,
                               pkg_report *report)
{
    if(!manifest->shortcut_count) return PKG_OK;

    /* No MAXVIEW's directory, no settings file to merge into: a system without MAXVIEW installed. */
    char    dir[PKG_PATH_MAX];
    bool    directory;
    snprintf(dir, sizeof(dir), "%s", PKG_MAXVIEW_INI);

    char *slash = strrchr(dir, '\\');

    if(slash) *slash = '\0';

    if(!t->exists(t->context, dir, &directory) || !directory) return PKG_OK;

    bool exists = t->exists(t->context, PKG_MAXVIEW_INI, &directory) && !directory;

    if(remove && !exists) return PKG_OK;

    /* MAXVIEW reads and writes its settings in 64 KiB buffers; twice that holds any file it wrote plus
     * what a package adds. Static, as the guest's stack is small. */
    static char text[128 * 1024];

    size_t length = 0;

    if(exists)
    {
        void *f = t->open(t->context, PKG_MAXVIEW_INI);

        if(!f) return fail(report, PKG_MAXVIEW_INI, PKG_IO_ERROR);

        for(;;)
        {
            size_t done = 0;

            if(length == sizeof(text))
            {
                t->close(f);
                return fail(report, PKG_MAXVIEW_INI, PKG_NO_MEMORY);
            }

            if(!t->read(f, text + length, sizeof(text) - length, &done))
            {
                t->close(f);
                return fail(report, PKG_MAXVIEW_INI, PKG_IO_ERROR);
            }

            length += done;

            if(!done) break;
        }

        t->close(f);
    }

    size_t merged = 0;

    if(!pkg_groups_merge(text, length, manifest, remove, text, sizeof(text), &merged))
        return fail(report, PKG_MAXVIEW_INI, PKG_NO_MEMORY);

    /* The merge only ever inserts or deletes whole lines, so an equal length means an equal file. */
    if(merged == length) return PKG_OK;

    /* A remove that emptied the file takes the file away; an install never empties one. */
    if(merged == 0)
    {
        t->remove(t->context, PKG_MAXVIEW_INI);
        return PKG_OK;
    }

    void *f = t->create(t->context, PKG_MAXVIEW_INI);

    if(!f) return fail(report, PKG_MAXVIEW_INI, PKG_IO_ERROR);

    if(!t->write(f, text, merged) || !t->finish(f)) return fail(report, PKG_MAXVIEW_INI, PKG_IO_ERROR);

    return PKG_OK;
}

pkg_status pkg_install(const pkg_target *t, pkg_db *db, const pkg_zip *zip, pkg_kind kind, const char *name,
                       const pkg_options *options, pkg_report *report)
{
    pkg_record  record;
    char       *lsm = NULL;
    pkg_status  status;
    pkg_options none = {0};

    if(!options) options = &none;

    memset(report, 0, sizeof(*report));
    memset(&record, 0, sizeof(record));
    record.kind = kind;

    if((status = package_manifest(zip, kind, name, options, &record.manifest, &lsm)) != PKG_OK)
    {
        pkg_manifest_free(&record.manifest);
        free(lsm);
        return status;
    }

    const pkg_record *old = pkg_db_find(db, record.manifest.name);

    if(!find_conflicts(t, db, old, &record.manifest, kind, options->force, report))
        status = PKG_NO_MEMORY;
    else if(report->conflicts.count)
        status = PKG_CONFLICT;

    // The directories the old version made stay its, and the new one's.
    pkg_paths made = {0};

    for(uint32_t i = 0; status == PKG_OK && old && i < old->directory_count; i++)
        if(!paths_add(&made, old->directories[i])) status = PKG_NO_MEMORY;

    // The record first, as incomplete, so that what follows can always be undone.
    if(status == PKG_OK)
    {
        record.directories     = made.paths;
        record.directory_count = made.count;

        if(!write_record(t, &record)) status = fail(report, PKG_RECORDS, PKG_IO_ERROR);
    }

    uint64_t total = 0, done = 0;

    for(uint32_t i = 0; i < record.manifest.file_count; i++) total += record.manifest.files[i].size;

    for(uint32_t i = 0; status == PKG_OK && i < record.manifest.file_count; i++)
    {
        pkg_file            *f = &record.manifest.files[i];
        const pkg_zip_entry *e = entry_of(zip, kind, f->path);
        char                 to[PKG_PATH_MAX + 8];

        snprintf(to, sizeof(to), "%s", f->path);

        // A configuration file the user changed stays; the new version goes beside it.
        const pkg_file *was = old ? pkg_manifest_find_file(&old->manifest, f->path) : NULL;
        uint8_t         digest[32];

        if(f->config && was && hash_file(t, f->path, digest) && memcmp(digest, was->sha256, 32) &&
           memcmp(digest, f->sha256, 32))
        {
            snprintf(to, sizeof(to), "%s.NEW", f->path);

            if(!paths_add(&report->renewed, f->path)) status = PKG_NO_MEMORY;
        }

        if(options->progress && !options->progress(options->context, f->path, done, total)) status = PKG_STOPPED;

        if(status == PKG_OK)
            status = write_file(t, zip, e, to, f, kind == PKG_KIND_FREEDOS, options, &done, total, &made, report);

        record.directories     = made.paths;
        record.directory_count = made.count;
    }

    // The old version's files the new one has not: gone when unchanged.
    for(uint32_t i = 0; status == PKG_OK && old && i < old->manifest.file_count; i++)
    {
        const pkg_file *f = &old->manifest.files[i];
        bool            directory;

        if(pkg_manifest_find_file(&record.manifest, f->path) || !t->exists(t->context, f->path, &directory)) continue;

        if(unchanged(t, f))
            t->remove(t->context, f->path);
        else if(!paths_add(&report->kept, f->path))
            status = PKG_NO_MEMORY;
    }

    // The old version's group shortcuts the new one does not have, out; the new one's in (D470). The
    // shortcuts both have are left where they are, so an upgrade does not move or renumber groups.
    if(status == PKG_OK && old && old->manifest.shortcut_count)
    {
        pkg_manifest gone;
        pkg_manifest_init(&gone);

        gone.shortcuts = malloc(old->manifest.shortcut_count * sizeof(pkg_group_shortcut));

        if(!gone.shortcuts)
            status = PKG_NO_MEMORY;
        else
        {
            for(uint32_t i = 0; i < old->manifest.shortcut_count; i++)
            {
                const pkg_group_shortcut *s    = &old->manifest.shortcuts[i];
                bool                      kept = false;

                for(uint32_t k = 0; k < record.manifest.shortcut_count; k++)
                {
                    const pkg_group_shortcut *n = &record.manifest.shortcuts[k];

                    if(!pkg_name_compare(s->group, n->group) && !pkg_name_compare(s->command, n->command))
                    {
                        kept = true;
                        break;
                    }
                }

                if(!kept) gone.shortcuts[gone.shortcut_count++] = *s;
            }

            status = merge_groups(t, &gone, true, report);

            free(gone.shortcuts);
        }
    }

    if(status == PKG_OK) status = merge_groups(t, &record.manifest, false, report);

    if(status == PKG_OK)
    {
        record.complete = true;

        char path[PKG_PATH_MAX];

        record_path(record.manifest.name, "LSM", path);

        if(!write_record(t, &record) || (lsm && !write_text(t, path, lsm)))
            status = fail(report, PKG_RECORDS, PKG_IO_ERROR);
    }
    else if(status != PKG_CONFLICT && status != PKG_NO_MEMORY)
        write_record(t, &record);  // What was written, as incomplete, for removing.

    free(lsm);

    // The records in memory follow those on the drive.
    if(status == PKG_CONFLICT || (status == PKG_NO_MEMORY && !record.directories))
    {
        record.directories = NULL;
        record_free(&record);
        paths_free(&made);
        return status;
    }

    if(!db_put(db, &record))
    {
        record_free(&record);
        return PKG_NO_MEMORY;
    }

    return status;
}

// ----- Removing and verifying

static int deepest_first(const void *a, const void *b)
{
    size_t x = strlen((const char *)a), y = strlen((const char *)b);

    return x < y ? 1 : x > y ? -1 : 0;
}

pkg_status pkg_remove(const pkg_target *t, pkg_db *db, const char *name, const pkg_options *options, pkg_report *report)
{
    memset(report, 0, sizeof(*report));

    if(!pkg_name_compare(name, PKG_SYSTEM)) return PKG_PROTECTED;

    uint32_t index = 0;

    while(index < db->count && pkg_name_compare(db->records[index].manifest.name, name)) index++;

    if(index == db->count) return PKG_NOT_INSTALLED;

    pkg_record *r     = &db->records[index];
    uint64_t    total = r->manifest.file_count, done = 0;

    for(uint32_t i = 0; i < r->manifest.file_count; i++, done++)
    {
        const pkg_file *f = &r->manifest.files[i];
        bool            directory;

        if(options && options->progress && !options->progress(options->context, f->path, done, total))
            return PKG_STOPPED;

        if(!t->exists(t->context, f->path, &directory) || directory) continue;

        // An incomplete install's files were written by it, whatever they hold; the others go when unchanged.
        if(!r->complete || unchanged(t, f))
        {
            if(!t->remove(t->context, f->path)) return fail(report, f->path, PKG_IO_ERROR);
        }
        else if(!paths_add(&report->kept, f->path))
            return PKG_NO_MEMORY;
    }

    // The directories it made, and those its files were in, when nothing else is left in them, the deepest first: a
    // package that took files there were already leaves no empty directories either.
    pkg_paths directories = {0};

    for(uint32_t i = 0; i < r->directory_count; i++)
        if(!paths_add(&directories, r->directories[i])) return PKG_NO_MEMORY;

    for(uint32_t i = 0; i < r->manifest.file_count; i++)
    {
        char directory[PKG_PATH_MAX];

        snprintf(directory, sizeof(directory), "%s", r->manifest.files[i].path);

        for(char *slash = strrchr(directory, '\\'); slash; slash = strrchr(directory, '\\'))
        {
            *slash = '\0';

            if(!paths_has(&directories, directory) && !paths_add(&directories, directory))
            {
                paths_free(&directories);
                return PKG_NO_MEMORY;
            }
        }
    }

    qsort(directories.paths, directories.count, PKG_PATH_MAX, deepest_first);

    for(uint32_t i = 0; i < directories.count; i++)
        if(pkg_name_compare(directories.paths[i], PKG_RECORDS) && pkg_name_compare(directories.paths[i], "DOS64"))
            t->remove_directory(t->context, directories.paths[i]);

    paths_free(&directories);

    /* The group shortcuts it added, out of MAXVIEW.INI (D470). */
    pkg_status groups_status = merge_groups(t, &r->manifest, true, report);

    if(groups_status != PKG_OK) return groups_status;

    char path[PKG_PATH_MAX];
    bool directory;

    record_path(r->manifest.name, "LSM", path);

    if(t->exists(t->context, path, &directory)) t->remove(t->context, path);

    record_path(r->manifest.name, "INI", path);

    if(!t->remove(t->context, path)) return fail(report, path, PKG_IO_ERROR);

    record_free(r);
    db->records[index] = db->records[--db->count];
    return PKG_OK;
}

pkg_status pkg_verify_files(const pkg_target *t, const pkg_record *record, pkg_report *report)
{
    memset(report, 0, sizeof(*report));

    for(uint32_t i = 0; i < record->manifest.file_count; i++)
        if(!unchanged(t, &record->manifest.files[i]) && !paths_add(&report->damaged, record->manifest.files[i].path))
            return PKG_NO_MEMORY;

    return PKG_OK;
}