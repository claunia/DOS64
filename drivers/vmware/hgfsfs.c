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
 * @file hgfsfs.c
 * @brief A VMware shared folder as a DOS64 volume: lib/fs's driver interface on an HGFS client (D399).
 */

#include "hgfsfs.h"

#include <base/string.h>
#include <fs/names.h>

#define ROOT_ID        1
#define BUCKETS        1024
#define CACHE_MS       2000
#define PATH_MAX       HGFS_NAME_MAX
#define FILETIME_EPOCH 11644473600ll  ///< Seconds from 1601-01-01 to 1970-01-01.

typedef struct
{
    fs_volume    base;
    hgfs_client *client;
    char         root[PATH_MAX];  ///< The host's path of the volume's root, "" for the host's.
    char         label[64];
    uint32_t     serial;
    hgfsfs_host  host;

    char    **paths;  ///< Of each id, below the root, from ROOT_ID: paths[id - 1].
    uint32_t *next;   ///< The hash chains, by id.
    uint32_t  count, capacity;
    uint32_t  buckets[BUCKETS];

    uint64_t  cached_directory;  ///< The id whose listing is kept, 0 for none.
    fs_entry *cached;
    uint32_t  cached_count;
    uint64_t  cached_at;
} hgfsfs_volume;

struct fs_dir
{
    hgfsfs_volume *volume;
    fs_entry      *entries;
    uint32_t       count, next;
};

struct fs_file
{
    hgfsfs_volume *volume;
    uint32_t       handle;
    bool           written;
};

fs_status hgfsfs_status(uint32_t status)
{
    switch(status)
    {
        case HGFS_STATUS_SUCCESS:
            return FS_OK;
        case HGFS_STATUS_NO_SUCH_FILE_OR_DIR:
            return FS_NOT_FOUND;
        case HGFS_STATUS_FILE_EXISTS:
            return FS_EXISTS;
        case HGFS_STATUS_NOT_DIRECTORY:
            return FS_NOT_DIRECTORY;
        case HGFS_STATUS_DIR_NOT_EMPTY:
            return FS_NOT_EMPTY;
        case HGFS_STATUS_OPERATION_NOT_PERMITTED:
        case HGFS_STATUS_ACCESS_DENIED:
            // lib/fs's FS_LOCKED is ERROR_ACCESS_DENIED through drivers/fs's adapter.
            return FS_LOCKED;
        case HGFS_STATUS_INVALID_NAME:
        case HGFS_STATUS_NAME_TOO_LONG:
            return FS_NAME_INVALID;
        case HGFS_STATUS_SHARING_VIOLATION:
            return FS_SHARING_VIOLATION;
        case HGFS_STATUS_NO_SPACE:
            return FS_NO_SPACE;
        case HGFS_STATUS_OPERATION_NOT_SUPPORTED:
        case HGFS_STATUS_NOT_SAME_DEVICE:
            return FS_UNSUPPORTED;
        case HGFS_STATUS_STALE_SESSION:
        case HGFS_STATUS_TRANSPORT_ERROR:
        case HGFS_STATUS_LOST:
        case HGFS_STATUS_BAD_REPLY:
            return FS_NOT_READY;
        default:
            return FS_IO_ERROR;
    }
}

/// Times: Windows' are UTC, DOS keeps local time.

/** Days since 1970-01-01 of a date of the proleptic Gregorian calendar. */
static int64_t days_from_date(int64_t year, unsigned month, unsigned day)
{
    year -= month <= 2;

    int64_t  era = (year >= 0 ? year : year - 399) / 400;
    unsigned yoe = (unsigned)(year - era * 400);
    unsigned doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;

    return era * 146097 + (int64_t)doe - 719468;
}

static void date_from_days(int64_t days, int64_t *year, unsigned *month, unsigned *day)
{
    days += 719468;

    int64_t  era = (days >= 0 ? days : days - 146096) / 146097;
    unsigned doe = (unsigned)(days - era * 146097);
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp  = (5 * doy + 2) / 153;

    *day   = doy - (153 * mp + 2) / 5 + 1;
    *month = mp < 10 ? mp + 3 : mp - 9;
    *year  = (int64_t)yoe + era * 400 + (*month <= 2);
}

