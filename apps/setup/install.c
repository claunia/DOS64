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
 * @brief SETUP's installation: the repository's packages, the room they take, formatting, and installing them on a
 * volume.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fs/format.h>
#include <pkg/install.h>
#include <pkg/resolve.h>
#include <pkg/zip.h>

#include "install.h"

/// The piece of a file read and written at once.
#define PIECE (1024u * 1024u)

static uint64_t round_up(uint64_t value, uint64_t unit) { return (value + unit - 1) / unit * unit; }

/** The bytes of a directory entry for @p name, with its long name's entries: FAT's 13 characters or exFAT's 15. */
static uint64_t entry_bytes(const char *name) { return 32 * (2 + (strlen(name) + 12) / 13); }

// ----- Reading the repository

/** The whole of the source's file @p path, from malloc and ended by a NUL, its size in @p size; NULL when none. */
static char *read_whole(const install_source *source, const char *path, size_t *size)
{
    install_item item;

    if(!source->stat(source->context, path, &item) || item.directory || item.size > (64u << 20)) return NULL;

    void *file = source->open(source->context, path);
    char *data = file ? malloc((size_t)item.size + 1) : NULL;
    bool  ok   = data != NULL;

    for(size_t at = 0, done = 0; ok && at < item.size; at += done)
        ok = source->read(file, data + at, (size_t)item.size - at, &done) && done;

    if(file) source->close(file);

    if(!ok)
    {
        free(data);
        return NULL;
    }

    data[item.size] = '\0';

    if(size) *size = (size_t)item.size;

    return data;
}

typedef struct
{
    const install_source *source;
    const uint8_t        *digest;
    const char           *signature;
    bool                  ok;
} key_search;

static bool try_key(void *argument, const install_item *item)
{
    key_search *k      = argument;
    size_t      length = strlen(item->name);
    char        path[FS_PATH_MAX];

    if(item->directory || length < 5 || pkg_name_compare(item->name + length - 4, ".PEM")) return true;

    snprintf(path, sizeof(path), "%s\\%s", INSTALL_KEYS, item->name);

    size_t size;
    char  *key = read_whole(k->source, path, &size);

    k->ok = key && pkg_verify_digest(k->digest, k->signature, (const uint8_t *)key, size);
    free(key);
    return !k->ok;
}

/** Whether a key of the source's \DOS64\PKGKEYS verifies @p signature of the data whose SHA-256 is @p digest. */
static bool trusted(const install_source *source, const uint8_t digest[32], const char *signature)
{
    key_search k = {source, digest, signature, false};

    source->list(source->context, INSTALL_KEYS, try_key, &k);
    return k.ok;
}

typedef struct
{
    const install_source *source;
    void                 *file;
} package_file;

static bool read_package(void *context, uint64_t offset, void *buffer, size_t size)
{
    package_file *p = context;

    return p->source->read_at(p->file, offset, buffer, size);
}

/** A directory of a package's files, and the bytes its entries take. */
typedef struct
{
    char     path[PKG_PATH_MAX];
    uint64_t entries;
} directory_room;

/** The index of directory @p path in @p dirs, added when new with its entry in its parent's; -1 without memory. */
static long directory_of(directory_room **dirs, size_t *count, const char *path, size_t length)
{
    for(size_t i = *count; i-- > 0;)
        if(strlen((*dirs)[i].path) == length && !strncmp((*dirs)[i].path, path, length)) return (long)i;

    directory_room *bigger = realloc(*dirs, (*count + 1) * sizeof(directory_room));

    if(!bigger) return -1;

    *dirs = bigger;
    snprintf(bigger[*count].path, sizeof(bigger[*count].path), "%.*s", (int)length, path);
    bigger[*count].entries = 64;  // "." and "..".

    // Its own entry, in its parent, which is the root (already there) for a directory at the top.
    const char *slash = NULL;

    for(size_t i = 0; i < length; i++)
        if(path[i] == '\\') slash = path + i;

    long at = (long)(*count)++;

    if(slash)
    {
        long parent = directory_of(dirs, count, path, (size_t)(slash - path));

        if(parent < 0) return -1;

        (*dirs)[parent].entries += entry_bytes(slash + 1);
    }

    return at;
}

/** Counts what @p c's manifest says it takes: its files, its directories, and its record. */
static bool measure(install_component *c, size_t record_bytes)
{
    directory_room *dirs  = NULL;
    size_t          count = 0;

    c->files = c->directories = c->bytes = 0;
    memset(c->needed, 0, sizeof(c->needed));

    for(uint32_t f = 0; f < c->manifest.file_count; f++)
    {
        const pkg_file *file  = &c->manifest.files[f];
        const char     *slash = strrchr(file->path, '\\');

        c->files++;
        c->bytes += file->size;

        for(int i = 0; i < INSTALL_CLUSTER_SIZES; i++) c->needed[i] += round_up(file->size, 512ull << i);

        if(!slash) continue;

        long d = directory_of(&dirs, &count, file->path, (size_t)(slash - file->path));

        if(d < 0)
        {
            free(dirs);
            return false;
        }

        dirs[d].entries += entry_bytes(slash + 1);
    }

    // A directory takes a cluster at least, and as many as its entries fill.
    c->directories = count;

    for(size_t d = 0; d < count; d++)
        for(int i = 0; i < INSTALL_CLUSTER_SIZES; i++) c->needed[i] += round_up(dirs[d].entries, 512ull << i);

    // Its record in \DOS64\PACKAGES, about its manifest's size.
    c->bytes += record_bytes;

    for(int i = 0; i < INSTALL_CLUSTER_SIZES; i++) c->needed[i] += round_up(record_bytes, 512ull << i);

    free(dirs);
    return true;
}

