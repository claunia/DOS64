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
 * @brief SETUP's installation: the components, the room they take, formatting, and copying them to a volume.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fs/format.h>

#include "install.h"

/// The piece of a file read and written at once.
#define PIECE (1024u * 1024u)

static const char *const system_paths[] = {"DOS64.SYS", "COMMAND.COM", "EFI", "DOS64", NULL};
static const char *const demos_paths[]  = {"DEMOS", NULL};
static const char *const sdk_paths[]    = {"DEV", "SAMPLES", NULL};
static const char *const tests_paths[]  = {"TESTS", NULL};

void install_components(install_component components[INSTALL_COMPONENTS])
{
    memset(components, 0, sizeof(install_component) * INSTALL_COMPONENTS);

    components[INSTALL_SYSTEM] =
        (install_component){.name = "DOS64", .paths = system_paths, .required = true, .chosen = true};
    components[INSTALL_DEMOS] = (install_component){.name = "Demos", .paths = demos_paths, .chosen = true};
    components[INSTALL_SDK]   = (install_component){.name = "SDK", .paths = sdk_paths, .chosen = true};
    components[INSTALL_TESTS] = (install_component){.name = "Test programs", .paths = tests_paths};
}

static uint64_t round_up(uint64_t value, uint64_t unit) { return (value + unit - 1) / unit * unit; }

/** The bytes of a directory entry for @p name, with its long name's entries: FAT's 13 characters or exFAT's 15. */
static uint64_t entry_bytes(const char *name) { return 32 * (2 + (strlen(name) + 12) / 13); }

/** Joins @p path and @p name into @p out; false when it is too long. */
static bool join(char *out, const char *path, const char *name)
{
    int n = snprintf(out, FS_PATH_MAX, "%s%s%s", path, path[0] ? "\\" : "", name);

    return n > 0 && n < FS_PATH_MAX;
}

// ----- Measuring

typedef struct
{
    const install_source *source;
    install_component    *component;
    const char           *path;
    uint64_t              entries;  ///< The bytes of the directory's entries.
    bool                  ok;
} measure_state;

static void count_file(install_component *c, uint64_t size)
{
    c->files++;
    c->bytes += size;

    for(int i = 0; i < INSTALL_CLUSTER_SIZES; i++) c->needed[i] += round_up(size, 512ull << i);
}

static bool measure_directory(const install_source *source, install_component *c, const char *path);

static bool measure_item(void *argument, const install_item *item)
{
    measure_state *m = argument;
    char           path[FS_PATH_MAX];

    m->entries += entry_bytes(item->name);

    if(!join(path, m->path, item->name))
    {
        m->ok = false;
        return false;
    }

    if(!item->directory)
        count_file(m->component, item->size);
    else if(!measure_directory(m->source, m->component, path))
        m->ok = false;

    return m->ok;
}

static bool measure_directory(const install_source *source, install_component *c, const char *path)
{
    measure_state m = {source, c, path, 64, true};

    if(!source->list(source->context, path, measure_item, &m)) return false;

    c->directories++;

    // A directory takes a cluster at least, and as many as its entries fill.
    for(int i = 0; i < INSTALL_CLUSTER_SIZES; i++) c->needed[i] += round_up(m.entries, 512ull << i);

    return m.ok;
}

bool install_measure(const install_source *source, install_component components[INSTALL_COMPONENTS])
{
    for(int i = 0; i < INSTALL_COMPONENTS; i++)
    {
        install_component *c = &components[i];

        c->present = false;
        c->files = c->directories = c->bytes = 0;
        memset(c->needed, 0, sizeof(c->needed));

        for(const char *const *p = c->paths; *p; p++)
        {
            install_item item;

            if(!source->stat(source->context, *p, &item)) continue;

            c->present = true;

            if(!item.directory)
                count_file(c, item.size);
            else if(!measure_directory(source, c, *p))
                return false;
        }

        if(!c->present && !c->required) c->chosen = false;
    }

    return true;
}

static int cluster_index(uint32_t cluster_size)
{
    int i = 0;

    while(i + 1 < INSTALL_CLUSTER_SIZES && (512u << i) < cluster_size) i++;

    return i;
}

uint64_t install_needed(const install_component components[INSTALL_COMPONENTS], uint32_t cluster_size)
{
    uint64_t total = 0;
    int      i     = cluster_index(cluster_size);

    for(int c = 0; c < INSTALL_COMPONENTS; c++)
        if(components[c].chosen && components[c].present) total += components[c].needed[i];

    return total;
}

uint64_t install_bytes(const install_component components[INSTALL_COMPONENTS])
{
    uint64_t total = 0;

    for(int c = 0; c < INSTALL_COMPONENTS; c++)
        if(components[c].chosen && components[c].present) total += components[c].bytes;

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

static install_status copy_tree(install_job *job, const char *path, const install_item *item);

typedef struct
{
    install_job   *job;
    const char    *path;
    install_status status;
} tree_state;

static bool copy_item(void *argument, const install_item *item)
{
    tree_state *t = argument;
    char        path[FS_PATH_MAX];

    t->status =
        join(path, t->path, item->name) ? copy_tree(t->job, path, item) : fail(t->job, t->path, INSTALL_READ_ERROR);

    return t->status == INSTALL_OK;
}

/** Copies the file or directory @p path, which @p item describes, with what a directory holds. */
static install_status copy_tree(install_job *job, const char *path, const install_item *item)
{
    if(!item->directory) return copy_one(job, path, path, item);

    // The directory, made with the path to it, then its contents, then its attributes and times.
    fs_entry    directory;
    const char *name;
    fs_status   status = parent_of(job->volume, path, &directory, &name);

    if(status == FS_OK) status = enter(job->volume, &directory, name);

    if(status != FS_OK) return fail(job, path, from_fs(status));

    tree_state t = {job, path, INSTALL_OK};

    if(!job->source->list(job->source->context, path, copy_item, &t) && t.status == INSTALL_OK)
        return fail(job, path, INSTALL_READ_ERROR);

    if(t.status != INSTALL_OK) return t.status;

    status = parent_of(job->volume, path, &directory, &name);

    if(status == FS_OK) status = lookup_and_finish(job->volume, &directory, name, item);

    return status == FS_OK ? INSTALL_OK : fail(job, path, from_fs(status));
}

install_status install_copy(install_job *job, const install_component components[INSTALL_COMPONENTS])
{
    job->failed[0] = '\0';
    job->total += install_bytes(components);

    for(int c = 0; c < INSTALL_COMPONENTS; c++)
    {
        if(!components[c].chosen || !components[c].present) continue;

        for(const char *const *p = components[c].paths; *p; p++)
        {
            install_item item;

            if(!job->source->stat(job->source->context, *p, &item)) continue;

            install_status status = copy_tree(job, *p, &item);

            if(status != INSTALL_OK) return status;
        }
    }

    const fs_driver *d = job->volume->driver;

    return !d->flush || d->flush(job->volume) == FS_OK ? INSTALL_OK : fail(job, "", INSTALL_WRITE_ERROR);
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
        default:
            return "Setup was stopped.";
    }
}