void hgfsfs_time(const hgfsfs_host *host, uint64_t filetime, fs_time *time)
{
    base_memset(time, 0, sizeof(*time));

    if(filetime == 0) return;

    int64_t seconds = (int64_t)(filetime / 10000000) - FILETIME_EPOCH;

    if(host && host->to_local) seconds = host->to_local(seconds);

    int64_t  days = seconds >= 0 ? seconds / 86400 : (seconds - 86399) / 86400, year;
    int64_t  rest = seconds - days * 86400;
    unsigned month, day;

    date_from_days(days, &year, &month, &day);

    if(year < 1 || year > 9999) return;

    time->year       = (uint16_t)year;
    time->month      = (uint8_t)month;
    time->day        = (uint8_t)day;
    time->hour       = (uint8_t)(rest / 3600);
    time->minute     = (uint8_t)(rest / 60 % 60);
    time->second     = (uint8_t)(rest % 60);
    time->hundredths = (uint8_t)(filetime / 100000 % 100);
}

uint64_t hgfsfs_filetime(const hgfsfs_host *host, const fs_time *time)
{
    if(!time || time->year == 0) return 0;

    int64_t seconds = days_from_date(time->year, time->month, time->day) * 86400 + time->hour * 3600 +
                      time->minute * 60 + time->second;

    if(host && host->from_local) seconds = host->from_local(seconds);

    return (uint64_t)(seconds + FILETIME_EPOCH) * 10000000 + (uint64_t)time->hundredths * 100000;
}

/// The numbers of paths.

static uint32_t hash(const char *path)
{
    uint32_t h = 2166136261u;

    for(; *path; path++) h = (h ^ (uint8_t)*path) * 16777619u;

    return h % BUCKETS;
}

static const char *path_of(const hgfsfs_volume *v, uint64_t id)
{ return id >= ROOT_ID && id <= v->count ? v->paths[id - 1] : ""; }

/** The number of @p path, given one when it has none: 0 when there is no memory. */
static uint64_t intern(hgfsfs_volume *v, const char *path)
{
    uint32_t h = hash(path);

    // A Unix host's names differ in case: the path is kept as the host spells it.
    for(uint32_t id = v->buckets[h]; id; id = v->next[id - 1])
        if(!base_strcmp(v->paths[id - 1], path)) return id;

    if(v->count == v->capacity)
    {
        uint32_t  capacity = v->capacity ? v->capacity * 2 : 256;
        char    **paths    = v->host.allocate(capacity * sizeof(char *));
        uint32_t *next     = v->host.allocate(capacity * sizeof(uint32_t));

        if(!paths || !next)
        {
            if(paths) v->host.free(paths);

            if(next) v->host.free(next);

            return 0;
        }

        if(v->count)
        {
            base_memcpy(paths, v->paths, v->count * sizeof(char *));
            base_memcpy(next, v->next, v->count * sizeof(uint32_t));
            v->host.free(v->paths);
            v->host.free(v->next);
        }

        v->paths    = paths;
        v->next     = next;
        v->capacity = capacity;
    }

    size_t length = base_strlen(path) + 1;
    char  *copy   = v->host.allocate(length);

    if(!copy) return 0;

    base_memcpy(copy, path, length);
    v->paths[v->count] = copy;
    v->next[v->count]  = v->buckets[h];
    v->count++;
    v->buckets[h] = v->count;
    return v->count;
}

/** Writes the path below the root of @p name in directory @p directory: false when it is too long. */
static bool join(const hgfsfs_volume *v, uint64_t directory, const char *name, char *out, size_t size)
{
    const char *parent = path_of(v, directory);

    out[0] = '\0';

    if(parent[0])
    {
        base_strlcpy(out, parent, size);
        base_strlcat(out, "\\", size);
    }

    return base_strlcat(out, name, size) < size;
}

/** The host's path of @p path below the root, in @p out: false when it is too long. */
static bool host_path(const hgfsfs_volume *v, const char *path, char *out, size_t size)
{
    base_strlcpy(out, v->root, size);

    if(v->root[0] && path[0]) base_strlcat(out, "\\", size);

    return base_strlcat(out, path, size) < size;
}

/** The host's path of the entry numbered @p id. */
static bool host_path_of(const hgfsfs_volume *v, uint64_t id, char *out, size_t size)
{ return host_path(v, path_of(v, id), out, size); }

static void forget_listing(hgfsfs_volume *v)
{
    if(v->cached) v->host.free(v->cached);

    v->cached           = NULL;
    v->cached_directory = 0;
    v->cached_count     = 0;
}