/** Reads the manifest of @p c's package, PACKAGE.INI in its archive, and measures it. */
static install_status read_component(const install_source *source, install_component *c)
{
    char path[FS_PATH_MAX];

    snprintf(path, sizeof(path), "%s\\%s", INSTALL_REPOSITORY, c->entry->file);

    package_file p = {source, source->open(source->context, path)};

    if(!p.file) return INSTALL_READ_ERROR;

    pkg_zip        zip;
    pkg_zip_status zs   = pkg_zip_open(&zip, read_package, &p, c->entry->size);
    char          *text = NULL;

    if(zs == PKG_ZIP_OK)
    {
        const pkg_zip_entry *e = pkg_zip_find(&zip, PKG_MANIFEST_FILE);

        text = e ? pkg_zip_extract_text(&zip, e, 16u << 20, &zs) : NULL;
        pkg_zip_close(&zip);
    }

    source->close(p.file);

    install_status status = INSTALL_DAMAGED;

    if(text && pkg_manifest_parse(text, &c->manifest, NULL, 0))
        status = measure(c, strlen(text)) ? INSTALL_OK : INSTALL_NO_MEMORY;

    free(text);
    return status;
}

/** The end of @p text's line from @p at, without the comment after a ";". */
static const char *line_end(const char *at)
{
    while(*at && *at != '\n' && *at != '\r' && *at != ';') at++;

    return at;
}

/** Whether @p length bytes at @p text, blanks around them aside, are @p word, without regard to case. */
static bool is_word(const char *text, size_t length, const char *word)
{
    while(length && (*text == ' ' || *text == '\t')) text++, length--;

    while(length && (text[length - 1] == ' ' || text[length - 1] == '\t')) length--;

    char copy[PKG_NAME_MAX];

    if(length >= sizeof(copy)) return false;

    memcpy(copy, text, length);
    copy[length] = '\0';
    return !pkg_name_compare(copy, word);
}

void install_choices(install_set *set, const char *text)
{
    bool packages = false;

    for(const char *at = text; *at;)
    {
        while(*at == ' ' || *at == '\t') at++;

        const char *end    = line_end(at);
        const char *equals = memchr(at, '=', (size_t)(end - at));

        if(*at == '[')
        {
            const char *close = memchr(at, ']', (size_t)(end - at));

            packages = close && is_word(at + 1, (size_t)(close - at - 1), "Packages");
        }
        else if(packages && equals)
            for(int i = 0; i < set->count; i++)
            {
                install_component *c = &set->components[i];

                if(!is_word(at, (size_t)(equals - at), c->entry->name)) continue;

                const char *value  = equals + 1;
                size_t      length = (size_t)(end - value);
                bool        system = !pkg_name_compare(c->entry->name, PKG_SYSTEM);

                if(is_word(value, length, "Required"))
                    c->required = c->proposed = true;
                else if(is_word(value, length, "Chosen") && !system)
                    c->required = false, c->proposed = true;
                else if(is_word(value, length, "Offered") && !system)
                    c->required = c->proposed = false;
            }

        at = end;

        while(*at && *at != '\n') at++;

        if(*at) at++;
    }

    for(int i = 0; i < set->count; i++) set->components[i].chosen = set->components[i].proposed;
}

/**
 * Reads SETUP.INI into @p set's components, when the repository has one: signed by a key of the source's when the
 * index is, as a signed repository's choices are trusted only so.
 */
static install_status read_choices(const install_source *source, install_set *set, char *failed, size_t failed_size)
{
    char   path[FS_PATH_MAX], signed_by[FS_PATH_MAX];
    size_t size;

    snprintf(path, sizeof(path), "%s\\%s", INSTALL_REPOSITORY, INSTALL_CHOICES);

    char *text = read_whole(source, path, &size);

    if(!text)
    {
        install_choices(set, "");
        return INSTALL_OK;
    }

    if(set->verified)
    {
        snprintf(signed_by, sizeof(signed_by), "%s%s", path, PKG_SIGNATURE_EXTENSION);

        char   *signature = read_whole(source, signed_by, NULL);
        uint8_t digest[32];

        pkg_sha256(text, size, digest);

        bool ok = signature && trusted(source, digest, signature);

        free(signature);

        if(!ok)
        {
            free(text);
            snprintf(failed, failed_size, "%s", signed_by);
            return INSTALL_UNTRUSTED;
        }
    }

    install_choices(set, text);
    free(text);
    return INSTALL_OK;
}

