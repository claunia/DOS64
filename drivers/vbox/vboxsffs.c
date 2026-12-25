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
 * @file vboxsffs.c
 * @brief A VirtualBox shared folder as a DOS64 volume: lib/fs's driver interface on the shared folders service, for
 * drivers/fs's adapter (D400).
 *
 * lib/fs names entries by numbers, and the service names objects by their paths: the volume gives each path it meets a
 * number and keeps the path of each, as the host spells it. The folder is mapped with regard to case, so the host is
 * never asked to guess a name's case: names are found in the directories' listings without regard to case, as DOS
 * finds them, and sent as listed. A directory's listing is kept for two seconds, until something is changed through
 * the volume. Long names get 8.3 aliases, unique in their directory in the order the host lists them: a Windows
 * host's own 8.3 names where it gives them, else made as Windows makes them; a name DOS cannot take (a Unix host's
 * names with \ : * ? " < > |, a control character, or a trailing dot or blank) is shown by its alias alone.
 *
 * Attributes are IPRT's mode's DOS part, which every host fills (a Unix host from the permissions and the type); the
 * read-only attribute set or cleared changes the Unix write permissions too. Times are UTC nanoseconds, shown in the
 * local time DOS keeps. A program's sharing mode is the service's deny flags, which a Windows host enforces, and its
 * locks are the service's, which the host takes as its own file locks.
 */

#include "vboxsffs.h"

#include <base/string.h>
#include <dos64/ifs.h>
#include <fs/names.h>

#define ROOT_ID     1
#define BUCKETS     1024
#define CACHE_MS    2000
#define LIST_BUFFER 16384  ///< Bytes of listing asked for at a time.

#define ERROR_FILENAME_EXCED_RANGE 206  ///< OS/2's, for a name longer than the host takes.

#define DOS_ATTRIBUTES (FS_ATTR_READ_ONLY | FS_ATTR_HIDDEN | FS_ATTR_SYSTEM | FS_ATTR_DIRECTORY | FS_ATTR_ARCHIVE)

typedef struct
{
    fs_volume     base;
    shfl_client  *client;
    uint32_t      root;
    char          label[64];
    char          prefix[SHFL_PATH_MAX];  ///< The drive's root below the folder, '\' between names; "".
    vboxsffs_host host;

    char    **paths;  ///< Of each id, from ROOT_ID: paths[id - 1], relative to the drive's root.
    uint32_t *next;   ///< The hash chains, by id.
    uint32_t  count, capacity;
    uint32_t  buckets[BUCKETS];

    uint64_t  cached_directory;  ///< The id whose listing is kept, 0 for none.
    fs_entry *cached;
    uint32_t  cached_count;
    uint64_t  cached_at;
} vbox_volume;

struct fs_dir
{
    vbox_volume *volume;
    fs_entry    *entries;
    uint32_t     count, next;
};

struct fs_file
{
    vbox_volume     *volume;
    uint64_t         handle;
    bool             written;
    shfl_object_info info;  ///< As the open found it; its size as the writes left it.
};

/** The DOS error of the last call that lib/fs has no status for. */
static int last_error;

int vboxsffs_take_error(void)
{
    int error = last_error;

    last_error = 0;
    return error;
}

fs_status vboxsffs_status(int32_t rc)
{
    if(rc >= 0) return FS_OK;

    switch(rc)
    {
        case VERR_FILE_NOT_FOUND:
        case VERR_PATH_NOT_FOUND:
        case VERR_NOT_FOUND:
            return FS_NOT_FOUND;
        case VERR_ALREADY_EXISTS:
            return FS_EXISTS;
        case VERR_ACCESS_DENIED:
        case VERR_PERMISSION_DENIED:
        case VERR_WRITE_PROTECT:
            return FS_READ_ONLY;
        case VERR_DIR_NOT_EMPTY:
        case VERR_CANT_DELETE_DIR:
            return FS_NOT_EMPTY;
        case VERR_DISK_FULL:
        case VERR_FILE_TOO_BIG:
            return FS_NO_SPACE;
        case VERR_NOT_A_DIRECTORY:
            return FS_NOT_DIRECTORY;
        case VERR_IS_A_DIRECTORY:
            return FS_IS_DIRECTORY;
        case VERR_INVALID_NAME:
            return FS_NAME_INVALID;
        case VERR_FILENAME_TOO_LONG:
            last_error = ERROR_FILENAME_EXCED_RANGE;
            return FS_NAME_INVALID;
        case VERR_SHARING_VIOLATION:
            return FS_SHARING_VIOLATION;
        case VERR_FILE_LOCK_FAILED:
        case VERR_FILE_LOCK_VIOLATION:
        case VERR_FILE_NOT_LOCKED:
            return FS_LOCK_VIOLATION;
        case VERR_NOT_SUPPORTED:
        case VERR_NOT_IMPLEMENTED:
            return FS_UNSUPPORTED;
        case VERR_NO_MEMORY:
            return FS_NO_MEMORY;
        case VERR_TOO_MANY_OPEN_FILES:
            last_error = ERROR_TOO_MANY_OPEN_FILES;
            return FS_IO_ERROR;
        case VERR_NOT_SAME_DEVICE:
            last_error = ERROR_NOT_SAME_DEVICE;
            return FS_IO_ERROR;
        default:
            return FS_IO_ERROR;
    }
}