/** Whether a call's @p status says the channel or the session was lost, and they were opened again. */
static bool reconnected(hgfsfs_volume *v, uint32_t status)
{
    if(status != HGFS_STATUS_LOST && status != HGFS_STATUS_STALE_SESSION && status != HGFS_STATUS_TRANSPORT_ERROR)
        return false;

    return v->host.reconnect && v->host.reconnect(v->host.context);
}

/** A call by path, @p call, its status in @p status, made again once when it found the channel or session lost. */
#define AGAIN(v, status, call)                            \
    do                                                    \
    {                                                     \
        (status) = (call);                                \
        if(reconnected((v), (status))) (status) = (call); \
    } while(0)

/** DOS's attributes of what the host says. */
static uint8_t attributes_of(const hgfs_attr *a)
{
    uint8_t attributes = a->type == HGFS_FILE_TYPE_DIRECTORY ? FS_ATTR_DIRECTORY : 0;

    if(a->mask & HGFS_ATTR_VALID_FLAGS)
    {
        if(a->flags & (HGFS_ATTR_HIDDEN | HGFS_ATTR_HIDDEN_FORCED)) attributes |= FS_ATTR_HIDDEN;

        if(a->flags & HGFS_ATTR_SYSTEM) attributes |= FS_ATTR_SYSTEM;

        if(a->flags & HGFS_ATTR_ARCHIVE) attributes |= FS_ATTR_ARCHIVE;

        if((a->flags & HGFS_ATTR_READONLY) && !(attributes & FS_ATTR_DIRECTORY)) attributes |= FS_ATTR_READ_ONLY;
    }

    return attributes;
}

static void entry_of(hgfsfs_volume *v, const char *name, const hgfs_attr *a, uint64_t id, uint64_t parent,
                     uint64_t position, fs_entry *e)
{
    base_memset(e, 0, sizeof(*e));
    base_strlcpy(e->name, name, sizeof(e->name));
    e->attributes = attributes_of(a);
    e->size       = e->attributes & FS_ATTR_DIRECTORY ? 0 : a->size;
    e->id         = id;
    e->parent     = parent;
    e->position   = position;
    hgfsfs_time(&v->host, a->created, &e->created);
    hgfsfs_time(&v->host, a->written, &e->modified);
    hgfsfs_time(&v->host, a->accessed, &e->accessed);
}

/// Listing directories.

/** The short names a directory's entries have so far, for fs_alias_make(). */
typedef struct
{
    uint8_t (*names)[FS_SHORT_NAME];
    uint32_t count;
} taken_names;

static bool name_taken(void *context, const uint8_t name[FS_SHORT_NAME])
{
    const taken_names *t = context;

    for(uint32_t i = 0; i < t->count; i++)
        if(!base_memcmp(t->names[i], name, FS_SHORT_NAME)) return true;

    return false;
}

/** Gives each long name an alias, as programs that only know 8.3 names need, unique in its directory. */
static void make_aliases(hgfsfs_volume *v, fs_entry *entries, uint32_t count)
{
    const nls_codepage *codepage = v->base.device.codepage;
    taken_names         taken    = {v->host.allocate((count ? count : 1) * FS_SHORT_NAME), 0};

    if(!taken.names) return;

    // The names that are short already come first: an alias must not take them.
    for(uint32_t i = 0; i < count; i++)
        if(!fs_name_needs_long(entries[i].name, codepage) &&
           fs_short_name_parse(entries[i].name, codepage, taken.names[taken.count]))
            taken.count++;

    for(uint32_t i = 0; i < count; i++)
    {
        fs_entry *e = &entries[i];

        if(!base_strcmp(e->name, ".") || !base_strcmp(e->name, "..") || !fs_name_needs_long(e->name, codepage))
            continue;

        uint8_t alias[FS_SHORT_NAME];

        // A name that is 8.3 but for its case is its own short name, in upper case, when nothing has it.
        bool own = fs_short_name_parse(e->name, codepage, alias) && !name_taken(&taken, alias);

        if(!own && !fs_alias_make(e->name, codepage, name_taken, &taken, alias)) continue;

        fs_short_name_format(alias, codepage, e->short_name, sizeof(e->short_name));
        base_memcpy(taken.names[taken.count++], alias, FS_SHORT_NAME);
    }

    v->host.free(taken.names);
}

typedef struct
{
    fs_entry *entries;
    uint32_t  count, capacity;
} listing;