install_status install_read(const install_source *source, install_set *set, char *failed, size_t failed_size)
{
    char   path[FS_PATH_MAX];
    size_t size;

    memset(set, 0, sizeof(*set));
    pkg_index_init(&set->index);

    if(failed_size) failed[0] = '\0';

    snprintf(path, sizeof(path), "%s\\%s", INSTALL_REPOSITORY, PKG_INDEX_FILE);

    char *text = read_whole(source, path, &size);

    if(!text) return INSTALL_NO_REPOSITORY;

    // A signature there must verify with a key of the source's; a repository without one is the source's own.
    snprintf(path, sizeof(path), "%s\\%s", INSTALL_REPOSITORY, PKG_SIGNATURE_FILE);

    char   *signature = read_whole(source, path, NULL);
    uint8_t digest[32];

    pkg_sha256(text, size, digest);
    set->verified = signature && trusted(source, digest, signature);

    bool untrusted = signature && !set->verified;
    bool parsed    = !untrusted && pkg_index_parse(text, &set->index, NULL, 0);

    free(signature);
    free(text);

    if(untrusted)
    {
        snprintf(failed, failed_size, "%s\\%s", INSTALL_REPOSITORY, PKG_SIGNATURE_FILE);
        return INSTALL_UNTRUSTED;
    }

    if(!parsed) return INSTALL_NO_REPOSITORY;

    // DOS64's own packages: FreeDOS's are PKG's to install, once DOS64 is.
    for(uint32_t i = 0; i < set->index.count && set->count < INSTALL_MAX_COMPONENTS; i++)
    {
        const pkg_index_entry *e = &set->index.entries[i];

        if(e->kind != PKG_KIND_DOS64) continue;

        install_component *was = install_find(set, e->name);

        // The newest version of a package the index lists twice.
        if(was && pkg_version_compare(e->version, was->entry->version) <= 0) continue;

        install_component *c = was ? was : &set->components[set->count++];

        c->entry    = e;
        c->required = !pkg_name_compare(e->name, PKG_SYSTEM);
        c->proposed = c->required;
    }

    install_component *system = install_find(set, PKG_SYSTEM);

    if(!system) return INSTALL_NO_REPOSITORY;

    install_status choices = read_choices(source, set, failed, failed_size);

    if(choices != INSTALL_OK) return choices;

    // DOS64 itself first, as SETUP lists it, then the others as the index has them.
    install_component first = *system;

    memmove(&set->components[1], &set->components[0], (size_t)(system - set->components) * sizeof(install_component));
    set->components[0] = first;

    for(int i = 0; i < set->count; i++)
    {
        install_component *c = &set->components[i];

        pkg_manifest_init(&c->manifest);

        install_status status = read_component(source, c);

        if(status != INSTALL_OK)
        {
            snprintf(failed, failed_size, "%s\\%s", INSTALL_REPOSITORY, c->entry->file);
            return status;
        }
    }

    install_close(set);
    return INSTALL_OK;
}

void install_set_free(install_set *set)
{
    for(int i = 0; i < set->count; i++) pkg_manifest_free(&set->components[i].manifest);

    pkg_index_free(&set->index);
    set->count = 0;
}

install_component *install_find(install_set *set, const char *name)
{
    for(int i = 0; i < set->count; i++)
        if(!pkg_name_compare(set->components[i].entry->name, name)) return &set->components[i];

    return NULL;
}

void install_close(install_set *set)
{
    for(bool more = true; more;)
    {
        more = false;

        for(int i = 0; i < set->count; i++)
        {
            install_component *c = &set->components[i];

            if(c->required && !c->chosen) c->chosen = more = true;

            for(uint32_t d = 0; c->chosen && d < c->entry->depend_count; d++)
            {
                install_component *needed = install_find(set, c->entry->depends[d].name);

                if(needed && !needed->chosen) needed->chosen = more = true;
            }
        }
    }
}

void install_choose(install_set *set, install_component *component, bool chosen)
{
    component->chosen = chosen;

    // What needs a package left out goes with it, or install_close() would choose it again.
    for(bool more = !chosen; more;)
    {
        more = false;

        for(int i = 0; i < set->count; i++)
        {
            install_component *c = &set->components[i];

            for(uint32_t d = 0; c->chosen && !c->required && d < c->entry->depend_count; d++)
            {
                const install_component *needed = install_find(set, c->entry->depends[d].name);

                if(needed && !needed->chosen && !needed->required) c->chosen = false, more = true;
            }
        }
    }

    install_close(set);
}

// ----- The room

static int cluster_index(uint32_t cluster_size)
{
    int i = 0;

    while(i + 1 < INSTALL_CLUSTER_SIZES && (512u << i) < cluster_size) i++;

    return i;
}

uint64_t install_needed(const install_set *set, uint32_t cluster_size)
{
    uint64_t total = 0;
    int      i     = cluster_index(cluster_size);

    for(int c = 0; c < set->count; c++)
        if(set->components[c].chosen) total += set->components[c].needed[i];

    return total;
}

uint64_t install_bytes(const install_set *set)
{
    uint64_t total = 0;

    for(int c = 0; c < set->count; c++)
        if(set->components[c].chosen) total += set->components[c].bytes;

    return total;
}

uint64_t install_present(const install_set *set, const install_source *target, uint32_t cluster_size)
{
    uint64_t total = 0;

    for(int c = 0; c < set->count; c++)
    {
        const install_component *component = &set->components[c];

        for(uint32_t f = 0; component->chosen && f < component->manifest.file_count; f++)
        {
            install_item item;

            if(target->stat(target->context, component->manifest.files[f].path, &item) && !item.directory)
                total += round_up(item.size, cluster_size);
        }
    }

    return total;
}