static void refused(const vbox_volume *v, const char *what, const char *path, int32_t rc)
{
    if(v->host.refused) v->host.refused(v->host.context, what, path, rc);
}

/** What an open or a create that opened nothing tells by its result. */
static fs_status create_status(int32_t rc, const shfl_create_parms *parms)
{
    if(rc < 0) return vboxsffs_status(rc);

    switch(parms->result)
    {
        case SHFL_PATH_NOT_FOUND:
        case SHFL_FILE_NOT_FOUND:
            return FS_NOT_FOUND;
        case SHFL_FILE_EXISTS:
            return FS_EXISTS;
        default:
            return FS_IO_ERROR;
    }
}

/// Times: UTC nanoseconds; DOS keeps local time.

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

static void time_of(const vbox_volume *v, int64_t nanoseconds, fs_time *time)
{
    base_memset(time, 0, sizeof(*time));

    if(!nanoseconds) return;

    int64_t seconds = nanoseconds >= 0 ? nanoseconds / 1000000000 : (nanoseconds - 999999999) / 1000000000;
    int64_t rest_ns = nanoseconds - seconds * 1000000000;

    if(v->host.to_local) seconds = v->host.to_local(seconds);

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
    time->hundredths = (uint8_t)(rest_ns / 10000000);
}

/** A local time as UTC nanoseconds; 0, which leaves the host's as it is, when there is none. */
static int64_t nanoseconds_of(const vbox_volume *v, const fs_time *time)
{
    if(!time || time->year == 0) return 0;

    int64_t seconds = days_from_date(time->year, time->month, time->day) * 86400 + time->hour * 3600 +
                      time->minute * 60 + time->second;

    if(v->host.from_local) seconds = v->host.from_local(seconds);

    return seconds * 1000000000 + (int64_t)time->hundredths * 10000000;
}

/// The numbers of paths, relative to the drive's root, as the host spells them.

static uint32_t hash(const char *path)
{
    uint32_t h = 2166136261u;

    for(; *path; path++) h = (h ^ (uint8_t)*path) * 16777619u;

    return h % BUCKETS;
}

static const char *path_of(const vbox_volume *v, uint64_t id)
{ return id >= ROOT_ID && id <= v->count ? v->paths[id - 1] : ""; }