static fs_entry *add(hgfsfs_volume *v, listing *l)
{
    if(l->count == l->capacity)
    {
        uint32_t  capacity = l->capacity ? l->capacity * 2 : 64;
        fs_entry *entries  = v->host.allocate(capacity * sizeof(fs_entry));

        if(!entries) return NULL;

        if(l->count) base_memcpy(entries, l->entries, l->count * sizeof(fs_entry));

        if(l->entries) v->host.free(l->entries);

        l->entries  = entries;
        l->capacity = capacity;
    }

    return &l->entries[l->count++];
}

/** Reads the host's listing of @p directory into @p l, but "." and "..", which drivers/fs's adapter makes. */
static uint32_t read_listing(hgfsfs_volume *v, uint64_t directory, const char *where, listing *l, bool *no_memory)
{
    uint32_t search, status = hgfs_search_open(v->client, where, &search);

    if(status != HGFS_STATUS_SUCCESS) return status;

    char *name = v->host.allocate(FS_NAME_MAX);

    if(!name)
    {
        hgfs_search_close(v->client, search);
        *no_memory = true;
        return HGFS_STATUS_SUCCESS;
    }

    for(uint32_t index = 0;; index++)
    {
        hgfs_attr a;

        status = hgfs_search_read(v->client, search, index, &a, name, FS_NAME_MAX);

        // A name too long for DOS64 is passed over.
        if(status == HGFS_STATUS_NAME_TOO_LONG) continue;

        if(status != HGFS_STATUS_SUCCESS || !name[0]) break;

        if(!base_strcmp(name, ".") || !base_strcmp(name, "..")) continue;

        char     path[PATH_MAX];
        uint64_t id;

        if(!join(v, directory, name, path, sizeof(path))) continue;

        fs_entry *e = (id = intern(v, path)) ? add(v, l) : NULL;

        if(!e)
        {
            *no_memory = true;
            break;
        }

        entry_of(v, name, &a, id, directory, l->count - 1, e);
    }

    hgfs_search_close(v->client, search);
    v->host.free(name);
    return status;
}

static fs_status list(hgfsfs_volume *v, uint64_t directory, fs_entry **entries, uint32_t *count)
{
    uint64_t now = v->host.milliseconds();

    if(v->cached_directory == directory && now - v->cached_at < CACHE_MS)
    {
        fs_entry *copy = v->host.allocate((v->cached_count ? v->cached_count : 1) * sizeof(fs_entry));

        if(!copy) return FS_NO_MEMORY;

        base_memcpy(copy, v->cached, v->cached_count * sizeof(fs_entry));
        *entries = copy;
        *count   = v->cached_count;
        return FS_OK;
    }

    char where[PATH_MAX];

    if(!host_path_of(v, directory, where, sizeof(where))) return FS_NAME_INVALID;

    listing l         = {NULL, 0, 0};
    bool    no_memory = false;

    uint32_t kept = l.count, status = read_listing(v, directory, where, &l, &no_memory);

    // A listing the lost channel cut short is read again whole.
    if(!no_memory && reconnected(v, status))
    {
        l.count = kept;
        status  = read_listing(v, directory, where, &l, &no_memory);
    }

    if(status != HGFS_STATUS_SUCCESS || no_memory)
    {
        if(l.entries) v->host.free(l.entries);

        return no_memory ? FS_NO_MEMORY : hgfsfs_status(status);
    }

    make_aliases(v, l.entries, l.count);

    // The listing is kept for a while, as looking paths up lists the same directories again and again.
    forget_listing(v);
    v->cached = v->host.allocate((l.count ? l.count : 1) * sizeof(fs_entry));

    if(v->cached)
    {
        base_memcpy(v->cached, l.entries, l.count * sizeof(fs_entry));
        v->cached_count     = l.count;
        v->cached_directory = directory;
        v->cached_at        = now;
    }

    *entries = l.entries;
    *count   = l.count;
    return FS_OK;
}

/// The driver.

static fs_status hgfsfs_mount_device(const fs_device *device, fs_volume **volume)
{
    (void)device, (void)volume;
    return FS_NOT_FS;
}

static void hgfsfs_unmount(fs_volume *volume)
{
    hgfsfs_volume *v = (hgfsfs_volume *)volume;

    forget_listing(v);

    for(uint32_t i = 0; i < v->count; i++) v->host.free(v->paths[i]);

    if(v->paths) v->host.free(v->paths);

    if(v->next) v->host.free(v->next);

    if(v->host.unmounted) v->host.unmounted(v->host.context);

    v->host.free(v);
}