uint32_t install_cluster_size(layout_fs fs, uint32_t sector_size, uint64_t sectors)
{
    uint64_t bytes = sectors * sector_size;
    uint32_t size;

    // lib/fs's tables, for FAT the ones Microsoft gives.
    if(fs == LAYOUT_EXFAT)
        size = bytes <= (256ull << 20) ? 4096 : bytes <= (32ull << 30) ? 32768 : 131072;
    else if(fs == LAYOUT_FAT16)
        size = bytes <= (16ull << 20)    ? 1024
               : bytes <= (128ull << 20) ? 2048
               : bytes <= (256ull << 20) ? 4096
               : bytes <= (512ull << 20) ? 8192
               : bytes <= (1ull << 30)   ? 16384
                                         : 32768;
    else
        size = bytes <= (260ull << 20)  ? 512
               : bytes <= (8ull << 30)  ? 4096
               : bytes <= (16ull << 30) ? 8192
               : bytes <= (32ull << 30) ? 16384
                                        : 32768;

    return size < sector_size ? sector_size : size;
}

fs_status install_format(const fs_device *device, layout_fs fs, const char *label, uint64_t hidden)
{
    if(fs == LAYOUT_EXFAT)
    {
        fs_exfat_format_options options = {.label = label, .hidden = hidden};

        return fs_exfat_format(device, &options);
    }

    fs_fat_format_options options = {
        .type = fs == LAYOUT_FAT16 ? 16 : 32, .label = label, .hidden = hidden, .media = 0xF8, .drive = 0x80};

    return fs_fat_format(device, &options);
}

// ----- Copying

static install_status from_fs(fs_status status)
{ return status == FS_NO_SPACE ? INSTALL_FULL : status == FS_NO_MEMORY ? INSTALL_NO_MEMORY : INSTALL_WRITE_ERROR; }

static install_status fail(install_job *job, const char *path, install_status status)
{
    snprintf(job->failed, sizeof(job->failed), "%s", path);
    return status;
}

/** Finds or makes the directory @p name in @p directory, which becomes it. */
static fs_status enter(fs_volume *volume, fs_entry *directory, const char *name)
{
    fs_entry  found;
    fs_status status = fs_lookup(volume, directory, name, &found);

    if(status == FS_OK)
    {
        if(!(found.attributes & FS_ATTR_DIRECTORY)) return FS_EXISTS;

        *directory = found;
        return FS_OK;
    }

    status = volume->driver->create(volume, directory, name, FS_ATTR_DIRECTORY, &found);

    if(status == FS_OK) *directory = found;

    return status;
}

/** The directory holding @p path, made as needed, in @p directory; the file's name in @p name. */
static fs_status parent_of(fs_volume *volume, const char *path, fs_entry *directory, const char **name)
{
    char      part[FS_NAME_MAX];
    fs_status status = volume->driver->root(volume, directory);

    for(const char *at = path, *slash; status == FS_OK && (slash = strchr(at, '\\')); at = slash + 1)
    {
        size_t length = (size_t)(slash - at);

        if(length >= sizeof(part)) return FS_NAME_INVALID;

        memcpy(part, at, length);
        part[length] = '\0';
        status       = enter(volume, directory, part);
    }

    *name = strrchr(path, '\\') ? strrchr(path, '\\') + 1 : path;
    return status;
}

/** Gives @p name in @p directory the attributes and times of @p item. */
static fs_status lookup_and_finish(fs_volume *volume, const fs_entry *directory, const char *name,
                                   const install_item *item)
{
    const fs_driver *d = volume->driver;
    fs_entry         entry;
    fs_status        status = fs_lookup(volume, directory, name, &entry);

    if(status == FS_OK && d->set_times)
        status = d->set_times(volume, &entry, &item->created, &item->modified, &item->accessed);

    if(status == FS_OK && d->set_attributes)
    {
        uint8_t kind = item->directory ? FS_ATTR_DIRECTORY : 0;

        status = d->set_attributes(volume, &entry,
                                   (uint8_t)((item->attributes & ~(FS_ATTR_DIRECTORY | FS_ATTR_VOLUME)) | kind));
    }

    return status;
}