/** The number of @p path, given one when it has none: 0 when there is no memory. */
static uint64_t intern(vbox_volume *v, const char *path)
{
    uint32_t h = hash(path);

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

/** Writes the path of @p name in directory @p directory: false when it is too long. */
static bool join(const vbox_volume *v, uint64_t directory, const char *name, char *out, size_t size)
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

/** The path the host takes for @p relative: "\" and the drive's root below the folder before it. */
static bool host_path(const vbox_volume *v, const char *relative, char *out, size_t size)
{
    base_strlcpy(out, "\\", size);
    base_strlcat(out, v->prefix, size);

    if(v->prefix[0] && relative[0]) base_strlcat(out, "\\", size);

    return base_strlcat(out, relative, size) < size;
}

static bool host_path_of(const vbox_volume *v, uint64_t id, char *out, size_t size)
{ return host_path(v, path_of(v, id), out, size); }

static uint64_t parent_of(vbox_volume *v, uint64_t id)
{
    char        parent[SHFL_PATH_MAX];
    const char *path = path_of(v, id);
    const char *cut  = base_strrchr(path, '\\');

    if(!cut) return ROOT_ID;

    size_t length = (size_t)(cut - path);

    if(length >= sizeof(parent)) return ROOT_ID;

    base_memcpy(parent, path, length);
    parent[length] = '\0';
    return intern(v, parent);
}

static void forget_listing(vbox_volume *v)
{
    if(v->cached) v->host.free(v->cached);

    v->cached           = NULL;
    v->cached_directory = 0;
    v->cached_count     = 0;
}

/** The DOS attributes of an IPRT mode. */
static uint8_t attributes_of(uint32_t mode)
{
    uint8_t attributes = (uint8_t)((mode & SHFL_DOS_MASK) >> SHFL_DOS_SHIFT) & DOS_ATTRIBUTES;
    bool    directory  = (mode & SHFL_TYPE_MASK) == SHFL_TYPE_DIRECTORY;

    if(!(mode & SHFL_DOS_MASK))
    {
        // A host that gave no DOS part: the type and the permissions tell what they can.
        if(!directory) attributes |= FS_ATTR_ARCHIVE;

        if((mode & SHFL_UNIX_MASK) && !(mode & SHFL_UNIX_WRITE)) attributes |= FS_ATTR_READ_ONLY;
    }

    if(directory)
        attributes |= FS_ATTR_DIRECTORY;
    else
        attributes &= (uint8_t)~FS_ATTR_DIRECTORY;

    return attributes;
}

static void entry_of(const vbox_volume *v, const shfl_object_info *info, uint64_t id, uint64_t parent,
                     uint64_t position, fs_entry *e)
{
    base_memset(e, 0, sizeof(*e));
    e->attributes = attributes_of(info->mode);
    e->size       = e->attributes & FS_ATTR_DIRECTORY || info->size < 0 ? 0 : (uint64_t)info->size;
    e->id         = id;
    e->parent     = parent;
    e->position   = position;
    time_of(v, info->modification_time, &e->modified);
    time_of(v, info->access_time, &e->accessed);
    time_of(v, info->birth_time ? info->birth_time : info->modification_time, &e->created);
}

/** Whether DOS can take @p name as a long name: no control character, none of \ : * ? " < > |, no end in . or a blank.
 */
static bool dos_name(const char *name)
{
    size_t length = base_strlen(name);

    if(!length || name[length - 1] == '.' || name[length - 1] == ' ') return false;

    for(const uint8_t *p = (const uint8_t *)name; *p; p++)
        if(*p < 0x20 || base_strchr("\\:*?\"<>|/", *p)) return false;

    return true;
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

/** A Windows host's 8.3 name, UTF-16, as UTF-8 in @p out: false when it has none or it is not one in the code page. */
static bool host_short_name(const vbox_volume *v, const shfl_dir_info *d, char *out, size_t size)
{
    size_t   at = 0;
    uint8_t  parsed[FS_SHORT_NAME];
    uint16_t length;

    base_memcpy(&length, &d->short_length, sizeof(length));

    if(!length || length > 12) return false;

    for(uint16_t i = 0; i < length; i++)
    {
        uint16_t unit;
        char     bytes[4];

        base_memcpy(&unit, &d->short_name[i], sizeof(unit));

        if(unit >= 0xD800 && unit < 0xE000) return false;

        size_t count = nls_utf8_encode(unit, bytes);

        if(at + count >= size) return false;

        base_memcpy(out + at, bytes, count);
        at += count;
    }

    out[at] = 0;
    return fs_short_name_parse(out, v->base.device.codepage, parsed);
}

/**
 * Gives the entries their aliases: the names that are 8.3 names in upper case already are their own, then the host's
 * 8.3 names, then the others are given theirs in the directory's order; a name DOS cannot take becomes its alias.
 * @p usable says which names DOS can take; @p given holds the host's 8.3 names ("" for none).
 */
static void make_aliases(vbox_volume *v, fs_entry *entries, uint32_t count, const bool *usable,
                         char (*given)[FS_SHORT_UTF8])
{
    const nls_codepage *codepage = v->base.device.codepage;
    taken_names         taken    = {v->host.allocate((count ? count : 1) * FS_SHORT_NAME), 0};

    if(!taken.names) return;

    for(uint32_t i = 0; i < count; i++)
    {
        fs_entry *e = &entries[i];

        uint8_t parsed[FS_SHORT_NAME];

        if(usable[i] && !fs_name_needs_long(e->name, codepage) && fs_short_name_parse(e->name, codepage, parsed))
            base_memcpy(taken.names[taken.count++], parsed, FS_SHORT_NAME);
        else if(given[i][0] && fs_short_name_parse(given[i], codepage, parsed) && !name_taken(&taken, parsed))
        {
            base_strlcpy(e->short_name, given[i], sizeof(e->short_name));
            base_memcpy(taken.names[taken.count++], parsed, FS_SHORT_NAME);
        }
    }

    for(uint32_t i = 0; i < count; i++)
    {
        fs_entry *e = &entries[i];
        uint8_t   alias[FS_SHORT_NAME];

        if(!base_strcmp(e->name, ".") || !base_strcmp(e->name, "..")) continue;

        if(!e->short_name[0] && (!usable[i] || fs_name_needs_long(e->name, codepage)))
        {
            // A name that is 8.3 but for its case is its own short name, in upper case, when nothing has it.
            bool own = usable[i] && fs_short_name_parse(e->name, codepage, alias) && !name_taken(&taken, alias);

            if(own || fs_alias_make(e->name, codepage, name_taken, &taken, alias))
            {
                fs_short_name_format(alias, codepage, e->short_name, sizeof(e->short_name));
                base_memcpy(taken.names[taken.count++], alias, FS_SHORT_NAME);
            }
        }

        // A name DOS cannot take is shown by its alias alone.
        if(!usable[i])
        {
            base_strlcpy(e->name, e->short_name[0] ? e->short_name : "_", sizeof(e->name));
            e->short_name[0] = '\0';
        }
    }

    v->host.free(taken.names);
}

typedef struct
{
    fs_entry *entries;
    bool     *usable;
    char (*given)[FS_SHORT_UTF8];
    uint32_t count, capacity;
} listing;

static void listing_free(vbox_volume *v, listing *l)
{
    if(l->entries) v->host.free(l->entries);

    if(l->usable) v->host.free(l->usable);

    if(l->given) v->host.free(l->given);
}

static bool listing_grow(vbox_volume *v, listing *l)
{
    if(l->count < l->capacity) return true;

    uint32_t  capacity           = l->capacity ? l->capacity * 2 : 64;
    fs_entry *entries            = v->host.allocate(capacity * sizeof(fs_entry));
    bool     *usable             = v->host.allocate(capacity * sizeof(bool));
    char (*given)[FS_SHORT_UTF8] = v->host.allocate(capacity * FS_SHORT_UTF8);

    if(!entries || !usable || !given)
    {
        if(entries) v->host.free(entries);

        if(usable) v->host.free(usable);

        if(given) v->host.free(given);

        return false;
    }

    if(l->count)
    {
        base_memcpy(entries, l->entries, l->count * sizeof(fs_entry));
        base_memcpy(usable, l->usable, l->count * sizeof(bool));
        base_memcpy(given, l->given, (size_t)l->count * FS_SHORT_UTF8);
    }

    listing_free(v, l);
    l->entries  = entries;
    l->usable   = usable;
    l->given    = given;
    l->capacity = capacity;
    return true;
}

/** Adds one SHFLDIRINFO of the host's, @p name its name: false when there is no memory. */
static bool add_entry(vbox_volume *v, listing *l, uint64_t directory, const shfl_dir_info *d, const char *name)
{
    bool dot = !base_strcmp(name, "."), dotdot = !base_strcmp(name, "..");

    // The root shows neither "." nor "..", as on DOS.
    if((dot || dotdot) && directory == ROOT_ID) return true;

    if(!listing_grow(v, l)) return false;

    char     path[SHFL_PATH_MAX];
    uint64_t id = dot ? directory : dotdot ? parent_of(v, directory) : 0;

    if(!id)
    {
        // A path too long for the service is left out.
        if(!join(v, directory, name, path, sizeof(path))) return true;

        if((id = intern(v, path)) == 0) return false;
    }

    shfl_object_info info;

    base_memcpy(&info, &d->info, sizeof(info));

    fs_entry *e = &l->entries[l->count];

    entry_of(v, &info, id, directory, l->count, e);
    base_strlcpy(e->name, name, sizeof(e->name));
    l->usable[l->count]   = dot || dotdot || (dos_name(name) && base_strlen(name) < FS_NAME_MAX);
    l->given[l->count][0] = 0;

    if(!dot && !dotdot) host_short_name(v, d, l->given[l->count], FS_SHORT_UTF8);

    l->count++;
    return true;
}

/** Reads the host's listing of the open directory @p handle into @p l. */
static fs_status read_listing(vbox_volume *v, uint64_t directory, uint64_t handle, listing *l)
{
    uint8_t *buffer = v->host.allocate(LIST_BUFFER);

    if(!buffer) return FS_NO_MEMORY;

    fs_status status = FS_OK;
    bool      more   = true;
    uint32_t  calls  = 0;

    while(more && status == FS_OK)
    {
        uint32_t length = LIST_BUFFER, count = 0;
        int32_t  rc = shfl_list(v->client, v->root, handle, SHFL_LIST_NONE, buffer, &length, &count, &more);

        if(rc == VERR_NO_MORE_FILES) break;

        if(rc < 0)
        {
            refused(v, "listing", path_of(v, directory), rc);
            status = vboxsffs_status(rc);
            break;
        }

        // Each SHFLDIRINFO is its fixed part, then its name's buffer.
        size_t at = 0;

        for(uint32_t i = 0; i < count && status == FS_OK; i++)
        {
            shfl_dir_info d;

            if(at + sizeof(d) > length) break;

            base_memcpy(&d, buffer + at, sizeof(d));

            size_t name_size = d.name.size, name_length = d.name.length;

            if(at + sizeof(d) + name_size > length || name_length >= name_size || name_length >= FS_NAME_MAX) break;

            char name[FS_NAME_MAX];

            base_memcpy(name, buffer + at + sizeof(d), name_length);
            name[name_length] = 0;

            if(name_length && !add_entry(v, l, directory, &d, name)) status = FS_NO_MEMORY;

            at += sizeof(d) + name_size;
        }

        // A host that keeps saying there is more but gives nothing would never end.
        if(!count || ++calls > 100000) break;
    }

    v->host.free(buffer);
    return status;
}

static fs_status list(vbox_volume *v, uint64_t directory, fs_entry **entries, uint32_t *count)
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

    char              path[SHFL_PATH_MAX];
    shfl_create_parms parms;

    if(!host_path_of(v, directory, path, sizeof(path))) return FS_NAME_INVALID;

    base_memset(&parms, 0, sizeof(parms));
    parms.flags = SHFL_CF_DIRECTORY | SHFL_CF_ACT_OPEN_IF_EXISTS | SHFL_CF_ACT_FAIL_IF_NEW | SHFL_CF_ACCESS_READ;

    int32_t rc = shfl_create(v->client, v->root, path, &parms);

    if(rc < 0 || parms.handle == SHFL_HANDLE_NIL)
    {
        refused(v, "opening the directory", path, rc < 0 ? rc : -(int32_t)parms.result);
        return create_status(rc, &parms);
    }

    listing   l      = {0};
    fs_status status = read_listing(v, directory, parms.handle, &l);

    shfl_close(v->client, v->root, parms.handle);

    if(status != FS_OK)
    {
        listing_free(v, &l);
        return status;
    }

    make_aliases(v, l.entries, l.count, l.usable, l.given);

    if(!l.entries) l.entries = v->host.allocate(sizeof(fs_entry));

    if(!l.entries)
    {
        listing_free(v, &l);
        return FS_NO_MEMORY;
    }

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

    *entries  = l.entries;
    *count    = l.count;
    l.entries = NULL;
    listing_free(v, &l);
    return FS_OK;
}

/// The driver.

static fs_status vboxsffs_mount_device(const fs_device *device, fs_volume **volume)
{
    (void)device, (void)volume;
    return FS_NOT_FS;
}

static void vboxsffs_unmount(fs_volume *volume)
{
    vbox_volume *v = (vbox_volume *)volume;

    forget_listing(v);

    for(uint32_t i = 0; i < v->count; i++) v->host.free(v->paths[i]);

    if(v->paths) v->host.free(v->paths);

    if(v->next) v->host.free(v->next);

    if(v->host.unmounted) v->host.unmounted(v->host.context);

    v->host.free(v);
}

/** Opens @p id for its attributes alone, to read or change them: its handle, or SHFL_HANDLE_NIL with @p status. */
static uint64_t open_attributes(vbox_volume *v, uint64_t id, bool directory, shfl_create_parms *parms,
                                fs_status *status)
{
    char path[SHFL_PATH_MAX];

    if(!host_path_of(v, id, path, sizeof(path)))
    {
        *status = FS_NAME_INVALID;
        return SHFL_HANDLE_NIL;
    }

    base_memset(parms, 0, sizeof(*parms));
    parms->flags = SHFL_CF_ACT_OPEN_IF_EXISTS | SHFL_CF_ACT_FAIL_IF_NEW | SHFL_CF_ACCESS_ATTR_READ |
                   SHFL_CF_ACCESS_ATTR_WRITE | (directory ? SHFL_CF_DIRECTORY : 0);

    int32_t rc = shfl_create(v->client, v->root, path, parms);

    if(rc < 0 || parms->handle == SHFL_HANDLE_NIL)
    {
        *status = create_status(rc, parms);
        return SHFL_HANDLE_NIL;
    }

    *status = FS_OK;
    return parms->handle;
}

static fs_status vboxsffs_info(fs_volume *volume, fs_volume_info *info)
{
    vbox_volume      *v = (vbox_volume *)volume;
    shfl_create_parms parms;
    fs_status         status;
    uint64_t          handle = open_attributes(v, ROOT_ID, true, &parms, &status);

    if(handle == SHFL_HANDLE_NIL) return status;

    shfl_volume_info vol;
    uint32_t         length = sizeof(vol);

    base_memset(&vol, 0, sizeof(vol));

    int32_t rc = shfl_information(v->client, v->root, handle, SHFL_INFO_GET | SHFL_INFO_VOLUME, &vol, &length);

    shfl_close(v->client, v->root, handle);

    if(rc < 0) return vboxsffs_status(rc);

    uint32_t unit = vol.bytes_per_unit && vol.bytes_per_unit <= 0x80000000u ? vol.bytes_per_unit : 4096;

    base_memset(info, 0, sizeof(*info));
    base_strlcpy(info->type, "VBOXSF", sizeof(info->type));
    base_strlcpy(info->label, v->label, sizeof(info->label));
    info->serial        = vol.serial;
    info->cluster_size  = unit;
    info->clusters      = vol.total_bytes > 0 ? (uint64_t)vol.total_bytes / unit : 0;
    info->free_clusters = vol.available_bytes > 0 ? (uint64_t)vol.available_bytes / unit : 0;
    return FS_OK;
}

static fs_status vboxsffs_root(fs_volume *volume, fs_entry *entry)
{
    (void)volume;
    base_memset(entry, 0, sizeof(*entry));
    entry->attributes = FS_ATTR_DIRECTORY;
    entry->id         = ROOT_ID;
    return FS_OK;
}

static fs_status vboxsffs_dir_open(fs_volume *volume, const fs_entry *directory, fs_dir **dir)
{
    vbox_volume *v = (vbox_volume *)volume;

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

static fs_status vboxsffs_dir_read(fs_dir *dir, fs_entry *entry)
{
    if(dir->next >= dir->count) return FS_END;

    *entry = dir->entries[dir->next++];
    return FS_OK;
}

static void vboxsffs_dir_close(fs_dir *dir)
{
    vbox_volume *v = dir->volume;

    v->host.free(dir->entries);
    v->host.free(dir);
}

/**
 * Opens a file for @p access (SHFL_CF_ACCESS_*), denying others what @p deny says. Writing the host refuses gets
 * reading, as DOS64 decides what a program may do with the file: its writes fail then.
 */
static fs_status open_file(vbox_volume *v, const fs_entry *entry, uint32_t access, uint32_t deny, fs_file **file)
{
    if(entry->attributes & FS_ATTR_DIRECTORY) return FS_IS_DIRECTORY;

    char path[SHFL_PATH_MAX];

    if(!host_path_of(v, entry->id, path, sizeof(path))) return FS_NAME_INVALID;

    fs_file *f = v->host.allocate(sizeof(fs_file));

    if(!f) return FS_NO_MEMORY;

    shfl_create_parms parms;

    base_memset(&parms, 0, sizeof(parms));
    parms.flags = SHFL_CF_ACT_OPEN_IF_EXISTS | SHFL_CF_ACT_FAIL_IF_NEW | access | deny;

    int32_t rc = shfl_create(v->client, v->root, path, &parms);

    if((rc == VERR_ACCESS_DENIED || rc == VERR_WRITE_PROTECT || rc == VERR_PERMISSION_DENIED) &&
       access != SHFL_CF_ACCESS_READ)
    {
        base_memset(&parms, 0, sizeof(parms));
        parms.flags = SHFL_CF_ACT_OPEN_IF_EXISTS | SHFL_CF_ACT_FAIL_IF_NEW | SHFL_CF_ACCESS_READ | deny;
        rc          = shfl_create(v->client, v->root, path, &parms);
    }

    if(rc < 0 || parms.handle == SHFL_HANDLE_NIL)
    {
        v->host.free(f);
        return create_status(rc, &parms);
    }

    f->volume  = v;
    f->handle  = parms.handle;
    f->written = false;
    f->info    = parms.info;
    *file      = f;
    return FS_OK;
}

/** An open of DOS64's own: reading and writing where the host allows it, denying nothing. */
static fs_status vboxsffs_file_open(fs_volume *volume, const fs_entry *entry, fs_file **file)
{ return open_file((vbox_volume *)volume, entry, SHFL_CF_ACCESS_READWRITE, 0, file); }

/** A program's open: its access, and its sharing mode as the deny flags the host's other users meet. */
static fs_status vboxsffs_file_open_shared(fs_volume *volume, const fs_entry *entry, unsigned access, unsigned sharing,
                                           fs_file **file)
{
    uint32_t wants =
        ((access & FS_OPEN_READ) ? SHFL_CF_ACCESS_READ : 0) | ((access & FS_OPEN_WRITE) ? SHFL_CF_ACCESS_WRITE : 0);
    uint32_t deny = ((sharing & FS_SHARE_READ) ? 0 : SHFL_CF_ACCESS_DENYREAD) |
                    ((sharing & FS_SHARE_WRITE) ? 0 : SHFL_CF_ACCESS_DENYWRITE);

    return open_file((vbox_volume *)volume, entry, wants ? wants : SHFL_CF_ACCESS_READ, deny, file);
}

static fs_status vboxsffs_file_lock(fs_file *file, uint64_t start, uint64_t length, bool lock)
{
    vbox_volume *v  = file->volume;
    int32_t      rc = shfl_lock(v->client, v->root, file->handle, start, length,
                                lock ? SHFL_LOCK_EXCLUSIVE | SHFL_LOCK_NOWAIT | SHFL_LOCK_PARTIAL : SHFL_LOCK_CANCEL);

    // A host that keeps no locks leaves DOS64's own.
    if(rc == VERR_NOT_IMPLEMENTED || rc == VERR_NOT_SUPPORTED) return FS_OK;

    return vboxsffs_status(rc);
}

static uint32_t chunk_of(const vbox_volume *v, size_t remaining)
{
    size_t capacity = hgcm_capacity(v->client->link);

    capacity &= ~(size_t)(VMMDEV_PAGE_SIZE - 1);

    if(!capacity) capacity = VMMDEV_PAGE_SIZE;

    return (uint32_t)(remaining < capacity ? remaining : capacity);
}

static fs_status vboxsffs_file_read(fs_file *file, uint64_t offset, void *buffer, size_t length, size_t *done)
{
    vbox_volume *v   = file->volume;
    uint8_t     *out = buffer;

    *done = 0;

    while(*done < length)
    {
        uint32_t asked = chunk_of(v, length - *done), got = asked;
        int32_t  rc = shfl_read(v->client, v->root, file->handle, offset + *done, out + *done, &got);

        if(rc < 0) return vboxsffs_status(rc);

        *done += got;

        if(got < asked) break;
    }

    return FS_OK;
}

static fs_status vboxsffs_file_write(fs_file *file, uint64_t offset, const void *buffer, size_t length, size_t *done)
{
    vbox_volume   *v  = file->volume;
    const uint8_t *in = buffer;

    *done = 0;

    while(*done < length)
    {
        uint32_t put = chunk_of(v, length - *done);
        int32_t  rc  = shfl_write(v->client, v->root, file->handle, offset + *done, in + *done, &put);

        file->written = true;

        if(rc < 0) return vboxsffs_status(rc);

        if(put == 0) return FS_NO_SPACE;

        *done += put;

        if((int64_t)(offset + *done) > file->info.size) file->info.size = (int64_t)(offset + *done);
    }

    return FS_OK;
}

static fs_status vboxsffs_file_truncate(fs_file *file, uint64_t size)
{
    vbox_volume     *v = file->volume;
    shfl_object_info info;
    uint32_t         length = sizeof(info);

    base_memset(&info, 0, sizeof(info));
    info.size     = (int64_t)size;
    file->written = true;

    int32_t rc = shfl_information(v->client, v->root, file->handle, SHFL_INFO_SET | SHFL_INFO_SIZE, &info, &length);

    if(rc >= 0) file->info.size = (int64_t)size;

    return vboxsffs_status(rc);
}

static void vboxsffs_file_close(fs_file *file)
{
    vbox_volume *v = file->volume;

    shfl_close(v->client, v->root, file->handle);

    // Its size and time changed: the listing that holds it is stale.
    if(file->written) forget_listing(v);

    v->host.free(file);
}

int vboxsffs_commit(fs_file *file)
{
    vbox_volume *v  = file->volume;
    int32_t      rc = shfl_flush(v->client, v->root, file->handle);

    // A host that cannot flush has nothing kept to write.
    return rc >= 0 || rc == VERR_NOT_IMPLEMENTED || rc == VERR_NOT_SUPPORTED ? 0 : ERROR_GEN_FAILURE;
}

void vboxsffs_attributes(fs_file *file, uint64_t *size, fs_time *created, fs_time *modified, fs_time *accessed)
{
    const vbox_volume      *v    = file->volume;
    const shfl_object_info *info = &file->info;

    *size = info->size > 0 ? (uint64_t)info->size : 0;
    time_of(v, info->birth_time ? info->birth_time : info->modification_time, created);
    time_of(v, info->modification_time, modified);
    time_of(v, info->access_time, accessed);
}

/** The Unix permissions an object gets with DOS's @p attributes, from the ones it has, @p mode. */
static uint32_t permissions_of(uint32_t mode, uint8_t attributes, bool directory)
{
    uint32_t unix_mode = mode & SHFL_UNIX_MASK;

    if(!unix_mode) unix_mode = directory ? 0775 : 0664;

    if(attributes & FS_ATTR_READ_ONLY)
        unix_mode &= ~SHFL_UNIX_WRITE;
    else if(!(unix_mode & SHFL_UNIX_WRITE))
        unix_mode |= SHFL_UNIX_OWNER_W;

    return unix_mode;
}

static uint32_t dos_mode_of(uint8_t attributes, bool directory)
{
    uint32_t dos = (uint32_t)(attributes & (FS_ATTR_READ_ONLY | FS_ATTR_HIDDEN | FS_ATTR_SYSTEM | FS_ATTR_ARCHIVE))
                   << SHFL_DOS_SHIFT;

    return dos | (directory ? SHFL_DOS_DIRECTORY : 0);
}

static fs_status vboxsffs_create(fs_volume *volume, const fs_entry *directory, const char *name, uint8_t attributes,
                                 fs_entry *created)
{
    vbox_volume *v = (vbox_volume *)volume;
    char         path[SHFL_PATH_MAX], host[SHFL_PATH_MAX];

    if(!dos_name(name)) return FS_NAME_INVALID;

    if(!join(v, directory->id, name, path, sizeof(path)) || !host_path(v, path, host, sizeof(host)))
        return FS_NAME_INVALID;

    bool              folder = attributes & FS_ATTR_DIRECTORY;
    shfl_create_parms parms;

    base_memset(&parms, 0, sizeof(parms));
    parms.flags           = SHFL_CF_ACT_FAIL_IF_EXISTS | SHFL_CF_ACT_CREATE_IF_NEW |
                            (folder ? SHFL_CF_DIRECTORY | SHFL_CF_ACCESS_READ : SHFL_CF_ACCESS_READWRITE);
    parms.info.mode       = (folder ? SHFL_TYPE_DIRECTORY : SHFL_TYPE_FILE) | permissions_of(0, attributes, folder) |
                            dos_mode_of(attributes, folder);
    parms.info.additional = SHFL_ATTR_ADD_NOTHING;

    int32_t rc = shfl_create(v->client, v->root, host, &parms);

    forget_listing(v);

    if(rc < 0 || parms.handle == SHFL_HANDLE_NIL) return create_status(rc, &parms);

    shfl_close(v->client, v->root, parms.handle);

    uint64_t id = intern(v, path);

    if(!id) return FS_NO_MEMORY;

    entry_of(v, &parms.info, id, directory->id, 0, created);
    base_strlcpy(created->name, name, sizeof(created->name));

    // A host that gave back nothing of what it made: what was asked for.
    if(!(parms.info.mode & SHFL_TYPE_MASK))
        created->attributes = (uint8_t)((attributes & DOS_ATTRIBUTES) | (folder ? FS_ATTR_DIRECTORY : 0));

    return FS_OK;
}

static fs_status vboxsffs_remove(fs_volume *volume, const fs_entry *entry)
{
    vbox_volume *v = (vbox_volume *)volume;
    char         path[SHFL_PATH_MAX];

    if(entry->id == ROOT_ID) return FS_READ_ONLY;

    if(!host_path_of(v, entry->id, path, sizeof(path))) return FS_NAME_INVALID;

    int32_t rc = shfl_remove(v->client, v->root, path,
                             entry->attributes & FS_ATTR_DIRECTORY ? SHFL_REMOVE_DIR : SHFL_REMOVE_FILE);

    forget_listing(v);
    return vboxsffs_status(rc);
}

static fs_status vboxsffs_rename(fs_volume *volume, const fs_entry *entry, const fs_entry *directory, const char *name,
                                 fs_entry *renamed)
{
    vbox_volume *v = (vbox_volume *)volume;
    char         path[SHFL_PATH_MAX], from[SHFL_PATH_MAX], to[SHFL_PATH_MAX];

    if(!dos_name(name)) return FS_NAME_INVALID;

    if(!join(v, directory->id, name, path, sizeof(path)) || !host_path(v, path, to, sizeof(to)) ||
       !host_path_of(v, entry->id, from, sizeof(from)))
        return FS_NAME_INVALID;

    int32_t rc = shfl_rename(v->client, v->root, from, to,
                             entry->attributes & FS_ATTR_DIRECTORY ? SHFL_RENAME_DIR : SHFL_RENAME_FILE);

    forget_listing(v);

    if(rc < 0) return vboxsffs_status(rc);

    uint64_t id = intern(v, path);

    if(!id) return FS_NO_MEMORY;

    *renamed = *entry;
    base_strlcpy(renamed->name, name, sizeof(renamed->name));
    renamed->short_name[0] = '\0';
    renamed->id            = id;
    renamed->parent        = directory->id;
    return FS_OK;
}

/** Sets an entry's information: its mode where @p info's is not 0, its times where they are not 0. */
static fs_status set_information(vbox_volume *v, const fs_entry *entry, shfl_object_info *wanted, bool keep_mode)
{
    bool              directory = entry->attributes & FS_ATTR_DIRECTORY;
    shfl_create_parms parms;
    fs_status         status;
    uint64_t          handle = open_attributes(v, entry->id, directory, &parms, &status);

    forget_listing(v);

    if(handle == SHFL_HANDLE_NIL) return status;

    // The mode as it is, for the attributes that change it.
    if(!keep_mode)
        wanted->mode = (parms.info.mode & SHFL_TYPE_MASK) |
                       permissions_of(parms.info.mode, (uint8_t)(wanted->mode >> SHFL_DOS_SHIFT), directory) |
                       (wanted->mode & SHFL_DOS_MASK);

    uint32_t length = sizeof(*wanted);
    int32_t  rc     = shfl_information(v->client, v->root, handle, SHFL_INFO_SET | SHFL_INFO_FILE, wanted, &length);

    shfl_close(v->client, v->root, handle);
    return vboxsffs_status(rc);
}

static fs_status vboxsffs_set_attributes(fs_volume *volume, const fs_entry *entry, uint8_t attributes)
{
    shfl_object_info info;
    bool             directory = entry->attributes & FS_ATTR_DIRECTORY;

    if(entry->id == ROOT_ID) return FS_READ_ONLY;

    base_memset(&info, 0, sizeof(info));
    info.mode       = dos_mode_of(attributes, directory);
    info.additional = SHFL_ATTR_ADD_NOTHING;
    return set_information((vbox_volume *)volume, entry, &info, false);
}

static fs_status vboxsffs_set_times(fs_volume *volume, const fs_entry *entry, const fs_time *created,
                                    const fs_time *modified, const fs_time *accessed)
{
    vbox_volume     *v = (vbox_volume *)volume;
    shfl_object_info info;

    base_memset(&info, 0, sizeof(info));
    info.birth_time        = nanoseconds_of(v, created);
    info.modification_time = nanoseconds_of(v, modified);
    info.access_time       = nanoseconds_of(v, accessed);
    info.additional        = SHFL_ATTR_ADD_NOTHING;

    if(!info.birth_time && !info.modification_time && !info.access_time) return FS_OK;

    return set_information(v, entry, &info, true);
}

static fs_status vboxsffs_flush(fs_volume *volume)
{
    (void)volume;
    return FS_OK;
}

const fs_driver vboxsffs_driver = {
    .name           = "VBOXSF",
    .mount          = vboxsffs_mount_device,
    .unmount        = vboxsffs_unmount,
    .info           = vboxsffs_info,
    .root           = vboxsffs_root,
    .dir_open       = vboxsffs_dir_open,
    .dir_read       = vboxsffs_dir_read,
    .dir_close      = vboxsffs_dir_close,
    .file_open      = vboxsffs_file_open,
    .file_read      = vboxsffs_file_read,
    .file_write     = vboxsffs_file_write,
    .file_truncate  = vboxsffs_file_truncate,
    .file_close     = vboxsffs_file_close,
    .create         = vboxsffs_create,
    .remove         = vboxsffs_remove,
    .rename         = vboxsffs_rename,
    .set_attributes = vboxsffs_set_attributes,
    .set_times      = vboxsffs_set_times,
    .flush          = vboxsffs_flush,

    .file_open_shared = vboxsffs_file_open_shared,
    .file_lock        = vboxsffs_file_lock,
};

fs_status vboxsffs_mount(shfl_client *client, const vboxsffs_options *options, const vboxsffs_host *host,
                         fs_volume **volume)
{
    vbox_volume *v = host->allocate(sizeof(vbox_volume));

    if(!v) return FS_NO_MEMORY;

    base_memset(v, 0, sizeof(*v));
    v->base.driver          = &vboxsffs_driver;
    v->base.device.allocate = host->allocate;
    v->base.device.free     = host->free;
    v->client               = client;
    v->root                 = options->root;
    v->host                 = *host;
    base_strlcpy(v->label, options->label, sizeof(v->label));

    if(base_strlcpy(v->prefix, options->path ? options->path : "", sizeof(v->prefix)) >= sizeof(v->prefix))
    {
        host->free(v);
        return FS_NAME_INVALID;
    }

    // Short names are matched in a code page, 437 until the system's is set (D052).
    fs_set_codepage(&v->base, NULL);

    if(intern(v, "") != ROOT_ID)
    {
        host->free(v);
        return FS_NO_MEMORY;
    }

    // The root must be a directory the host lists.
    fs_entry *entries;
    uint32_t  count;
    fs_status status = list(v, ROOT_ID, &entries, &count);

    if(status != FS_OK)
    {
        v->host.unmounted = NULL;
        vboxsffs_unmount(&v->base);
        return status;
    }

    host->free(entries);
    *volume = &v->base;
    return FS_OK;
}