static fs_status hgfsfs_info(fs_volume *volume, fs_volume_info *info)
{
    hgfsfs_volume *v          = (hgfsfs_volume *)volume;
    uint64_t       free_bytes = 0, total_bytes = 0;

    // The host's root is on no volume: it tells none.
    if(v->root[0])
    {
        uint32_t status;

        AGAIN(v, status, hgfs_query_volume(v->client, v->root, &free_bytes, &total_bytes));

        if(status != HGFS_STATUS_SUCCESS) return hgfsfs_status(status);
    }

    base_memset(info, 0, sizeof(*info));
    base_strlcpy(info->type, "HGFS", sizeof(info->type));
    base_strlcpy(info->label, v->label, sizeof(info->label));
    info->serial        = v->serial;
    info->cluster_size  = 4096;
    info->clusters      = total_bytes / 4096;
    info->free_clusters = free_bytes / 4096;
    return FS_OK;
}

static fs_status hgfsfs_root(fs_volume *volume, fs_entry *entry)
{
    (void)volume;
    base_memset(entry, 0, sizeof(*entry));
    entry->attributes = FS_ATTR_DIRECTORY;
    entry->id         = ROOT_ID;
    return FS_OK;
}

static fs_status hgfsfs_dir_open(fs_volume *volume, const fs_entry *directory, fs_dir **dir)
{
    hgfsfs_volume *v = (hgfsfs_volume *)volume;

    if(!(directory->attributes & FS_ATTR_DIRECTORY)) return FS_NOT_DIRECTORY;

    fs_dir *d = v->host.allocate(sizeof(fs_dir));

    if(!d) return FS_NO_MEMORY;

    fs_status status = list(v, directory->id, &d->entries, &d->count);

    if(status != FS_OK)
    {
        v->host.free(d);
        return status;
    }

    d->volume = v;
    d->next   = 0;
    *dir      = d;
    return FS_OK;
}

static fs_status hgfsfs_dir_read(fs_dir *dir, fs_entry *entry)
{
    if(dir->next >= dir->count) return FS_END;

    *entry = dir->entries[dir->next++];
    return FS_OK;
}

static void hgfsfs_dir_close(fs_dir *dir)
{
    hgfsfs_volume *v = dir->volume;

    v->host.free(dir->entries);
    v->host.free(dir);
}

/** Whether @p id is a share, a directory of the host's root, which cannot be changed. */
static bool is_share(const hgfsfs_volume *v, uint64_t id)
{
    const char *path = path_of(v, id);

    return !v->root[0] && path[0] && !base_strchr(path, '\\');
}

/** Whether @p id is the host's root, in which nothing can be made. */
static bool is_host_root(const hgfsfs_volume *v, uint64_t id) { return !v->root[0] && id == ROOT_ID; }

/**
 * Opens a file for @p mode, letting the host's other opens do what @p share says. Writing a file the host refuses
 * gets reading, as DOS64 decides what a program may do with the file: its writes fail then.
 */
static fs_status open_file(hgfsfs_volume *v, const fs_entry *entry, uint32_t mode, uint32_t share, fs_file **file)
{
    if(entry->attributes & FS_ATTR_DIRECTORY) return FS_IS_DIRECTORY;

    char path[PATH_MAX];

    if(!host_path_of(v, entry->id, path, sizeof(path))) return FS_NAME_INVALID;

    fs_file *f = v->host.allocate(sizeof(fs_file));

    if(!f) return FS_NO_MEMORY;

    uint32_t status;

    AGAIN(v, status, hgfs_open(v->client, path, mode, HGFS_OPEN, share, 0, 0, &f->handle));

    if((status == HGFS_STATUS_ACCESS_DENIED || status == HGFS_STATUS_OPERATION_NOT_PERMITTED) &&
       mode != HGFS_OPEN_MODE_READ_ONLY)
        status = hgfs_open(v->client, path, HGFS_OPEN_MODE_READ_ONLY, HGFS_OPEN, share, 0, 0, &f->handle);

    if(status != HGFS_STATUS_SUCCESS)
    {
        v->host.free(f);
        return hgfsfs_status(status);
    }

    f->volume  = v;
    f->written = false;
    *file      = f;
    return FS_OK;
}

/** An open of DOS64's own: reading and writing, shared with every other open. */
static fs_status hgfsfs_file_open(fs_volume *volume, const fs_entry *entry, fs_file **file)
{
    return open_file((hgfsfs_volume *)volume, entry, HGFS_OPEN_MODE_READ_WRITE,
                     HGFS_SHARE_READ | HGFS_SHARE_WRITE | HGFS_SHARE_DELETE, file);
}