static install_status copy_one(install_job *job, const char *from, const char *to, const install_item *item)
{
    fs_volume       *volume = job->volume;
    const fs_driver *d      = volume->driver;
    fs_entry         directory, file;
    const char      *name;
    fs_status        status = parent_of(volume, to, &directory, &name);

    if(status != FS_OK) return fail(job, to, from_fs(status));

    if(job->progress && !job->progress(job->context, to, job->done, job->total)) return INSTALL_STOPPED;

    // A file there already is written over; one read-only is not refused, as SYS does.
    status = fs_lookup(volume, &directory, name, &file);

    if(status == FS_OK && (file.attributes & FS_ATTR_DIRECTORY))
        status = FS_EXISTS;
    else if(status == FS_OK && (file.attributes & FS_ATTR_READ_ONLY) && d->set_attributes)
        status = d->set_attributes(volume, &file, FS_ATTR_ARCHIVE);
    else if(status == FS_NOT_FOUND)
        status = d->create(volume, &directory, name, FS_ATTR_ARCHIVE, &file);

    if(status != FS_OK) return fail(job, to, from_fs(status));

    void *in = job->source->open(job->source->context, from);

    if(!in) return fail(job, from, INSTALL_READ_ERROR);

    fs_file *out;
    uint8_t *buffer = malloc(PIECE);

    status = buffer ? d->file_open(volume, &file, &out) : FS_NO_MEMORY;

    if(status != FS_OK)
    {
        free(buffer);
        job->source->close(in);
        return fail(job, to, from_fs(status));
    }

    install_status result = INSTALL_OK;
    uint64_t       offset = 0;

    status = d->file_truncate(out, 0);

    while(status == FS_OK && result == INSTALL_OK)
    {
        size_t got, written;

        if(!job->source->read(in, buffer, PIECE, &got))
            result = fail(job, from, INSTALL_READ_ERROR);
        else if(!got)
            break;
        else if((status = d->file_write(out, offset, buffer, got, &written)) == FS_OK && written != got)
            status = FS_NO_SPACE;
        else if(status == FS_OK)
        {
            offset += got;
            job->done += got;

            if(job->progress && !job->progress(job->context, to, job->done, job->total)) result = INSTALL_STOPPED;
        }
    }

    d->file_close(out);
    job->source->close(in);
    free(buffer);

    if(result != INSTALL_OK) return result;

    if(status != FS_OK) return fail(job, to, from_fs(status));

    // Its attributes and times, as the source has them.
    if(lookup_and_finish(volume, &directory, name, item) != FS_OK) return fail(job, to, INSTALL_WRITE_ERROR);

    return INSTALL_OK;
}

// ----- Installing the packages

/** A file of the volume that lib/pkg reads or writes. */
typedef struct
{
    fs_volume *volume;
    fs_file   *file;
    uint64_t   offset;
    bool       failed;
} volume_file;

static fs_status volume_walk(fs_volume *volume, const char *path, fs_entry *entry)
{
    char full[FS_PATH_MAX + 2];

    snprintf(full, sizeof(full), "\\%s", path);
    return fs_walk(volume, full, entry);
}

static bool volume_exists(void *context, const char *path, bool *directory)
{
    fs_entry entry;

    if(volume_walk(context, path, &entry) != FS_OK) return false;

    *directory = entry.attributes & FS_ATTR_DIRECTORY;
    return true;
}

static bool volume_make_directory(void *context, const char *path)
{
    fs_entry    directory;
    const char *name;

    return parent_of(context, path, &directory, &name) == FS_OK && enter(context, &directory, name) == FS_OK;
}

static bool volume_remove(void *context, const char *path)
{
    fs_volume *volume = context;
    fs_entry   entry;

    if(volume_walk(volume, path, &entry) != FS_OK) return false;

    // Read-only or not.
    if((entry.attributes & FS_ATTR_READ_ONLY) && volume->driver->set_attributes)
    {
        volume->driver->set_attributes(volume, &entry, FS_ATTR_ARCHIVE);
        volume_walk(volume, path, &entry);
    }

    return volume->driver->remove(volume, &entry) == FS_OK;
}

static void *volume_create(void *context, const char *path)
{
    fs_volume       *volume = context;
    const fs_driver *d      = volume->driver;
    fs_entry         directory, entry;
    const char      *name;
    volume_file     *f = calloc(1, sizeof(*f));

    if(!f || parent_of(volume, path, &directory, &name) != FS_OK)
    {
        free(f);
        return NULL;
    }

    // A file there already is written over, read-only or not.
    fs_status status = fs_lookup(volume, &directory, name, &entry);

    if(status == FS_OK && (entry.attributes & FS_ATTR_DIRECTORY))
        status = FS_EXISTS;
    else if(status == FS_OK && (entry.attributes & FS_ATTR_READ_ONLY) && d->set_attributes)
        status = d->set_attributes(volume, &entry, FS_ATTR_ARCHIVE);
    else if(status == FS_NOT_FOUND)
        status = d->create(volume, &directory, name, FS_ATTR_ARCHIVE, &entry);

    if(status == FS_OK) status = d->file_open(volume, &entry, &f->file);

    if(status == FS_OK && (status = d->file_truncate(f->file, 0)) != FS_OK) d->file_close(f->file);

    if(status != FS_OK)
    {
        free(f);
        return NULL;
    }

    f->volume = volume;
    return f;
}

static bool volume_write(void *file, const void *data, size_t size)
{
    volume_file *f = file;
    size_t       written;

    if(f->volume->driver->file_write(f->file, f->offset, data, size, &written) != FS_OK || written != size)
        return !(f->failed = true);

    f->offset += size;
    return true;
}

static bool volume_finish(void *file)
{
    volume_file *f  = file;
    bool         ok = !f->failed;

    f->volume->driver->file_close(f->file);
    free(f);
    return ok;
}

static void *volume_open(void *context, const char *path)
{
    fs_volume   *volume = context;
    fs_entry     entry;
    volume_file *f = calloc(1, sizeof(*f));

    if(!f || volume_walk(volume, path, &entry) != FS_OK || (entry.attributes & FS_ATTR_DIRECTORY) ||
       volume->driver->file_open(volume, &entry, &f->file) != FS_OK)
    {
        free(f);
        return NULL;
    }

    f->volume = volume;
    return f;
}

