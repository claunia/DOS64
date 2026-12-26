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
 * @file smbfs.c
 * @brief A share as a DOS64 volume: lib/fs's driver interface on an SMB2 tree, for the redirector's drive letters.
 *
 * lib/fs names entries by numbers, and SMB2 names files by their paths: the volume gives each path it meets a number,
 * and keeps the path of each number. Looking a path up lists each directory on the way, so a directory's listing is
 * kept for two seconds, until something on the share is changed through the volume. A program's files are opened for
 * the access it asks, sharing as its sharing mode says, and its locks are the server's too, so that the server's other
 * clients meet them (D264); DOS64's own opens ask for reading and writing, or reading when the share or the file allows
 * no more. Long names the server gives no 8.3 name, as Samba gives none, get an alias the way Windows makes them,
 * unique in their directory in the order it lists them.
 */

#include "smbfs.h"
#include <base/string.h>
#include <fs/names.h>

#define ROOT_ID              1
#define BUCKETS              1024
#define CACHE_MS             2000
#define ACCESS_NONE          0x00000080u  ///< FILE_READ_ATTRIBUTES, which opening for a change of name or times needs.
#define ACCESS_ATTRIBUTES    0x00000180u
#define STATUS_CANNOT_DELETE 0xC0000121u

typedef struct
{
    fs_volume   base;
    smb_client *client;
    uint32_t    tree;
    char        label[64];
    smbfs_host  host;

    char    **paths;  ///< Of each id, from ROOT_ID: paths[id - 1].
    uint32_t *next;   ///< The hash chains, by id.
    uint32_t  count, capacity;
    uint32_t  buckets[BUCKETS];

    uint64_t  cached_directory;  ///< The id whose listing is kept, 0 for none.
    fs_entry *cached;
    uint32_t  cached_count;
    uint64_t  cached_at;
} smbfs_volume;

struct fs_dir
{
    smbfs_volume *volume;
    fs_entry     *entries;
    uint32_t      count, next;
};

struct fs_file
{
    smbfs_volume *volume;
    smb_fid       fid;
    bool          written;
};

fs_status smbfs_status(smb_status status)
{
    switch(status)
    {
        case SMB_STATUS_SUCCESS:
            return FS_OK;
        case SMB_STATUS_NO_SUCH_FILE:
        case SMB_STATUS_OBJECT_NAME_NOT_FOUND:
        case SMB_STATUS_OBJECT_PATH_NOT_FOUND:
        case SMB_STATUS_DELETE_PENDING:
            return FS_NOT_FOUND;
        case SMB_STATUS_OBJECT_NAME_COLLISION:
            return FS_EXISTS;
        case SMB_STATUS_ACCESS_DENIED:
        case STATUS_CANNOT_DELETE:
            return FS_READ_ONLY;
        case SMB_STATUS_DIRECTORY_NOT_EMPTY:
            return FS_NOT_EMPTY;
        case SMB_STATUS_DISK_FULL:
            return FS_NO_SPACE;
        case SMB_STATUS_NOT_A_DIRECTORY:
            return FS_NOT_DIRECTORY;
        case SMB_STATUS_FILE_IS_A_DIRECTORY:
            return FS_IS_DIRECTORY;
        case SMB_STATUS_OBJECT_NAME_INVALID:
            return FS_NAME_INVALID;
        case SMB_STATUS_SHARING_VIOLATION:
            return FS_SHARING_VIOLATION;
        case SMB_STATUS_FILE_LOCK_CONFLICT:
        case SMB_STATUS_LOCK_NOT_GRANTED:
        case SMB_STATUS_RANGE_NOT_LOCKED:
            return FS_LOCK_VIOLATION;
        case SMB_STATUS_NOT_SUPPORTED:
            return FS_UNSUPPORTED;
        case SMB_STATUS_CONNECTION_FAILED:
        case SMB_STATUS_NETWORK_NAME_DELETED:
        case SMB_STATUS_USER_SESSION_DELETED:
            return FS_NOT_READY;
        default:
            return FS_IO_ERROR;
    }
}

/// Times. FILETIME is UTC; DOS keeps local time.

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