/** A program's open: its access, and its sharing mode as the share access a Windows host's programs meet. */
static fs_status hgfsfs_file_open_shared(fs_volume *volume, const fs_entry *entry, unsigned access, unsigned sharing,
                                         fs_file **file)
{
    uint32_t mode = (access & FS_OPEN_WRITE)
                        ? (access & FS_OPEN_READ) ? HGFS_OPEN_MODE_READ_WRITE : HGFS_OPEN_MODE_WRITE_ONLY
                        : HGFS_OPEN_MODE_READ_ONLY;
    uint32_t share =
        ((sharing & FS_SHARE_READ) ? HGFS_SHARE_READ : 0) | ((sharing & FS_SHARE_WRITE) ? HGFS_SHARE_WRITE : 0);

    return open_file((hgfsfs_volume *)volume, entry, mode, share, file);
}

static fs_status hgfsfs_file_read(fs_file *file, uint64_t offset, void *buffer, size_t length, size_t *done)
{
    hgfsfs_volume *v   = file->volume;
    uint8_t       *out = buffer;

    *done = 0;

    while(*done < length)
    {
        uint32_t got, want = length - *done > 0x40000000u ? 0x40000000u : (uint32_t)(length - *done);
        uint32_t status = hgfs_read(v->client, file->handle, offset + *done, out + *done, want, &got);

        if(status != HGFS_STATUS_SUCCESS) return hgfsfs_status(status);

        if(got == 0) break;

        *done += got;
    }

    return FS_OK;
}

static fs_status hgfsfs_file_write(fs_file *file, uint64_t offset, const void *buffer, size_t length, size_t *done)
{
    hgfsfs_volume *v  = file->volume;
    const uint8_t *in = buffer;

    *done = 0;

    while(*done < length)
    {
        uint32_t put, want = length - *done > 0x40000000u ? 0x40000000u : (uint32_t)(length - *done);
        uint32_t status = hgfs_write(v->client, file->handle, offset + *done, in + *done, want, &put);

        if(status != HGFS_STATUS_SUCCESS) return hgfsfs_status(status);

        if(put == 0) return FS_NO_SPACE;

        *done += put;
        file->written = true;
    }

    return FS_OK;
}

static fs_status hgfsfs_file_truncate(fs_file *file, uint64_t size)
{
    hgfs_attr a;

    base_memset(&a, 0, sizeof(a));
    a.mask        = HGFS_ATTR_VALID_SIZE;
    a.size        = size;
    file->written = true;
    return hgfsfs_status(hgfs_setattr(file->volume->client, NULL, file->handle, &a));
}

static void hgfsfs_file_close(fs_file *file)
{
    hgfsfs_volume *v = file->volume;

    hgfs_close(v->client, file->handle);

    // Its size and time changed: the listing that holds it is stale.
    if(file->written) forget_listing(v);

    v->host.free(file);
}

/** The host's attribute flags of DOS's @p attributes. */
static uint64_t flags_of(uint8_t attributes)
{
    return ((attributes & FS_ATTR_HIDDEN) ? HGFS_ATTR_HIDDEN : 0) |
           ((attributes & FS_ATTR_SYSTEM) ? HGFS_ATTR_SYSTEM : 0) |
           ((attributes & FS_ATTR_ARCHIVE) ? HGFS_ATTR_ARCHIVE : 0) |
           ((attributes & FS_ATTR_READ_ONLY) ? HGFS_ATTR_READONLY : 0);
}