static bool volume_read(void *file, void *buffer, size_t size, size_t *done)
{
    volume_file *f = file;

    if(f->volume->driver->file_read(f->file, f->offset, buffer, size, done) != FS_OK) return false;

    f->offset += *done;
    return true;
}

static void volume_close(void *file)
{
    volume_file *f = file;

    f->volume->driver->file_close(f->file);
    free(f);
}

static bool volume_list(void *context, const char *path, bool (*found)(void *, const char *), void *argument)
{
    fs_volume *volume = context;
    fs_entry   directory, entry;
    fs_dir    *dir;

    if(volume_walk(volume, path, &directory) != FS_OK || volume->driver->dir_open(volume, &directory, &dir) != FS_OK)
        return false;

    while(volume->driver->dir_read(dir, &entry) == FS_OK)
        if(!(entry.attributes & (FS_ATTR_DIRECTORY | FS_ATTR_VOLUME)) && !found(argument, entry.name)) break;

    volume->driver->dir_close(dir);
    return true;
}

/** lib/pkg's drive: the job's volume, through lib/fs. */
static pkg_target volume_target(fs_volume *volume)
{
    return (pkg_target){volume,       volume_exists, volume_make_directory, volume_remove, volume_remove, volume_create,
                        volume_write, volume_finish, volume_open,           volume_read,   volume_close,  volume_list};
}

/** Whether the package of @p c, open as @p p, is the one its index entry describes, and signed as it must be. */
static install_status check_package(const install_set *set, const install_component *c, package_file *p)
{
    uint8_t *buffer = malloc(PIECE), digest[32];
    void    *state  = pkg_sha256_start();
    uint64_t at     = 0;
    bool     memory = buffer && state, ok = memory;

    // Its size and SHA-256, as its index says.
    while(ok && at < c->entry->size)
    {
        size_t piece = c->entry->size - at < PIECE ? (size_t)(c->entry->size - at) : PIECE;

        ok = p->source->read_at(p->file, at, buffer, piece);

        if(ok) pkg_sha256_add(state, buffer, piece);

        at += piece;
    }

    if(state) pkg_sha256_finish(state, digest);

    free(buffer);

    if(!ok) return memory ? INSTALL_READ_ERROR : INSTALL_NO_MEMORY;

    if(memcmp(digest, c->entry->sha256, 32)) return INSTALL_DAMAGED;

    // Its own signature, FILE.SIG: one there must verify, and a signed repository's packages are all signed.
    char path[FS_PATH_MAX];

    snprintf(path, sizeof(path), "%s\\%s%s", INSTALL_REPOSITORY, c->entry->file, PKG_SIGNATURE_EXTENSION);

    char *signature = read_whole(p->source, path, NULL);
    bool  good      = signature ? trusted(p->source, digest, signature) : !set->verified;

    free(signature);
    return good ? INSTALL_OK : INSTALL_UNTRUSTED;
}

typedef struct
{
    install_job *job;
    uint64_t     base;  ///< The bytes of the packages installed before this one.
} package_progress;

static bool show_package(void *context, const char *path, uint64_t done, uint64_t total)
{
    package_progress *p = context;

    (void)total;
    p->job->done = p->base + done;

    return !p->job->progress || p->job->progress(p->job->context, path, p->job->done, p->job->total);
}

static install_status from_pkg(pkg_status status)
{
    switch(status)
    {
        case PKG_OK:
            return INSTALL_OK;
        case PKG_NO_MEMORY:
            return INSTALL_NO_MEMORY;
        case PKG_STOPPED:
            return INSTALL_STOPPED;
        case PKG_CORRUPT:
        case PKG_NOT_A_PACKAGE:
            return INSTALL_DAMAGED;
        default:
            return INSTALL_WRITE_ERROR;
    }
}

/** Whether @p path, a file of a package, is in \APPS\BIN. */
static bool in_apps_bin(const char *path)
{
    static const char directory[] = "APPS\\BIN\\";

    if(*path == '\\' || *path == '/') path++;

    for(size_t i = 0; directory[i]; i++, path++)
        if(directory[i] == '\\' ? *path != '\\' && *path != '/' : toupper((unsigned char)*path) != directory[i])
            return false;

    return true;
}

/** Installs @p c's package, checked, on the volume, recording it in @p db. */
static install_status install_one(install_job *job, const install_set *set, const install_component *c,
                                  const pkg_target *target, pkg_db *db)
{
    char path[FS_PATH_MAX];

    snprintf(path, sizeof(path), "%s\\%s", INSTALL_REPOSITORY, c->entry->file);

    package_file p = {job->source, job->source->open(job->source->context, path)};

    if(!p.file) return fail(job, path, INSTALL_READ_ERROR);

    install_status status = check_package(set, c, &p);
    pkg_zip        zip;

    if(status == INSTALL_OK && pkg_zip_open(&zip, read_package, &p, c->entry->size) != PKG_ZIP_OK)
        status = INSTALL_DAMAGED;

    if(status != INSTALL_OK)
    {
        job->source->close(p.file);
        return fail(job, path, status);
    }

    // Over what the volume has, as SETUP writes over an installation it keeps.
    package_progress progress = {job, job->done};
    pkg_options      options  = {show_package, &progress, true, false};
    pkg_report       report;
    pkg_status       result = pkg_install(target, db, &zip, PKG_KIND_DOS64, c->entry->name, &options, &report);

    pkg_zip_close(&zip);
    job->source->close(p.file);
    job->done = progress.base + c->bytes;

    status = from_pkg(result);

    // A volume that is full says so as a write that fails.
    if(status == INSTALL_WRITE_ERROR && report.failed[0])
    {
        fs_volume_info info;

        if(job->volume->driver->info(job->volume, &info) == FS_OK && info.free_clusters == 0) status = INSTALL_FULL;
    }

    if(status != INSTALL_OK) fail(job, report.failed[0] ? report.failed : c->entry->name, status);

    for(uint32_t f = 0; status == INSTALL_OK && !job->apps_bin && f < c->manifest.file_count; f++)
        job->apps_bin = in_apps_bin(c->manifest.files[f].path);

    pkg_report_free(&report);
    return status;
}