void smbfs_time(const smbfs_host *host, uint64_t filetime, fs_time *time)
{
    base_memset(time, 0, sizeof(*time));

    if(filetime == 0) return;

    int64_t seconds = smb_filetime_to_unix(filetime);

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

uint64_t smbfs_filetime(const smbfs_host *host, const fs_time *time)
{
    if(!time || time->year == 0) return 0;

    int64_t seconds = days_from_date(time->year, time->month, time->day) * 86400 + time->hour * 3600 +
                      time->minute * 60 + time->second;

    if(host && host->from_local) seconds = host->from_local(seconds);

    return smb_unix_to_filetime(seconds) + (uint64_t)time->hundredths * 100000;
}

/// The numbers of paths.

static uint32_t hash(const char *path)
{
    uint32_t h = 2166136261u;

    for(; *path; path++) h = (h ^ (uint8_t)base_toupper(*path)) * 16777619u;

    return h % BUCKETS;
}

static const char *path_of(const smbfs_volume *v, uint64_t id)
{ return id >= ROOT_ID && id <= v->count ? v->paths[id - 1] : ""; }

/** The number of @p path, given one when it has none: 0 when there is no memory. */
static uint64_t intern(smbfs_volume *v, const char *path)
{
    uint32_t h = hash(path);

    // Names are compared without regard to case, as the share does.
    for(uint32_t id = v->buckets[h]; id; id = v->next[id - 1])
        if(!base_strcasecmp(v->paths[id - 1], path)) return id;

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

/** Writes the path of @p name in directory @p directory: false when it is too long. */
static bool join(const smbfs_volume *v, uint64_t directory, const char *name, char *out, size_t size)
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

/** The id of a path's parent directory. */
static uint64_t parent_of(smbfs_volume *v, uint64_t id)
{
    char        parent[SMB_PATH_MAX];
    const char *path = path_of(v, id);
    const char *cut  = base_strrchr(path, '\\');

    if(!cut) return ROOT_ID;

    size_t length = (size_t)(cut - path);

    if(length >= sizeof(parent)) return ROOT_ID;

    base_memcpy(parent, path, length);
    parent[length] = '\0';
    return intern(v, parent);
}

static void forget_listing(smbfs_volume *v)
{
    if(v->cached) v->host.free(v->cached);

    v->cached           = NULL;
    v->cached_directory = 0;
    v->cached_count     = 0;
}

static void entry_of(smbfs_volume *v, const smb_file_info *info, uint64_t id, uint64_t parent, uint64_t position,
                     fs_entry *e)
{
    base_memset(e, 0, sizeof(*e));
    base_strlcpy(e->name, info->name, sizeof(e->name));

    if(base_strlen(info->short_name) < sizeof(e->short_name))
        base_strlcpy(e->short_name, info->short_name, sizeof(e->short_name));

    e->attributes = (uint8_t)(info->attributes & (FS_ATTR_READ_ONLY | FS_ATTR_HIDDEN | FS_ATTR_SYSTEM |
                                                  FS_ATTR_DIRECTORY | FS_ATTR_ARCHIVE));
    e->size       = e->attributes & FS_ATTR_DIRECTORY ? 0 : info->size;
    e->id         = id;
    e->parent     = parent;
    e->position   = position;
    smbfs_time(&v->host, info->created, &e->created);
    smbfs_time(&v->host, info->written, &e->modified);
    smbfs_time(&v->host, info->accessed, &e->accessed);
}

/// Listing directories.

typedef struct
{
    smbfs_volume *volume;
    uint64_t      directory;
    fs_entry     *entries;
    uint32_t      count, capacity;
    bool          failed;
} listing;

static bool add_entry(void *context, const smb_file_info *info)
{
    listing      *l   = context;
    smbfs_volume *v   = l->volume;
    bool          dot = !base_strcmp(info->name, "."), dotdot = !base_strcmp(info->name, "..");

    // The root shows neither "." nor "..", as on DOS.
    if((dot || dotdot) && l->directory == ROOT_ID) return true;

    if(l->count == l->capacity)
    {
        uint32_t  capacity = l->capacity ? l->capacity * 2 : 64;
        fs_entry *entries  = v->host.allocate(capacity * sizeof(fs_entry));

        if(!entries)
        {
            l->failed = true;
            return false;
        }

        if(l->count) base_memcpy(entries, l->entries, l->count * sizeof(fs_entry));

        if(l->entries) v->host.free(l->entries);

        l->entries  = entries;
        l->capacity = capacity;
    }

    char     path[SMB_PATH_MAX];
    uint64_t id = dot ? l->directory : dotdot ? parent_of(v, l->directory) : 0;

    if(!id)
    {
        if(!join(v, l->directory, info->name, path, sizeof(path)) || (id = intern(v, path)) == 0)
        {
            l->failed = true;
            return false;
        }
    }

    entry_of(v, info, id, l->directory, l->count, &l->entries[l->count]);
    l->count++;
    return true;
}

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

/** Gives each long name without a short one an alias, as programs that only know 8.3 names need. */
static void make_aliases(smbfs_volume *v, fs_entry *entries, uint32_t count)
{
    const nls_codepage *codepage = v->base.device.codepage;
    taken_names         taken    = {v->host.allocate((count ? count : 1) * FS_SHORT_NAME), 0};

    if(!taken.names) return;

    // The names that are short already, given or valid as they are, come first: an alias must not take them.
    for(uint32_t i = 0; i < count; i++)
    {
        const char *shortname = entries[i].short_name[0] ? entries[i].short_name : entries[i].name;

        if((entries[i].short_name[0] || !fs_name_needs_long(entries[i].name, codepage)) &&
           fs_short_name_parse(shortname, codepage, taken.names[taken.count]))
            taken.count++;
    }

    for(uint32_t i = 0; i < count; i++)
    {
        fs_entry *e = &entries[i];

        if(e->short_name[0] || !base_strcmp(e->name, ".") || !base_strcmp(e->name, "..") ||
           !fs_name_needs_long(e->name, codepage))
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

static fs_status list(smbfs_volume *v, uint64_t directory, fs_entry **entries, uint32_t *count)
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

    smb_fid    fid;
    smb_status status = smb_create(v->client, v->tree, path_of(v, directory), SMB_ACCESS_READ, 0, SMB_FILE_OPEN,
                                   SMB_FILE_DIRECTORY_FILE, &fid, NULL);

    if(status != SMB_STATUS_SUCCESS) return smbfs_status(status);

    listing l = {v, directory, NULL, 0, 0, false};

    status = smb_list(v->client, v->tree, fid, "*", add_entry, &l);
    smb_close(v->client, v->tree, fid);

    if(status != SMB_STATUS_SUCCESS || l.failed)
    {
        if(l.entries) v->host.free(l.entries);

        return l.failed ? FS_NO_MEMORY : smbfs_status(status);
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

static fs_status smbfs_mount_device(const fs_device *device, fs_volume **volume)
{
    (void)device, (void)volume;
    return FS_NOT_FS;
}

static void smbfs_unmount(fs_volume *volume)
{
    smbfs_volume *v = (smbfs_volume *)volume;

    forget_listing(v);

    for(uint32_t i = 0; i < v->count; i++) v->host.free(v->paths[i]);

    if(v->paths) v->host.free(v->paths);

    if(v->next) v->host.free(v->next);

    if(v->host.unmounted) v->host.unmounted(v->host.context);

    v->host.free(v);
}

static fs_status smbfs_info(fs_volume *volume, fs_volume_info *info)
{
    smbfs_volume *v = (smbfs_volume *)volume;
    smb_fid       fid;
    smb_fs_info   fs;
    smb_status    status =
        smb_create(v->client, v->tree, "", SMB_ACCESS_READ, 0, SMB_FILE_OPEN, SMB_FILE_DIRECTORY_FILE, &fid, NULL);

    if(status == SMB_STATUS_SUCCESS)
    {
        status = smb_fs_query(v->client, v->tree, fid, &fs);
        smb_close(v->client, v->tree, fid);
    }

    if(status != SMB_STATUS_SUCCESS) return smbfs_status(status);

    uint64_t unit = (uint64_t)fs.sectors_per_unit * fs.bytes_per_sector;

    base_memset(info, 0, sizeof(*info));
    base_strlcpy(info->type, "SMB", sizeof(info->type));
    base_strlcpy(info->label, fs.label[0] ? fs.label : v->label, sizeof(info->label));
    info->serial        = fs.serial;
    info->cluster_size  = unit && unit <= 0x80000000u ? (uint32_t)unit : 4096;
    info->clusters      = fs.total_units;
    info->free_clusters = fs.free_units;
    return FS_OK;
}

static fs_status smbfs_root(fs_volume *volume, fs_entry *entry)
{
    (void)volume;
    base_memset(entry, 0, sizeof(*entry));
    entry->attributes = FS_ATTR_DIRECTORY;
    entry->id         = ROOT_ID;
    return FS_OK;
}

static fs_status smbfs_dir_open(fs_volume *volume, const fs_entry *directory, fs_dir **dir)
{
    smbfs_volume *v = (smbfs_volume *)volume;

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

static fs_status smbfs_dir_read(fs_dir *dir, fs_entry *entry)
{
    if(dir->next >= dir->count) return FS_END;

    *entry = dir->entries[dir->next++];
    return FS_OK;
}

static void smbfs_dir_close(fs_dir *dir)
{
    smbfs_volume *v = dir->volume;

    v->host.free(dir->entries);
    v->host.free(dir);
}

/**
 * Opens a file for @p access, letting the server's other opens do what @p share says. Writing the share refuses gets
 * reading, as DOS64 decides what a program may do with the file: its writes fail then.
 */
static fs_status open_file(smbfs_volume *v, const fs_entry *entry, uint32_t access, uint32_t share, fs_file **file)
{
    if(entry->attributes & FS_ATTR_DIRECTORY) return FS_IS_DIRECTORY;

    fs_file *f = v->host.allocate(sizeof(fs_file));

    if(!f) return FS_NO_MEMORY;

    smb_status status = smb_create_shared(v->client, v->tree, path_of(v, entry->id), access, share, 0, SMB_FILE_OPEN,
                                          SMB_FILE_NON_DIRECTORY_FILE, &f->fid, NULL);

    if(status == SMB_STATUS_ACCESS_DENIED && access != SMB_ACCESS_READ)
        status = smb_create_shared(v->client, v->tree, path_of(v, entry->id), SMB_ACCESS_READ, share, 0, SMB_FILE_OPEN,
                                   SMB_FILE_NON_DIRECTORY_FILE, &f->fid, NULL);

    if(status != SMB_STATUS_SUCCESS)
    {
        v->host.free(f);
        return smbfs_status(status);
    }

    f->volume  = v;
    f->written = false;
    *file      = f;
    return FS_OK;
}

/** An open of DOS64's own, as for its passwords: as much as the share gives, shared with every other open. */
static fs_status smbfs_file_open(fs_volume *volume, const fs_entry *entry, fs_file **file)
{
    return open_file((smbfs_volume *)volume, entry, SMB_ACCESS_READ | SMB_ACCESS_WRITE,
                     SMB_FILE_SHARE_READ | SMB_FILE_SHARE_WRITE | SMB_FILE_SHARE_DELETE, file);
}

/** A program's open: its access, and its sharing mode as the share access the server's other clients meet. */
static fs_status smbfs_file_open_shared(fs_volume *volume, const fs_entry *entry, unsigned access, unsigned sharing,
                                        fs_file **file)
{
    uint32_t wants =
        ((access & FS_OPEN_READ) ? SMB_ACCESS_READ : 0) | ((access & FS_OPEN_WRITE) ? SMB_ACCESS_WRITE : 0);
    uint32_t share =
        ((sharing & FS_SHARE_READ) ? SMB_FILE_SHARE_READ : 0) | ((sharing & FS_SHARE_WRITE) ? SMB_FILE_SHARE_WRITE : 0);

    return open_file((smbfs_volume *)volume, entry, wants ? wants : SMB_ACCESS_READ, share, file);
}

static fs_status smbfs_file_lock(fs_file *file, uint64_t start, uint64_t length, bool lock)
{ return smbfs_status(smb_lock(file->volume->client, file->volume->tree, file->fid, start, length, lock)); }

static fs_status smbfs_file_read(fs_file *file, uint64_t offset, void *buffer, size_t length, size_t *done)
{
    smbfs_volume *v   = file->volume;
    uint8_t      *out = buffer;

    *done = 0;

    while(*done < length)
    {
        size_t     got;
        smb_status status = smb_read(v->client, v->tree, file->fid, offset + *done, out + *done, length - *done, &got);

        if(status != SMB_STATUS_SUCCESS) return smbfs_status(status);

        if(got == 0) break;

        *done += got;
    }

    return FS_OK;
}

static fs_status smbfs_file_write(fs_file *file, uint64_t offset, const void *buffer, size_t length, size_t *done)
{
    smbfs_volume  *v  = file->volume;
    const uint8_t *in = buffer;

    *done = 0;

    while(*done < length)
    {
        size_t     put;
        smb_status status = smb_write(v->client, v->tree, file->fid, offset + *done, in + *done, length - *done, &put);

        if(status != SMB_STATUS_SUCCESS) return smbfs_status(status);

        if(put == 0) return FS_NO_SPACE;

        *done += put;
        file->written = true;
    }

    return FS_OK;
}

static fs_status smbfs_file_truncate(fs_file *file, uint64_t size)
{
    file->written = true;
    return smbfs_status(smb_set_size(file->volume->client, file->volume->tree, file->fid, size));
}

static fs_status smbfs_file_commit(fs_file *file)
{
    smbfs_volume *v = file->volume;

    // A handle that wrote nothing has nothing to commit, and servers refuse to flush one opened only to read.
    if(!file->written) return FS_OK;

    // Its size and time changed: the listing that holds it is stale, and another open looks the file up in it.
    forget_listing(v);

    smb_status status = smb_flush(v->client, v->tree, file->fid);

    return status == SMB_STATUS_SUCCESS ? FS_OK : smbfs_status(status);
}

static void smbfs_file_close(fs_file *file)
{
    smbfs_volume *v = file->volume;

    smb_close(v->client, v->tree, file->fid);

    // Its size and time changed: the listing that holds it is stale.
    if(file->written) forget_listing(v);

    v->host.free(file);
}

static fs_status smbfs_create(fs_volume *volume, const fs_entry *directory, const char *name, uint8_t attributes,
                              fs_entry *created)
{
    smbfs_volume *v = (smbfs_volume *)volume;
    char          path[SMB_PATH_MAX];

    if(!join(v, directory->id, name, path, sizeof(path))) return FS_NAME_INVALID;

    bool          folder  = attributes & FS_ATTR_DIRECTORY;
    uint32_t      windows = attributes & (FS_ATTR_READ_ONLY | FS_ATTR_HIDDEN | FS_ATTR_SYSTEM | FS_ATTR_ARCHIVE);
    smb_fid       fid;
    smb_file_info info;
    smb_status    status =
        smb_create(v->client, v->tree, path, SMB_ACCESS_READ | SMB_ACCESS_WRITE, windows ? windows : SMB_ATTR_NORMAL,
                   SMB_FILE_CREATE, folder ? SMB_FILE_DIRECTORY_FILE : SMB_FILE_NON_DIRECTORY_FILE, &fid, &info);

    forget_listing(v);

    if(status != SMB_STATUS_SUCCESS) return smbfs_status(status);

    smb_close(v->client, v->tree, fid);

    uint64_t id = intern(v, path);

    if(!id) return FS_NO_MEMORY;

    base_strlcpy(info.name, name, sizeof(info.name));
    info.short_name[0] = '\0';
    entry_of(v, &info, id, directory->id, 0, created);
    return FS_OK;
}

/** Opens @p entry to change it, without reading or writing its data. */
static smb_status open_for(smbfs_volume *v, const fs_entry *entry, uint32_t access, uint32_t options, smb_fid *fid)
{
    return smb_create(v->client, v->tree, path_of(v, entry->id), access, 0, SMB_FILE_OPEN,
                      options | (entry->attributes & FS_ATTR_DIRECTORY ? SMB_FILE_DIRECTORY_FILE : 0), fid, NULL);
}

static fs_status smbfs_remove(fs_volume *volume, const fs_entry *entry)
{
    smbfs_volume *v = (smbfs_volume *)volume;
    smb_fid       fid;
    smb_status    status = open_for(v, entry, SMB_ACCESS_DELETE | ACCESS_NONE, 0, &fid);

    forget_listing(v);

    if(status != SMB_STATUS_SUCCESS) return smbfs_status(status);

    // Marked, then gone when closed: a directory that is not empty refuses the mark.
    status = smb_set_delete(v->client, v->tree, fid);
    smb_close(v->client, v->tree, fid);
    return smbfs_status(status);
}

static fs_status smbfs_rename(fs_volume *volume, const fs_entry *entry, const fs_entry *directory, const char *name,
                              fs_entry *renamed)
{
    smbfs_volume *v = (smbfs_volume *)volume;
    char          path[SMB_PATH_MAX];

    if(!join(v, directory->id, name, path, sizeof(path))) return FS_NAME_INVALID;

    smb_fid    fid;
    smb_status status = open_for(v, entry, SMB_ACCESS_DELETE | ACCESS_NONE, 0, &fid);

    forget_listing(v);

    if(status != SMB_STATUS_SUCCESS) return smbfs_status(status);

    status = smb_rename(v->client, v->tree, fid, path, false);
    smb_close(v->client, v->tree, fid);

    if(status != SMB_STATUS_SUCCESS) return smbfs_status(status);

    uint64_t id = intern(v, path);

    if(!id) return FS_NO_MEMORY;

    *renamed = *entry;
    base_strlcpy(renamed->name, name, sizeof(renamed->name));
    renamed->short_name[0] = '\0';
    renamed->id            = id;
    renamed->parent        = directory->id;
    return FS_OK;
}

static fs_status set_basic(smbfs_volume *v, const fs_entry *entry, uint64_t created, uint64_t accessed,
                           uint64_t written, uint32_t attributes)
{
    smb_fid    fid;
    smb_status status = open_for(v, entry, ACCESS_ATTRIBUTES, 0, &fid);

    forget_listing(v);

    if(status != SMB_STATUS_SUCCESS) return smbfs_status(status);

    status = smb_set_basic(v->client, v->tree, fid, created, accessed, written, attributes);
    smb_close(v->client, v->tree, fid);
    return smbfs_status(status);
}

static fs_status smbfs_set_attributes(fs_volume *volume, const fs_entry *entry, uint8_t attributes)
{
    uint32_t windows = attributes & (FS_ATTR_READ_ONLY | FS_ATTR_HIDDEN | FS_ATTR_SYSTEM | FS_ATTR_ARCHIVE);

    // No attribute at all is NORMAL, as 0 would leave them as they are.
    if(entry->attributes & FS_ATTR_DIRECTORY)
        windows |= SMB_ATTR_DIRECTORY;
    else if(!windows)
        windows = SMB_ATTR_NORMAL;

    return set_basic((smbfs_volume *)volume, entry, 0, 0, 0, windows);
}

static fs_status smbfs_set_times(fs_volume *volume, const fs_entry *entry, const fs_time *created,
                                 const fs_time *modified, const fs_time *accessed)
{
    smbfs_volume *v = (smbfs_volume *)volume;

    return set_basic(v, entry, smbfs_filetime(&v->host, created), smbfs_filetime(&v->host, accessed),
                     smbfs_filetime(&v->host, modified), 0);
}

static fs_status smbfs_flush(fs_volume *volume)
{
    (void)volume;
    return FS_OK;
}

const fs_driver smbfs_driver = {
    .name           = "SMB",
    .mount          = smbfs_mount_device,
    .unmount        = smbfs_unmount,
    .info           = smbfs_info,
    .root           = smbfs_root,
    .dir_open       = smbfs_dir_open,
    .dir_read       = smbfs_dir_read,
    .dir_close      = smbfs_dir_close,
    .file_open      = smbfs_file_open,
    .file_read      = smbfs_file_read,
    .file_write     = smbfs_file_write,
    .file_truncate  = smbfs_file_truncate,
    .file_close     = smbfs_file_close,
    .create         = smbfs_create,
    .remove         = smbfs_remove,
    .rename         = smbfs_rename,
    .set_attributes = smbfs_set_attributes,
    .set_times      = smbfs_set_times,
    .flush          = smbfs_flush,

    .file_open_shared = smbfs_file_open_shared,
    .file_lock        = smbfs_file_lock,
    .file_commit      = smbfs_file_commit,
};

fs_status smbfs_mount(smb_client *client, uint32_t tree, const char *label, const smbfs_host *host, fs_volume **volume)
{
    smbfs_volume *v = host->allocate(sizeof(smbfs_volume));

    if(!v) return FS_NO_MEMORY;

    base_memset(v, 0, sizeof(*v));
    v->base.driver          = &smbfs_driver;
    v->base.device.allocate = host->allocate;
    v->base.device.free     = host->free;
    v->client               = client;
    v->tree                 = tree;
    v->host                 = *host;
    base_strlcpy(v->label, label, sizeof(v->label));

    // Short names are matched in a code page, 437 until the system's is set (D052).
    fs_set_codepage(&v->base, NULL);

    if(intern(v, "") != ROOT_ID)
    {
        host->free(v);
        return FS_NO_MEMORY;
    }

    *volume = &v->base;
    return FS_OK;
}