static fs_status hgfsfs_create(fs_volume *volume, const fs_entry *directory, const char *name, uint8_t attributes,
                               fs_entry *created)
{
    hgfsfs_volume *v = (hgfsfs_volume *)volume;
    char           path[PATH_MAX], where[PATH_MAX];

    if(is_host_root(v, directory->id)) return FS_LOCKED;

    if(!join(v, directory->id, name, path, sizeof(path)) || !host_path(v, path, where, sizeof(where)))
        return FS_NAME_INVALID;

    bool     folder = attributes & FS_ATTR_DIRECTORY;
    uint64_t flags  = flags_of(attributes);
    uint32_t status, handle;

    forget_listing(v);

    if(folder)
        AGAIN(v, status, hgfs_create_dir(v->client, where, flags));
    else
    {
        uint8_t perms = HGFS_PERM_READ | (attributes & FS_ATTR_READ_ONLY ? 0 : HGFS_PERM_WRITE);

        AGAIN(v, status,
              hgfs_open(v->client, where, HGFS_OPEN_MODE_READ_WRITE, HGFS_OPEN_CREATE_SAFE,
                        HGFS_SHARE_READ | HGFS_SHARE_WRITE, flags, perms, &handle));

        if(status == HGFS_STATUS_SUCCESS) hgfs_close(v->client, handle);
    }

    if(status != HGFS_STATUS_SUCCESS) return hgfsfs_status(status);

    uint64_t id = intern(v, path);

    if(!id) return FS_NO_MEMORY;

    hgfs_attr a;

    // The host's times and attributes, which it chose.
    if(hgfs_getattr(v->client, where, &a) != HGFS_STATUS_SUCCESS)
    {
        base_memset(&a, 0, sizeof(a));
        a.type = folder ? HGFS_FILE_TYPE_DIRECTORY : HGFS_FILE_TYPE_REGULAR;
    }

    entry_of(v, name, &a, id, directory->id, 0, created);
    return FS_OK;
}

static fs_status hgfsfs_remove(fs_volume *volume, const fs_entry *entry)
{
    hgfsfs_volume *v = (hgfsfs_volume *)volume;
    char           path[PATH_MAX];

    if(is_share(v, entry->id)) return FS_LOCKED;

    if(!host_path_of(v, entry->id, path, sizeof(path))) return FS_NAME_INVALID;

    forget_listing(v);
    uint32_t status;

    AGAIN(v, status, hgfs_delete(v->client, path, entry->attributes & FS_ATTR_DIRECTORY));
    return hgfsfs_status(status);
}

static fs_status hgfsfs_rename(fs_volume *volume, const fs_entry *entry, const fs_entry *directory, const char *name,
                               fs_entry *renamed)
{
    hgfsfs_volume *v = (hgfsfs_volume *)volume;
    char           path[PATH_MAX], from[PATH_MAX], to[PATH_MAX];

    if(is_share(v, entry->id) || is_host_root(v, directory->id)) return FS_LOCKED;

    if(!join(v, directory->id, name, path, sizeof(path)) || !host_path_of(v, entry->id, from, sizeof(from)) ||
       !host_path(v, path, to, sizeof(to)))
        return FS_NAME_INVALID;

    // A rename never replaces another entry, whose name may differ in case alone, but may change a name's case.
    fs_entry there;

    if(fs_lookup(volume, directory, name, &there) == FS_OK && there.id != entry->id) return FS_EXISTS;

    forget_listing(v);

    uint32_t status;

    AGAIN(v, status, hgfs_rename(v->client, from, to));

    if(status != HGFS_STATUS_SUCCESS) return hgfsfs_status(status);

    uint64_t id = intern(v, path);

    if(!id) return FS_NO_MEMORY;

    *renamed = *entry;
    base_strlcpy(renamed->name, name, sizeof(renamed->name));
    renamed->short_name[0] = '\0';
    renamed->id            = id;
    renamed->parent        = directory->id;
    return FS_OK;
}

static fs_status hgfsfs_set_attributes(fs_volume *volume, const fs_entry *entry, uint8_t attributes)
{
    hgfsfs_volume *v = (hgfsfs_volume *)volume;
    char           path[PATH_MAX];
    hgfs_attr      now, a;

    if(is_share(v, entry->id)) return FS_LOCKED;

    if(!host_path_of(v, entry->id, path, sizeof(path))) return FS_NAME_INVALID;

    forget_listing(v);

    uint32_t status;

    AGAIN(v, status, hgfs_getattr(v->client, path, &now));

    if(status != HGFS_STATUS_SUCCESS) return hgfsfs_status(status);

    base_memset(&a, 0, sizeof(a));
    a.mask  = HGFS_ATTR_VALID_FLAGS;
    a.flags = flags_of(attributes);

    // A Unix host keeps read-only as permissions: a read-only file can be written by no one, a writable one by its
    // owner at least.
    if(now.mask & HGFS_ATTR_VALID_OWNER_PERMS)
    {
        uint8_t write = HGFS_PERM_WRITE;

        a.mask |= HGFS_ATTR_VALID_OWNER_PERMS | HGFS_ATTR_VALID_GROUP_PERMS | HGFS_ATTR_VALID_OTHER_PERMS;
        a.owner_perms = (uint8_t)(attributes & FS_ATTR_READ_ONLY ? now.owner_perms & ~write : now.owner_perms | write);
        a.group_perms = (uint8_t)(attributes & FS_ATTR_READ_ONLY ? now.group_perms & ~write : now.group_perms);
        a.other_perms = (uint8_t)(attributes & FS_ATTR_READ_ONLY ? now.other_perms & ~write : now.other_perms);
    }

    return hgfsfs_status(hgfs_setattr(v->client, path, 0, &a));
}