install_status install_packages(install_job *job, const install_set *set)
{
    pkg_target target = volume_target(job->volume);
    pkg_db     db;

    job->failed[0] = '\0';
    job->total += install_bytes(set);

    if(pkg_db_load(&target, &db) != PKG_OK) return fail(job, PKG_RECORDS, INSTALL_READ_ERROR);

    // Each before those needing it, as PKG orders them.
    pkg_info   *available = calloc((size_t)set->count + 1, sizeof(pkg_info));
    pkg_info   *installed = calloc(db.count + 1, sizeof(pkg_info));
    const char *wanted[INSTALL_MAX_COMPONENTS];
    uint32_t    order[INSTALL_MAX_COMPONENTS], order_count = 0, wanted_count = 0;

    for(int i = 0; available && i < set->count; i++)
    {
        const pkg_index_entry *e = set->components[i].entry;

        available[i] = (pkg_info){.depends        = e->depends,
                                  .conflicts      = e->conflicts,
                                  .depend_count   = e->depend_count,
                                  .conflict_count = e->conflict_count};
        snprintf(available[i].name, sizeof(available[i].name), "%s", e->name);
        snprintf(available[i].version, sizeof(available[i].version), "%s", e->version);

        if(set->components[i].chosen) wanted[wanted_count++] = e->name;
    }

    for(uint32_t i = 0; installed && i < db.count; i++) installed[i] = pkg_info_of(&db.records[i].manifest);

    pkg_problem    problem;
    install_status status = INSTALL_NO_MEMORY;

    if(available && installed)
    {
        pkg_resolve_status resolved = pkg_resolve_install(available, (uint32_t)set->count, installed, db.count, wanted,
                                                          wanted_count, order, &order_count, &problem);

        status = resolved == PKG_RESOLVE_OK          ? INSTALL_OK
                 : resolved == PKG_RESOLVE_NO_MEMORY ? INSTALL_NO_MEMORY
                                                     : fail(job, problem.package, INSTALL_DAMAGED);
    }

    for(uint32_t i = 0; status == INSTALL_OK && i < order_count; i++)
        status = install_one(job, set, &set->components[order[i]], &target, &db);

    free(available);
    free(installed);
    pkg_db_free(&db);

    const fs_driver *d = job->volume->driver;

    if(d->flush && d->flush(job->volume) != FS_OK && status == INSTALL_OK) status = fail(job, "", INSTALL_WRITE_ERROR);

    return status;
}

install_status install_file(install_job *job, const char *from, const char *to)
{
    install_item item;

    job->failed[0] = '\0';

    if(!job->source->stat(job->source->context, from, &item) || item.directory)
        return fail(job, from, INSTALL_READ_ERROR);

    job->total += item.size;

    install_status   status = copy_one(job, from, to, &item);
    const fs_driver *d      = job->volume->driver;

    if(status == INSTALL_OK && d->flush && d->flush(job->volume) != FS_OK) status = fail(job, to, INSTALL_WRITE_ERROR);

    return status;
}

/** Writes @p length bytes of @p data as the file @p path of the volume, in place of the one there. */
static bool put_file(fs_volume *volume, const char *path, const char *data, size_t length)
{
    void *file = volume_create(volume, path);

    if(!file) return false;

    bool ok = volume_write(file, data, length);

    return volume_finish(file) && ok;
}

/** Whether @p text, of @p length bytes, holds @p word, without regard to ASCII's case. */
static bool holds_folded(const char *text, size_t length, const char *word)
{
    size_t n = strlen(word);

    for(size_t i = 0; i + n <= length; i++)
    {
        size_t j = 0;

        while(j < n && tolower((unsigned char)text[i + j]) == tolower((unsigned char)word[j])) j++;

        if(j == n) return true;
    }

    return false;
}

/** Reads the file @p path of the volume into @p text, NULL when there is none; false without memory. */
static bool read_text(fs_volume *volume, const char *path, char **text, size_t *length)
{
    void *file = volume_open(volume, path);

    *text   = NULL;
    *length = 0;

    if(!file) return true;

    char   buffer[4096];
    size_t done;

    while(volume_read(file, buffer, sizeof(buffer), &done) && done)
    {
        char *grown = realloc(*text, *length + done + 1);

        if(!grown)
        {
            free(*text);
            *text = NULL;
            volume_close(file);
            return false;
        }

        *text = grown;
        memcpy(*text + *length, buffer, done);
        *length += done;
    }

    volume_close(file);
    return true;
}

install_status install_first_boot(install_job *job)
{
    fs_volume *volume = job->volume;
    char      *old;
    size_t     length;

    job->failed[0] = '\0';

    // The AUTOEXEC.BAT a drive that keeps its files has already.
    if(!read_text(volume, INSTALL_AUTOEXEC, &old, &length)) return INSTALL_NO_MEMORY;

    // Its line goes at the end, once: a file that has it already, from an installation before, keeps it as it is.
    size_t size = length + sizeof("@ECHO OFF\r\n") + sizeof(INSTALL_APPS_PATH_LINE "\r\n") +
                  sizeof(INSTALL_FIRST_BOOT_LINE "\r\n") + 2;
    char  *text = malloc(size);
    size_t used = 0;

    if(!text)
    {
        free(old);
        return INSTALL_NO_MEMORY;
    }

    if(old) memcpy(text, old, length);

    used = length;

    if(!old) used += (size_t)snprintf(text + used, size - used, "@ECHO OFF\r\n");

    // The additional programs are found from the first start, as if PKG had installed them.
    if(job->apps_bin && !holds_folded(text, used, INSTALL_APPS_PATH_LINE))
    {
        if(used && text[used - 1] != '\n') used += (size_t)snprintf(text + used, size - used, "\r\n");

        used += (size_t)snprintf(text + used, size - used, "%s\r\n", INSTALL_APPS_PATH_LINE);
    }

    if(!holds_folded(text, used, INSTALL_FIRST_BOOT))
    {
        if(used && text[used - 1] != '\n') used += (size_t)snprintf(text + used, size - used, "\r\n");

        used += (size_t)snprintf(text + used, size - used, "%s\r\n", INSTALL_FIRST_BOOT_LINE);
    }

    static const char marker[] = "DOS64 runs CONFIGURE when it starts while this file is here.\r\n";

    bool ok = put_file(volume, INSTALL_AUTOEXEC, text, used) &&
              put_file(volume, INSTALL_FIRST_BOOT, marker, sizeof(marker) - 1);

    free(text);
    free(old);

    const fs_driver *d = volume->driver;

    if(ok && d->flush && d->flush(volume) != FS_OK) ok = false;

    return ok ? INSTALL_OK : fail(job, INSTALL_AUTOEXEC, INSTALL_WRITE_ERROR);
}

/** Whether @p text names the driver @p file, "FAT.IFS", not as the end of another's name, "EXFAT.IFS". */
static bool names_driver(const char *text, size_t length, const char *file)
{
    size_t n = strlen(file);

    for(size_t i = 0; i + n <= length; i++)
    {
        size_t j = 0;

        while(j < n && tolower((unsigned char)text[i + j]) == tolower((unsigned char)file[j])) j++;

        if(j == n && (i == 0 || !isalnum((unsigned char)text[i - 1]))) return true;
    }

    return false;
}

install_status install_file_systems(install_job *job)
{
    fs_volume  *volume  = job->volume;
    bool        exfat   = !strcmp(volume->driver->name, "exFAT");
    const char *names[] = {exfat ? "EXFAT" : "FAT", exfat ? "FAT" : "EXFAT", "UDF", "CDFS"};
    char       *old;
    size_t      length;

    job->failed[0] = '\0';

    if(!read_text(volume, INSTALL_CONFIG, &old, &length)) return INSTALL_NO_MEMORY;

    // The lines go first, the drive's own file system's first of all, before the lines that may need their volumes;
    // UDF.IFS before CDFS.IFS, so that it takes the discs both read.
    size_t size = length + 4 * sizeof("IFS=C:\\DOS64\\EXFAT.IFS\r\n") + 1;
    char  *text = malloc(size);
    size_t used = 0;

    if(!text)
    {
        free(old);
        return INSTALL_NO_MEMORY;
    }

    for(size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
    {
        char file[16];

        snprintf(file, sizeof(file), "%s.IFS", names[i]);

        if(old && names_driver(old, length, file)) continue;

        used += (size_t)snprintf(text + used, size - used, "IFS=C:\\DOS64\\%s\r\n", file);
    }

    if(old) memcpy(text + used, old, length);

    used += length;

    bool ok = put_file(volume, INSTALL_CONFIG, text, used);

    free(text);
    free(old);

    const fs_driver *d = volume->driver;

    if(ok && d->flush && d->flush(volume) != FS_OK) ok = false;

    return ok ? INSTALL_OK : fail(job, INSTALL_CONFIG, INSTALL_WRITE_ERROR);
}

const char *install_message(install_status status)
{
    switch(status)
    {
        case INSTALL_OK:
            return "Done.";
        case INSTALL_READ_ERROR:
            return "A file could not be read from the source.";
        case INSTALL_WRITE_ERROR:
            return "The disk could not be written.";
        case INSTALL_FULL:
            return "The disk is full.";
        case INSTALL_NO_MEMORY:
            return "There is not enough memory.";
        case INSTALL_NO_REPOSITORY:
            return "There are no packages of DOS64 to install, in \\PACKAGES.";
        case INSTALL_UNTRUSTED:
            return "A signature of the packages does not verify with DOS64's keys.";
        case INSTALL_DAMAGED:
            return "A package is damaged.";
        default:
            return "Setup was stopped.";
    }
}