static fs_status hgfsfs_set_times(fs_volume *volume, const fs_entry *entry, const fs_time *created,
                                  const fs_time *modified, const fs_time *accessed)
{
    hgfsfs_volume *v = (hgfsfs_volume *)volume;
    char           path[PATH_MAX];
    hgfs_attr      a;

    if(is_share(v, entry->id)) return FS_LOCKED;

    if(!host_path_of(v, entry->id, path, sizeof(path))) return FS_NAME_INVALID;

    base_memset(&a, 0, sizeof(a));
    a.created  = hgfsfs_filetime(&v->host, created);
    a.written  = hgfsfs_filetime(&v->host, modified);
    a.accessed = hgfsfs_filetime(&v->host, accessed);
    a.mask     = (a.created ? HGFS_ATTR_VALID_CREATE_TIME : 0) | (a.written ? HGFS_ATTR_VALID_WRITE_TIME : 0) |
                 (a.accessed ? HGFS_ATTR_VALID_ACCESS_TIME : 0);

    if(!a.mask) return FS_OK;

    forget_listing(v);
    uint32_t status;

    AGAIN(v, status, hgfs_setattr(v->client, path, 0, &a));
    return hgfsfs_status(status);
}

static fs_status hgfsfs_flush(fs_volume *volume)
{
    (void)volume;
    return FS_OK;
}

const fs_driver hgfsfs_driver = {
    .name             = "HGFS",
    .mount            = hgfsfs_mount_device,
    .unmount          = hgfsfs_unmount,
    .info             = hgfsfs_info,
    .root             = hgfsfs_root,
    .dir_open         = hgfsfs_dir_open,
    .dir_read         = hgfsfs_dir_read,
    .dir_close        = hgfsfs_dir_close,
    .file_open        = hgfsfs_file_open,
    .file_read        = hgfsfs_file_read,
    .file_write       = hgfsfs_file_write,
    .file_truncate    = hgfsfs_file_truncate,
    .file_close       = hgfsfs_file_close,
    .create           = hgfsfs_create,
    .remove           = hgfsfs_remove,
    .rename           = hgfsfs_rename,
    .set_attributes   = hgfsfs_set_attributes,
    .set_times        = hgfsfs_set_times,
    .flush            = hgfsfs_flush,
    .file_open_shared = hgfsfs_file_open_shared,
};

fs_status hgfsfs_mount(hgfs_client *client, const char *base, const char *label, const hgfsfs_host *host,
                       fs_volume **volume)
{
    hgfsfs_volume *v = host->allocate(sizeof(hgfsfs_volume));

    if(!v) return FS_NO_MEMORY;

    base_memset(v, 0, sizeof(*v));
    v->base.driver          = &hgfsfs_driver;
    v->base.device.allocate = host->allocate;
    v->base.device.free     = host->free;
    v->client               = client;
    v->host                 = *host;
    base_strlcpy(v->root, base, sizeof(v->root));
    base_strlcpy(v->label, label, sizeof(v->label));

    // The serial number is the root's name's, so that a drive of the same share has the same one.
    uint32_t serial = 2166136261u;

    for(const char *c = base; *c; c++) serial = (serial ^ (uint8_t)*c) * 16777619u;

    v->serial = serial;

    // Short names are matched in a code page, 437 until the system's is set (D052).
    fs_set_codepage(&v->base, NULL);

    if(intern(v, "") != ROOT_ID)
    {
        host->free(v);
        return FS_NO_MEMORY;
    }

    // The root must be there, and a directory.
    hgfs_attr a;
    uint32_t  status = base[0] ? hgfs_getattr(client, base, &a) : HGFS_STATUS_SUCCESS;

    if(status == HGFS_STATUS_SUCCESS && base[0] && a.type != HGFS_FILE_TYPE_DIRECTORY)
        status = HGFS_STATUS_NOT_DIRECTORY;

    if(status != HGFS_STATUS_SUCCESS)
    {
        host->free(v->paths[0]);
        host->free(v->paths);
        host->free(v->next);
        host->free(v);
        return hgfsfs_status(status);
    }

    *volume = &v->base;
    return FS_OK;
}