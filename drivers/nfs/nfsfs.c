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
 * @file nfsfs.c
 * @brief An NFSv3 export as a DOS64 volume: lib/fs's driver interface on an NFS client (D397).
 *
 * lib/fs names entries by numbers, and NFS names files by handles found by name in their directories: the volume gives
 * each path it meets below the export a number, keeping its path as the server names it and the handle of what it
 * shows. A directory is listed with READDIRPLUS, or READDIR and a LOOKUP of each name where the server has no
 * READDIRPLUS, and its listing kept, with the aliases made for it, while the directory's change and modification times
 * are the ones it was read at, which a GETATTR checks each time it is listed again; what the volume changes in a
 * directory drops its listing. Names are found in the listings without regard to case, by lib/fs's fs_lookup().
 *
 * A symbolic link is shown as what it points to, under its own name: READLINK, a relative target taken from the link's
 * directory and an absolute one only where it begins with the export's own path, from its root, following at most 40
 * links; one that leaves the export, points nowhere or loops is left out of the listing. Deleting or renaming it
 * deletes or renames the link.
 *
 * An open file revalidates its attributes with GETATTR, as close-to-open consistency has it. Writes go UNSTABLE, or
 * FILE_SYNC where NFS.INI's Sync= or the open asks, and are committed when the file is committed or closed; a change of
 * the server's write verifier is a write fault, as what the server lost is no longer at hand to send again. NFSv3 has
 * no sharing modes: the opens of DOS64's own, of every volume of the driver, are checked against each other, keyed by
 * the server's name and the file's handle. Locks are NLM's, unmonitored (NM_LOCK), each owned by the process, and
 * checked first against every lock DOS64 holds on the file, as DOS refuses a range that overlaps one locked already,
 * where NLM would merge two of one owner.
 */

#include "nfsfs.h"

#include <stdarg.h>

#include <base/format.h>
#include <base/string.h>
#include <dos64/ifs.h>
#include <fs/names.h>

#include "nlm.h"

#define ROOT_ID        1
#define BUCKETS        1024
#define CACHED         4      ///< Directories whose listings a volume keeps.
#define LINKS_MAX      40     ///< Symbolic links followed in one path, at most.
#define CLUSTER        4096   ///< The size of a cluster, as DOS64 counts space on a network drive.
#define GRACE_MS       15000  ///< How long a lock is asked for again while the server is in its grace period.
#define GRACE_RETRY_MS 1000
#define LISTING_REPLY  32768  ///< The most bytes of one READDIR or READDIRPLUS reply asked for.
#define LISTING_NAMES  8192   ///< READDIRPLUS's bytes of names in one reply.

#define MODE_OWNER_WRITE 0200
#define MODE_GROUP_WRITE 0020
#define MODE_OTHER_WRITE 0002
#define MODE_ALL_WRITE   0222
#define MODE_FILE        0644
#define MODE_READ_ONLY   0444
#define MODE_DIRECTORY   0755

/** A path the volume met: below the export, as the server names it, "" for the root. */
typedef struct
{
    char    *path;
    nfs3_fh  fh;    ///< Of what it shows: a symbolic link's target.
    uint32_t next;  ///< The next in its hash chain.
    uint8_t  type;  ///< NF3* of what it shows.
    bool     link;  ///< It is a symbolic link, shown as its target.
} node;

/** An entry of a listing. */
typedef struct
{
    uint32_t node;
    uint32_t name;  ///< Where the listing's names have the name it is shown by.
    uint8_t  attributes;
    uint64_t size;
    fs_time  created, modified, accessed;
    char     alias[FS_SHORT_UTF8];
} item;

/** A directory's entries, but "." and "..", with their aliases. */
typedef struct listing
{
    struct listing     *next;  ///< The next in its volume's cache.
    unsigned            refs;  ///< Searches that hold it.
    bool                cached;
    uint32_t            directory;
    const nls_codepage *codepage;  ///< The one its aliases were made in.
    nfs3_time           ctime, mtime;
    uint32_t            count;
    item               *items;
    char               *names;
} listing;

/** A lock DOS64 holds on a file. */
typedef struct lock_entry
{
    struct lock_entry *next;
    const fs_file     *file;   ///< The open it was taken through.
    uint64_t           owner;  ///< The process.
    uint64_t           start, length;
} lock_entry;

/** NFSv4's lock owner of a process, on one open of a file: its stateid once it locked. */
typedef struct v4_lock
{
    struct v4_lock *next;
    uint64_t        process;
    nfs4_lock_state state;
} v4_lock;

/** A file DOS64 has open, by one or more opens: their sharing and the locks taken through them. */
typedef struct share_entry
{
    struct share_entry *next;
    char                server[256];
    nfs3_fh             fh;
    unsigned            opens, readers, writers, deny_read, deny_write;
    lock_entry         *locks;
} share_entry;

typedef struct nfs_volume
{
    fs_volume      base;
    oncrpc_client *client;
    nfsfs_host     host;
    nfsfs_options  options;
    char           server[256];
    char           export_path[NFSFS_PATH_MAX];
    char           machine[ONCRPC_MACHINE_NAME_MAX + 1];
    char           label[64];
    uint32_t       serial;
    nfs3_fattr     root_attr;

    node    *nodes;  ///< Of each id, from ROOT_ID: nodes[id - 1].
    uint32_t count, capacity;
    uint32_t buckets[BUCKETS];

    listing        *listings;  ///< The cache, the most recently used first.
    bool            no_readdirplus;
    bool            told_no_locks;
    struct fs_file *files;  ///< The files open on it.
} nfs_volume;

struct fs_dir
{
    nfs_volume *volume;
    listing    *listing;
    uint32_t    next;
};

struct fs_file
{
    nfs_volume     *volume;
    struct fs_file *next;  ///< The next open on the volume.
    uint32_t        node;
    nfs3_fh         fh;
    nfs3_fattr      attr;  ///< As the open found it, then as the last call gave it.
    unsigned        access;
    share_entry    *share;
    bool            write_through;
    bool            unstable;  ///< Something was written that the server has not committed.
    bool            verified;  ///< @c verifier is the first unstable write's.
    bool            lost;      ///< The verifier changed: what was written unstably may be lost.
    uint8_t         verifier[NFS3_WRITEVERF];
    nfs4_owner      owner;     ///< NFSv4's open owner, the open's own.
    nfs4_stateid    stateid;   ///< NFSv4's state of the open.
    bool            opened;    ///< NFSv4's OPEN succeeded: it is closed with CLOSE.
    v4_lock        *v4_locks;  ///< NFSv4's lock owners, one for each process that locked through the open.
};

static share_entry *shares;         ///< Every file DOS64 has open through the driver.
static uint32_t     owners;         ///< NFSv4's open and lock owners made in this boot, so that none is made twice.
static bool         write_through;  ///< The next open's, from nfsfs_write_through_next().

static void tell(nfs_volume *v, const char *format, ...) __attribute__((format(printf, 2, 3)));

static void tell(nfs_volume *v, const char *format, ...)
{
    char    message[256];
    va_list args;

    if(!v->host.log) return;

    va_start(args, format);
    base_vsnprintf(message, sizeof(message), format, args);
    va_end(args);
    v->host.log(v->host.context, message);
}

/** The DOS error of the last call that lib/fs has no status for, kept for nfsfs_take_error(). */
static int pending_error;

int nfsfs_take_error(void)
{
    int error = pending_error;

    pending_error = 0;
    return error;
}

fs_status nfsfs_status(uint32_t status)
{
    int error = nfs4_error(status);

    switch(error)
    {
        case 0:
            return FS_OK;
        case ERROR_SHARING_VIOLATION:
            return FS_SHARING_VIOLATION;
        case ERROR_LOCK_VIOLATION:
            return FS_LOCK_VIOLATION;
        case ERROR_FILE_NOT_FOUND:
            return FS_NOT_FOUND;
        case ERROR_PATH_NOT_FOUND:
            return FS_NOT_DIRECTORY;
        case ERROR_ACCESS_DENIED:
        case DOS64_E_NETWORK_ACCESS_DENIED:
            // lib/fs's FS_LOCKED is ERROR_ACCESS_DENIED through drivers/fs's adapter, and back through the kernel's.
            return FS_LOCKED;
        case ERROR_FILE_EXISTS:
            return FS_EXISTS;
        case ERROR_DISK_FULL:
            return FS_NO_SPACE;
        case ERROR_WRITE_PROTECT:
            return FS_READ_ONLY;
        case ERROR_INVALID_NAME:
            return FS_NAME_INVALID;
        case ERROR_DIR_NOT_EMPTY:
            return FS_NOT_EMPTY;
        case ERROR_NOT_SUPPORTED:
            return FS_UNSUPPORTED;
        case ERROR_NOT_READY:
            return FS_NOT_READY;
        case ERROR_GEN_FAILURE:
            return FS_IO_ERROR;
        default:
            // ERROR_NOT_SAME_DEVICE, ERROR_CANNOT_MAKE and the rest: the adapter's general failure, which NFS.IFS's
            // entry points make this error again.
            pending_error = error;
            return FS_IO_ERROR;
    }
}

#define TRIED_CONNECTION 1  ///< The connection was made again.
#define TRIED_CLIENT     2  ///< NFSv4's client was made known again.
#define TRIED_WAIT       4  ///< Counts the waits of a busy server.

/**
 * Whether a call is to be made again: once after connecting again where the connection was lost; once after making
 * NFSv4's client known again where the server forgot it, as when it restarted; and for up to 15 seconds while NFSv4's
 * server is busy or in its grace period.
 */
static bool again(nfs_volume *v, uint32_t status, int *tries)
{
    nfs4_client *v4 = v->options.v4;

    if(v4 && nfs4_lost_client(status) && !(*tries & TRIED_CLIENT))
    {
        *tries |= TRIED_CLIENT;
        tell(v, "nfs: %s forgot this client (%s): it is made known again", v->server, nfs4_status_name(status));
        return nfs4_establish(v4) == NFS4_OK;
    }

    if(v4 && (status == NFS4ERR_DELAY || status == NFS4ERR_GRACE) && v->host.wait &&
       *tries / TRIED_WAIT < GRACE_MS / GRACE_RETRY_MS)
    {
        *tries += TRIED_WAIT;
        v->host.wait(v->host.context, GRACE_RETRY_MS);
        return true;
    }

    if(!v->host.reconnect || (*tries & TRIED_CONNECTION)) return false;

    // A reply too large for the buffers left the connection unusable: the next call has a new one.
    if(status == NFS3_E_RPC + ONCRPC_E_TOO_LARGE)
    {
        v->host.reconnect(v->host.context);
        return false;
    }

    if(status != NFS3_E_RPC + ONCRPC_E_TRANSPORT) return false;

    *tries |= TRIED_CONNECTION;
    return v->host.reconnect(v->host.context);
}

#define NFS_CALL(v, status, call)             \
    do                                        \
    {                                         \
        int tries_ = 0;                       \
        do (status) = (call);                 \
        while(again((v), (status), &tries_)); \
    } while(0)

/// Times: NFS's are UTC seconds and nanoseconds since 1970; DOS keeps local time.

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

static void time_of(const nfs_volume *v, const nfs3_time *t, fs_time *out)
{
    int64_t seconds = t->seconds;

    if(v->host.to_local) seconds = v->host.to_local(seconds);

    int64_t  days = seconds >= 0 ? seconds / 86400 : (seconds - 86399) / 86400;
    int64_t  rest = seconds - days * 86400, year;
    unsigned month, day;

    date_from_days(days, &year, &month, &day);
    *out = (fs_time){(uint16_t)year,
                     (uint8_t)month,
                     (uint8_t)day,
                     (uint8_t)(rest / 3600),
                     (uint8_t)(rest / 60 % 60),
                     (uint8_t)(rest % 60),
                     (uint8_t)(t->nseconds / 10000000)};
}

static nfs3_time nfs_time_of(const nfs_volume *v, const fs_time *t)
{
    int64_t seconds = days_from_date(t->year, t->month, t->day) * 86400 + t->hour * 3600 + t->minute * 60 + t->second;

    if(v->host.from_local) seconds = v->host.from_local(seconds);

    if(seconds < 0) seconds = 0;

    return (nfs3_time){(uint32_t)seconds, (uint32_t)t->hundredths * 10000000u};
}

/// The numbers of paths.

static uint32_t hash(const char *path)
{
    uint32_t h = 2166136261u;

    for(; *path; path++) h = (h ^ (uint8_t)*path) * 16777619u;

    return h % BUCKETS;
}

static node *node_of(nfs_volume *v, uint64_t id) { return id >= ROOT_ID && id <= v->count ? &v->nodes[id - 1] : NULL; }

/** The number of @p path, or 0 when the volume never met it. */
static uint32_t find(const nfs_volume *v, const char *path)
{
    for(uint32_t id = v->buckets[hash(path)]; id; id = v->nodes[id - 1].next)
        if(!base_strcmp(v->nodes[id - 1].path, path)) return id;

    return 0;
}

/** The number of @p path, given one when it has none: 0 when there is no memory. */
static uint32_t intern(nfs_volume *v, const char *path)
{
    uint32_t id = find(v, path);

    if(id) return id;

    if(v->count == v->capacity)
    {
        uint32_t capacity = v->capacity ? v->capacity * 2 : 256;
        node    *nodes    = v->host.allocate(capacity * sizeof(node));

        if(!nodes) return 0;

        if(v->count)
        {
            base_memcpy(nodes, v->nodes, v->count * sizeof(node));
            v->host.free(v->nodes);
        }

        v->nodes    = nodes;
        v->capacity = capacity;
    }

    size_t length = base_strlen(path) + 1;
    char  *copy   = v->host.allocate(length);

    if(!copy) return 0;

    base_memcpy(copy, path, length);

    uint32_t h = hash(path);
    node    *n = &v->nodes[v->count];

    base_memset(n, 0, sizeof(*n));
    n->path       = copy;
    n->next       = v->buckets[h];
    v->buckets[h] = ++v->count;
    return v->count;
}

/** Rebuilds the hash chains, after paths changed. */
static void rehash(nfs_volume *v)
{
    base_memset(v->buckets, 0, sizeof(v->buckets));

    for(uint32_t i = 0; i < v->count; i++)
    {
        uint32_t h = hash(v->nodes[i].path);

        v->nodes[i].next = v->buckets[h];
        v->buckets[h]    = i + 1;
    }
}

/** Writes @p name's path in the directory of path @p directory to @p out: false when it is too long. */
static bool join(const char *directory, const char *name, char *out, size_t size)
{
    out[0] = '\0';

    if(directory[0])
    {
        base_strlcpy(out, directory, size);
        base_strlcat(out, "/", size);
    }

    return base_strlcat(out, name, size) < size;
}

/** The last name of @p path, and in @p parent the path of its directory. */
static const char *split(const char *path, char *parent, size_t size)
{
    const char *cut = base_strrchr(path, '/');

    if(!cut)
    {
        parent[0] = '\0';
        return path;
    }

    size_t length = (size_t)(cut - path);

    if(length >= size) length = size - 1;

    base_memcpy(parent, path, length);
    parent[length] = '\0';
    return cut + 1;
}

/// Listings.

static void listing_free(nfs_volume *v, listing *l)
{
    if(l->items) v->host.free(l->items);

    if(l->names) v->host.free(l->names);

    v->host.free(l);
}

/** Takes @p l out of its volume's cache: freed at once, or when its last search ends. */
static void listing_drop(nfs_volume *v, listing *l)
{
    for(listing **link = &v->listings; *link; link = &(*link)->next)
        if(*link == l)
        {
            *link = l->next;
            break;
        }

    l->cached = false;

    if(!l->refs) listing_free(v, l);
}

/** Drops the listing of directory @p id, which the volume changed. */
static void forget(nfs_volume *v, uint32_t id)
{
    for(listing *l = v->listings; l; l = l->next)
        if(l->directory == id)
        {
            listing_drop(v, l);
            return;
        }
}

/** Drops the listing of the directory that holds @p path. */
static void forget_parent(nfs_volume *v, const char *path)
{
    char parent[NFSFS_PATH_MAX];

    split(path, parent, sizeof(parent));
    forget(v, path[0] ? find(v, parent) : 0);
}

static void forget_all(nfs_volume *v)
{
    while(v->listings) listing_drop(v, v->listings);
}

/** Whether the user of NFS.INI may write what @p a describes, by its mode: the owner's, the group's or the others'. */
static bool writable(const nfs_volume *v, const nfs3_fattr *a)
{
    uint32_t mode = a->mode & 07777;

    if(a->uid == v->options.uid) return mode & MODE_OWNER_WRITE;

    bool member = a->gid == v->options.gid;

    for(uint32_t i = 0; i < v->options.group_count && !member; i++) member = a->gid == v->options.groups[i];

    return mode & (member ? MODE_GROUP_WRITE : MODE_OTHER_WRITE);
}

static uint8_t attributes_of(const nfs_volume *v, const nfs3_fattr *a, const char *name)
{
    uint8_t attributes;

    switch(a->type)
    {
        case NF3DIR:
            attributes = FS_ATTR_DIRECTORY;
            break;
        case NF3REG:
            attributes = FS_ATTR_ARCHIVE;

            if(!writable(v, a)) attributes |= FS_ATTR_READ_ONLY;

            break;
        default:
            // Devices, FIFOs and sockets, which are not opened.
            attributes = FS_ATTR_SYSTEM;
            break;
    }

    if(v->options.hide_dot_files && name[0] == '.') attributes |= FS_ATTR_HIDDEN;

    return attributes;
}

/** Whether DOS can take @p name as a long name: UTF-8, no control character, none of \ : * ? " < > |, no end in . or
 * a blank. */
static bool dos_name(const char *name)
{
    const uint8_t *p      = (const uint8_t *)name;
    size_t         length = base_strlen(name);

    if(!length || name[length - 1] == '.' || name[length - 1] == ' ') return false;

    while(*p)
    {
        if(*p < 0x20 || base_strchr("\\:*?\"<>|", *p)) return false;

        if(*p < 0x80)
        {
            p++;
            continue;
        }

        int follow = (*p & 0xE0) == 0xC0 ? 1 : (*p & 0xF0) == 0xE0 ? 2 : (*p & 0xF8) == 0xF0 ? 3 : -1;

        if(follow < 0 || (*p == 0xC0 || *p == 0xC1) || *p > 0xF4) return false;

        for(int i = 1; i <= follow; i++)
            if((p[i] & 0xC0) != 0x80) return false;

        p += follow + 1;
    }

    return true;
}

/** Fills @p a by GETATTR of @p fh. */
static uint32_t attributes(nfs_volume *v, const nfs3_fh *fh, nfs3_fattr *a)
{
    nfs4_client *v4 = v->options.v4;
    uint32_t     status;

    NFS_CALL(v, status, v4 ? nfs4_getattr(v4, fh, a) : nfs3_getattr(v->client, fh, a));
    return status;
}

/** LOOKUP of @p name in @p dir, with its attributes, asked by GETATTR where the reply has none. */
static uint32_t look_up(nfs_volume *v, const nfs3_fh *dir, const char *name, nfs3_fh *fh, nfs3_fattr *a)
{
    uint32_t status;

    nfs4_client *v4 = v->options.v4;

    a->type = NFS3_NONE;
    NFS_CALL(v, status, v4 ? nfs4_lookup(v4, dir, name, fh, a) : nfs3_lookup(v->client, dir, name, fh, a));

    if(status == NFS3_OK && a->type == NFS3_NONE) status = attributes(v, fh, a);

    return status;
}

/**
 * Normalizes @p path, names separated by slashes below the export: empty names and "." dropped, ".." taking the name
 * before it away. False when ".." would leave the export.
 */
static bool normalize(char *path)
{
    size_t out = 0;

    for(size_t at = 0; path[at];)
    {
        size_t end = at;

        while(path[end] && path[end] != '/') end++;

        size_t length = end - at;

        if(length == 2 && path[at] == '.' && path[at + 1] == '.')
        {
            if(!out) return false;

            while(out && path[out - 1] != '/') out--;

            if(out) out--;
        }
        else if(length && !(length == 1 && path[at] == '.'))
        {
            if(out) path[out++] = '/';

            base_memmove(path + out, path + at, length);
            out += length;
        }

        at = path[end] ? end + 1 : end;
    }

    path[out] = '\0';
    return true;
}

/**
 * The path a symbolic link's @p target names, the link being in directory @p directory, followed by @p rest when it is
 * not empty: false when it leaves the export or does not fit.
 */
static bool target_path(const nfs_volume *v, const char *directory, const char *target, const char *rest, char *out,
                        size_t size)
{
    out[0] = '\0';

    if(target[0] == '/')
    {
        // An absolute target is the export's only where it begins with the export's own path.
        size_t length = base_strlen(v->export_path);

        if(length == 1) length = 0;

        if(base_strncmp(target, v->export_path, length) || (target[length] && target[length] != '/')) return false;

        base_strlcpy(out, target + length, size);
    }
    else
    {
        base_strlcpy(out, directory, size);
        base_strlcat(out, "/", size);
        base_strlcat(out, target, size);
    }

    if(rest && rest[0])
    {
        base_strlcat(out, "/", size);
        base_strlcat(out, rest, size);
    }

    return base_strlen(out) + 1 < size && normalize(out);
}

typedef struct
{
    char path[NFSFS_PATH_MAX];
    char next[NFSFS_PATH_MAX];
    char target[NFS3_PATH_MAX + 1];
    char walked[NFSFS_PATH_MAX];
} resolve_scratch;

/**
 * Walks @p path, below the export, from its root by LOOKUP, following the symbolic links on the way and at its end:
 * the handle and attributes of what it names, and in @p final, where given, of NFSFS_PATH_MAX bytes, its own path.
 * @p links counts the links followed, at most LINKS_MAX.
 */
static uint32_t resolve(nfs_volume *v, const char *path, unsigned *links, nfs3_fh *fh, nfs3_fattr *a, char *final)
{
    resolve_scratch *s      = v->host.allocate(sizeof(*s));
    uint32_t         status = NFS3_OK;

    if(!s) return NFS3ERR_SERVERFAULT;

    base_strlcpy(s->path, path, sizeof(s->path));

    if(!normalize(s->path))
    {
        v->host.free(s);
        return NFS3ERR_NOENT;
    }

restart:
    *fh          = v->options.root;
    *a           = v->root_attr;
    s->walked[0] = '\0';

    for(const char *at = s->path; *at;)
    {
        const char *end    = base_strchr(at, '/');
        size_t      length = end ? (size_t)(end - at) : base_strlen(at);
        char        name[NFS3_NAME_MAX + 1];
        nfs3_fh     dir = *fh;

        if(length > NFS3_NAME_MAX)
        {
            status = NFS3ERR_NAMETOOLONG;
            break;
        }

        base_memcpy(name, at, length);
        name[length] = '\0';

        if(a->type != NF3DIR)
        {
            status = NFS3ERR_NOTDIR;
            break;
        }

        if((status = look_up(v, &dir, name, fh, a)) != NFS3_OK) break;

        at = end ? end + 1 : at + length;

        if(a->type == NF3LNK)
        {
            if(++*links > LINKS_MAX)
            {
                status = NFS3ERR_NOENT;
                break;
            }

            nfs4_client *v4 = v->options.v4;

            NFS_CALL(v, status,
                     v4 ? nfs4_readlink(v4, fh, s->target, sizeof(s->target))
                        : nfs3_readlink(v->client, fh, s->target, sizeof(s->target)));

            if(status != NFS3_OK) break;

            if(!target_path(v, s->walked, s->target, at, s->next, sizeof(s->next)))
            {
                status = NFS3ERR_NOENT;
                break;
            }

            base_strlcpy(s->path, s->next, sizeof(s->path));
            goto restart;
        }

        if(s->walked[0]) base_strlcat(s->walked, "/", sizeof(s->walked));

        base_strlcat(s->walked, name, sizeof(s->walked));
    }

    if(final && status == NFS3_OK) base_strlcpy(final, s->walked, NFSFS_PATH_MAX);

    v->host.free(s);
    return status;
}

/** The handle of the directory of path @p path, from the volume's paths or by walking it. */
static uint32_t directory_of(nfs_volume *v, const char *path, nfs3_fh *fh)
{
    char        parent[NFSFS_PATH_MAX];
    nfs3_fattr  a;
    unsigned    links = 0;
    const char *last  = split(path, parent, sizeof(parent));
    uint32_t    id    = path[0] ? find(v, parent) : 0;

    (void)last;

    if(!path[0]) return NFS3ERR_INVAL;

    if(id)
    {
        *fh = v->nodes[id - 1].fh;
        return NFS3_OK;
    }

    return resolve(v, parent, &links, fh, &a, NULL);
}

/** A raw entry of a directory, as the server listed it. */
typedef struct
{
    char      *name;
    nfs3_fh    fh;
    nfs3_fattr attr;
} raw_entry;

typedef struct
{
    nfs_volume *volume;
    raw_entry  *entries;
    uint32_t    count, capacity;
    size_t      names;  ///< Bytes of all of their names, with their NULs.
    bool        failed;
} raw_list;

static bool add_raw(void *context, const nfs3_entry *entry)
{
    raw_list   *l = context;
    nfs_volume *v = l->volume;

    if(!base_strcmp(entry->name, ".") || !base_strcmp(entry->name, "..")) return true;

    if(l->count == l->capacity)
    {
        uint32_t   capacity = l->capacity ? l->capacity * 2 : 64;
        raw_entry *entries  = v->host.allocate(capacity * sizeof(raw_entry));

        if(!entries)
        {
            l->failed = true;
            return false;
        }

        if(l->count) base_memcpy(entries, l->entries, l->count * sizeof(raw_entry));

        if(l->entries) v->host.free(l->entries);

        l->entries  = entries;
        l->capacity = capacity;
    }

    size_t length = base_strlen(entry->name) + 1;
    char  *name   = v->host.allocate(length);

    if(!name)
    {
        l->failed = true;
        return false;
    }

    base_memcpy(name, entry->name, length);

    raw_entry *r = &l->entries[l->count++];

    r->name = name;
    r->fh   = entry->fh;
    r->attr = entry->attr;
    l->names += length + FS_SHORT_UTF8;
    return true;
}

static void raw_free(raw_list *l)
{
    for(uint32_t i = 0; i < l->count; i++) l->volume->host.free(l->entries[i].name);

    if(l->entries) l->volume->host.free(l->entries);
}

/** Reads directory @p dir's entries: READDIRPLUS, or READDIR and LOOKUPs where the server has no READDIRPLUS. */
static uint32_t read_directory(nfs_volume *v, const nfs3_fh *dir, raw_list *l, nfs3_fattr *dir_attr)
{
    size_t             room  = v->client->receive_size > 1024 ? v->client->receive_size - 1024 : 1024;
    uint32_t           count = room < LISTING_REPLY ? (uint32_t)room : LISTING_REPLY;
    nfs3_readdir_state state;
    uint32_t           status = NFS3_OK;

    base_memset(&state, 0, sizeof(state));

    // NFSv4's READDIR gives every entry's handle and attributes.
    if(v->options.v4)
    {
        while(!state.eof)
        {
            NFS_CALL(v, status, nfs4_readdir(v->options.v4, dir, &state, count, add_raw, l));

            if(status != NFS3_OK || l->failed) return status;
        }

        *dir_attr = state.dir_attr;
        return status;
    }

    while(!v->no_readdirplus && !state.eof)
    {
        NFS_CALL(v, status, nfs3_readdirplus(v->client, dir, &state, LISTING_NAMES, count, add_raw, l));

        if(status == NFS3ERR_NOTSUPP && !state.cookie && !l->count)
        {
            v->no_readdirplus = true;
            tell(v, "nfs: %s has no READDIRPLUS: listing with READDIR", v->server);
            break;
        }

        if(status != NFS3_OK || l->failed) return status;
    }

    if(v->no_readdirplus)
    {
        base_memset(&state, 0, sizeof(state));

        while(!state.eof)
        {
            NFS_CALL(v, status, nfs3_readdir(v->client, dir, &state, count, add_raw, l));

            if(status != NFS3_OK || l->failed) return status;
        }
    }

    *dir_attr = state.dir_attr;
    return status;
}

/** The short names a listing's entries have so far, for fs_alias_make(). */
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

/**
 * Gives each entry its alias: the names that are 8.3 names in upper case already are their own, then the others are
 * given theirs in the directory's order, so that of two names that differ only by case each has an alias of its own.
 * @p usable says which names DOS can take; the others are shown by their alias alone.
 */
static void make_aliases(nfs_volume *v, listing *l, char *const *names, const bool *usable)
{
    const nls_codepage *codepage = v->base.device.codepage;
    taken_names         taken    = {v->host.allocate((l->count ? l->count : 1) * FS_SHORT_NAME), 0};

    if(!taken.names) return;

    for(uint32_t i = 0; i < l->count; i++)
        if(usable[i] && !fs_name_needs_long(names[i], codepage) &&
           fs_short_name_parse(names[i], codepage, taken.names[taken.count]))
            taken.count++;

    for(uint32_t i = 0; i < l->count; i++)
    {
        uint8_t alias[FS_SHORT_NAME];

        if(usable[i] && !fs_name_needs_long(names[i], codepage)) continue;

        // A name that is 8.3 but for its case is its own short name, in upper case, when nothing has it.
        bool own = usable[i] && fs_short_name_parse(names[i], codepage, alias) && !name_taken(&taken, alias);

        if(!own && !fs_alias_make(usable[i] ? names[i] : "_", codepage, name_taken, &taken, alias)) continue;

        fs_short_name_format(alias, codepage, l->items[i].alias, sizeof(l->items[i].alias));
        base_memcpy(taken.names[taken.count++], alias, FS_SHORT_NAME);
    }

    v->host.free(taken.names);
}

/** Makes the listing of directory @p id from its raw entries @p raw: their symbolic links followed, their aliases made.
 */
static listing *build(nfs_volume *v, uint32_t id, raw_list *raw, const nfs3_fattr *dir_attr)
{
    listing *l       = v->host.allocate(sizeof(listing));
    bool    *usable  = v->host.allocate((raw->count ? raw->count : 1) * sizeof(bool));
    char   **shown   = v->host.allocate((raw->count ? raw->count : 1) * sizeof(char *));
    char    *dirpath = v->host.allocate(NFSFS_PATH_MAX);
    char    *path    = v->host.allocate(NFSFS_PATH_MAX);

    if(!l || !usable || !shown || !dirpath || !path) goto failed;

    base_memset(l, 0, sizeof(*l));
    l->directory = id;
    l->codepage  = v->base.device.codepage;
    l->ctime     = dir_attr->ctime;
    l->mtime     = dir_attr->mtime;
    l->items     = v->host.allocate((raw->count ? raw->count : 1) * sizeof(item));
    l->names     = v->host.allocate(raw->names ? raw->names : 1);

    if(!l->items || !l->names) goto failed;

    base_strlcpy(dirpath, v->nodes[id - 1].path, NFSFS_PATH_MAX);

    nfs3_fh dir_fh = v->nodes[id - 1].fh;

    for(uint32_t i = 0; i < raw->count; i++)
    {
        raw_entry *r    = &raw->entries[i];
        nfs3_fh    fh   = r->fh;
        nfs3_fattr attr = r->attr;
        bool       link = false;

        // READDIR's entries, and READDIRPLUS's the server gave no handle or attributes, are looked up.
        if((!fh.length || attr.type == NFS3_NONE) && look_up(v, &dir_fh, r->name, &fh, &attr) != NFS3_OK) continue;

        if(!join(dirpath, r->name, path, NFSFS_PATH_MAX)) continue;

        if(attr.type == NF3LNK)
        {
            unsigned links = 0;

            // One that leaves the export, points nowhere or loops is left out.
            if(resolve(v, path, &links, &fh, &attr, NULL) != NFS3_OK) continue;

            link = true;
        }

        uint32_t node_id = intern(v, path);

        if(!node_id) goto failed;

        node *n = &v->nodes[node_id - 1];

        n->fh   = fh;
        n->type = (uint8_t)attr.type;
        n->link = link;

        item *it = &l->items[l->count];

        base_memset(it, 0, sizeof(*it));
        it->node       = node_id;
        it->attributes = attributes_of(v, &attr, r->name);
        it->size       = attr.type == NF3REG ? attr.size : 0;
        time_of(v, &attr.mtime, &it->modified);
        time_of(v, &attr.atime, &it->accessed);
        // NFSv3 has no creation time: the last write stands for it, as on ext2; NFSv4's server may have it.
        if(attr.has_create)
            time_of(v, &attr.create, &it->created);
        else
            it->created = it->modified;

        usable[l->count] = dos_name(r->name);
        shown[l->count]  = r->name;
        l->count++;
    }

    make_aliases(v, l, shown, usable);

    // The names: each long one DOS can take, or its alias alone.
    size_t at = 0;

    for(uint32_t i = 0; i < l->count; i++)
    {
        const char *name   = usable[i] ? shown[i] : l->items[i].alias[0] ? l->items[i].alias : "_";
        size_t      length = base_strlen(name) + 1;

        base_memcpy(l->names + at, name, length);
        l->items[i].name = (uint32_t)at;
        at += length;

        // An alias the same as the name it stands for is not given again.
        if(usable[i] && !base_strcmp(l->items[i].alias, shown[i])) l->items[i].alias[0] = '\0';
    }

    v->host.free(usable);
    v->host.free(shown);
    v->host.free(dirpath);
    v->host.free(path);
    return l;

failed:
    if(l) listing_free(v, l);

    if(usable) v->host.free(usable);

    if(shown) v->host.free(shown);

    if(dirpath) v->host.free(dirpath);

    if(path) v->host.free(path);

    return NULL;
}

static bool same_time(const nfs3_time *a, const nfs3_time *b)
{ return a->seconds == b->seconds && a->nseconds == b->nseconds; }

/** The listing of directory @p id: the volume's kept one while the directory is unchanged, or one read now. */
static fs_status list(nfs_volume *v, uint32_t id, listing **out)
{
    node      *dir = node_of(v, id);
    nfs3_fattr attr;
    uint32_t   status;

    if(!dir) return FS_NOT_FOUND;

    if((status = attributes(v, &dir->fh, &attr)) != NFS3_OK) return nfsfs_status(status);

    if(attr.type != NF3DIR) return FS_NOT_DIRECTORY;

    for(listing **link = &v->listings; *link; link = &(*link)->next)
    {
        listing *l = *link;

        if(l->directory != id) continue;

        if(same_time(&l->ctime, &attr.ctime) && same_time(&l->mtime, &attr.mtime) &&
           l->codepage == v->base.device.codepage)
        {
            // The most recently used comes first.
            *link       = l->next;
            l->next     = v->listings;
            v->listings = l;
            *out        = l;
            return FS_OK;
        }

        listing_drop(v, l);
        break;
    }

    raw_list   raw = {v, NULL, 0, 0, 0, false};
    nfs3_fattr after;

    after.type = NFS3_NONE;
    status     = read_directory(v, &dir->fh, &raw, &after);

    if(status != NFS3_OK || raw.failed)
    {
        raw_free(&raw);
        return raw.failed ? FS_NO_MEMORY : nfsfs_status(status);
    }

    listing *l = build(v, id, &raw, &attr);

    raw_free(&raw);

    if(!l) return FS_NO_MEMORY;

    // The oldest goes when the cache is full.
    unsigned kept = 0;

    for(listing *k = v->listings; k; k = k->next) kept++;

    if(kept >= CACHED)
    {
        listing *last = v->listings;

        while(last->next) last = last->next;

        listing_drop(v, last);
    }

    l->cached   = true;
    l->next     = v->listings;
    v->listings = l;
    *out        = l;
    return FS_OK;
}

static void entry_of(const listing *l, const item *it, fs_entry *e)
{
    base_memset(e, 0, sizeof(*e));
    base_strlcpy(e->name, l->names + it->name, sizeof(e->name));
    base_strlcpy(e->short_name, it->alias, sizeof(e->short_name));
    e->attributes = it->attributes;
    e->size       = it->size;
    e->created    = it->created;
    e->modified   = it->modified;
    e->accessed   = it->accessed;
    e->id         = it->node;
    e->parent     = l->directory;
    e->position   = it->node;  // Unique in the directory and kept while it is: FS_FINDFROMNAME finds it again.
}

/** An entry of @p fh's file, named @p name, at path id @p id in directory @p parent, from its attributes @p a. */
static void entry_from(nfs_volume *v, uint32_t id, uint32_t parent, const char *name, const nfs3_fattr *a, fs_entry *e)
{
    base_memset(e, 0, sizeof(*e));
    base_strlcpy(e->name, name, sizeof(e->name));
    e->attributes = attributes_of(v, a, name);
    e->size       = a->type == NF3REG ? a->size : 0;
    time_of(v, &a->mtime, &e->modified);
    time_of(v, &a->atime, &e->accessed);

    if(a->has_create)
        time_of(v, &a->create, &e->created);
    else
        e->created = e->modified;

    e->id       = id;
    e->parent   = parent;
    e->position = id;
}

/// The driver.

static fs_status nfsfs_mount_device(const fs_device *device, fs_volume **volume)
{
    (void)device, (void)volume;
    return FS_NOT_FS;
}

static void unlock_all(nfs_volume *v, fs_file *f, bool any_owner, uint64_t owner);
static void share_release(nfs_volume *v, fs_file *f);
static void close_v4(nfs_volume *v, fs_file *f);

static void nfsfs_unmount(fs_volume *volume)
{
    nfs_volume *v = (nfs_volume *)volume;

    // Files the kernel left open, as it forces a detachment, let their locks and their sharing go.
    while(v->files)
    {
        fs_file *f = v->files;

        v->files = f->next;
        unlock_all(v, f, true, 0);

        if(v->options.v4) close_v4(v, f);

        share_release(v, f);
        v->host.free(f);
    }

    forget_all(v);

    for(uint32_t i = 0; i < v->count; i++) v->host.free(v->nodes[i].path);

    if(v->nodes) v->host.free(v->nodes);

    void (*unmounted)(void *) = v->host.unmounted;
    void *context             = v->host.context;
    void (*release)(void *)   = v->host.free;

    release(v);

    if(unmounted) unmounted(context);
}

static fs_status nfsfs_info(fs_volume *volume, fs_volume_info *info)
{
    nfs_volume        *v = (nfs_volume *)volume;
    nfs3_fsstat_result stat;
    uint32_t           status;

    if(v->options.v4)
    {
        nfs4_fs_info fs;

        NFS_CALL(v, status, nfs4_fs_info_of(v->options.v4, &v->options.root, &fs));
        base_memset(&stat, 0, sizeof(stat));
        stat.tbytes = fs.space_total;
        stat.abytes = fs.space_avail;
    }
    else
        NFS_CALL(v, status, nfs3_fsstat(v->client, &v->options.root, &stat));

    if(status != NFS3_OK) return nfsfs_status(status);

    base_memset(info, 0, sizeof(*info));
    base_strlcpy(info->type, "NFS", sizeof(info->type));
    base_strlcpy(info->label, v->label, sizeof(info->label));
    info->serial        = v->serial;
    info->cluster_size  = CLUSTER;
    info->clusters      = stat.tbytes / CLUSTER;
    info->free_clusters = stat.abytes / CLUSTER;
    return FS_OK;
}

static fs_status nfsfs_root(fs_volume *volume, fs_entry *entry)
{
    nfs_volume *v      = (nfs_volume *)volume;
    uint32_t    status = attributes(v, &v->options.root, &v->root_attr);

    if(status != NFS3_OK) return nfsfs_status(status);

    entry_from(v, ROOT_ID, 0, "", &v->root_attr, entry);
    entry->attributes = FS_ATTR_DIRECTORY;
    return FS_OK;
}

static fs_status nfsfs_dir_open(fs_volume *volume, const fs_entry *directory, fs_dir **dir)
{
    nfs_volume *v = (nfs_volume *)volume;
    listing    *l;
    fs_status   status = list(v, (uint32_t)directory->id, &l);

    if(status != FS_OK) return status;

    if(!(*dir = v->host.allocate(sizeof(fs_dir)))) return FS_NO_MEMORY;

    (*dir)->volume  = v;
    (*dir)->listing = l;
    (*dir)->next    = 0;
    l->refs++;
    return FS_OK;
}

static fs_status nfsfs_dir_read(fs_dir *dir, fs_entry *entry)
{
    listing *l = dir->listing;

    if(dir->next >= l->count) return FS_END;

    entry_of(l, &l->items[dir->next++], entry);
    return FS_OK;
}

static void nfsfs_dir_close(fs_dir *dir)
{
    nfs_volume *v = dir->volume;
    listing    *l = dir->listing;

    if(!--l->refs && !l->cached) listing_free(v, l);

    v->host.free(dir);
}

// Sharing: the opens of DOS64's own, as NFSv3 keeps none.

static share_entry *share_find(const char *server, const nfs3_fh *fh)
{
    for(share_entry *s = shares; s; s = s->next)
        if(!base_strcasecmp(s->server, server) && s->fh.length == fh->length &&
           !base_memcmp(s->fh.data, fh->data, fh->length))
            return s;

    return NULL;
}

static fs_status share_add(nfs_volume *v, fs_file *f, unsigned access, unsigned sharing)
{
    share_entry *s = share_find(v->server, &f->fh);

    if(s && (((access & FS_OPEN_READ) && s->deny_read) || ((access & FS_OPEN_WRITE) && s->deny_write) ||
             (s->readers && !(sharing & FS_SHARE_READ)) || (s->writers && !(sharing & FS_SHARE_WRITE))))
        return FS_SHARING_VIOLATION;

    if(!s)
    {
        if(!(s = v->host.allocate(sizeof(*s)))) return FS_NO_MEMORY;

        base_memset(s, 0, sizeof(*s));
        base_strlcpy(s->server, v->server, sizeof(s->server));
        s->fh   = f->fh;
        s->next = shares;
        shares  = s;
    }

    s->opens++;
    s->readers += (access & FS_OPEN_READ) != 0;
    s->writers += (access & FS_OPEN_WRITE) != 0;
    s->deny_read += !(sharing & FS_SHARE_READ);
    s->deny_write += !(sharing & FS_SHARE_WRITE);
    f->share  = s;
    f->access = access | sharing << 4;
    return FS_OK;
}

static void share_release(nfs_volume *v, fs_file *f)
{
    share_entry *s = f->share;

    if(!s) return;

    unsigned access = f->access & 0x0F, sharing = f->access >> 4;

    s->opens--;
    s->readers -= (access & FS_OPEN_READ) != 0;
    s->writers -= (access & FS_OPEN_WRITE) != 0;
    s->deny_read -= !(sharing & FS_SHARE_READ);
    s->deny_write -= !(sharing & FS_SHARE_WRITE);
    f->share = NULL;

    if(s->opens) return;

    for(share_entry **link = &shares; *link; link = &(*link)->next)
        if(*link == s)
        {
            *link = s->next;
            break;
        }

    v->host.free(s);
}

/** NFSv4's owner @p kind of number @p number, for @p process: its bytes the client's to tell apart. */
static void make_owner(nfs4_owner *owner, char kind, uint32_t number, uint64_t process)
{
    base_memset(owner, 0, sizeof(*owner));
    owner->data[0] = (uint8_t)kind;

    for(int i = 0; i < 4; i++) owner->data[1 + i] = (uint8_t)(number >> (8 * i));

    for(int i = 0; i < 8; i++) owner->data[5 + i] = (uint8_t)(process >> (8 * i));

    owner->length = 13;
}

/**
 * NFSv4's OPEN of @p f, its access and DOS's sharing as share reservations: 4.1's by the file's handle, 4.0's by its
 * name in its directory, a symbolic link's by its target's. Each open has an open owner of its own, so that the server
 * meets two opens of one program as DOS meets them.
 */
static fs_status open_v4(nfs_volume *v, fs_file *f, unsigned access, unsigned sharing)
{
    nfs4_client     *v4 = v->options.v4;
    node            *n  = &v->nodes[f->node - 1];
    nfs4_open_args   args;
    nfs4_open_result opened;
    nfs3_fh          dir;
    uint32_t         status = NFS3_OK;

    base_memset(&args, 0, sizeof(args));
    args.access = ((access & FS_OPEN_WRITE) ? OPEN4_SHARE_ACCESS_WRITE : 0) |
                  ((access & FS_OPEN_READ) || !(access & FS_OPEN_WRITE) ? OPEN4_SHARE_ACCESS_READ : 0);
    args.deny   = ((sharing & FS_SHARE_READ) ? 0 : OPEN4_SHARE_DENY_READ) |
                  ((sharing & FS_SHARE_WRITE) ? 0 : OPEN4_SHARE_DENY_WRITE);
    args.create = NFS4_OPEN_EXISTING;
    args.owner  = &f->owner;
    make_owner(&f->owner, 'O', ++owners, 0);

    char *path = NULL;

    if(v4->minor)
        args.fh = &f->fh;
    else
    {
        const char *at = n->path;

        if(n->link)
        {
            nfs3_fattr attr;
            nfs3_fh    target;
            unsigned   links = 0;

            if(!(path = v->host.allocate(NFSFS_PATH_MAX))) return FS_NO_MEMORY;

            status = resolve(v, n->path, &links, &target, &attr, path);
            at     = path;
        }

        if(status == NFS3_OK) status = directory_of(v, at, &dir);

        args.dir  = &dir;
        args.name = base_strrchr(at, '/') ? base_strrchr(at, '/') + 1 : at;
    }

    if(status == NFS3_OK) NFS_CALL(v, status, nfs4_open(v4, &args, &opened));

    if(path) v->host.free(path);

    if(status != NFS3_OK) return nfsfs_status(status);

    f->stateid = opened.stateid;
    f->attr    = opened.attr;
    f->opened  = true;

    if(opened.fh.length) f->fh = opened.fh;

    return FS_OK;
}

/** Lets NFSv4's lock owners of @p f go, then CLOSE of its open. */
static void close_v4(nfs_volume *v, fs_file *f)
{
    nfs4_client *v4 = v->options.v4;
    uint32_t     status;

    while(f->v4_locks)
    {
        v4_lock *l = f->v4_locks;

        f->v4_locks = l->next;
        NFS_CALL(v, status, nfs4_release_lock_state(v4, &l->state));
        v->host.free(l);
    }

    if(!f->opened) return;

    f->opened = false;
    NFS_CALL(v, status, nfs4_close(v4, &f->fh, &f->owner, &f->stateid));

    if(status != NFS4_OK)
        tell(v, "nfs: %s: CLOSE of %s failed, %s", v->server, v->nodes[f->node - 1].path, nfs4_status_name(status));
}

static fs_status open_file(fs_volume *volume, const fs_entry *entry, unsigned access, unsigned sharing, fs_file **file)
{
    nfs_volume *v       = (nfs_volume *)volume;
    node       *n       = node_of(v, entry->id);
    bool        through = write_through;

    write_through = false;

    if(!n) return FS_NOT_FOUND;

    if(n->type == NF3DIR) return FS_IS_DIRECTORY;

    // Devices, FIFOs and sockets are not opened, as EXT4.IFS opens none.
    if(n->type != NF3REG) return FS_LOCKED;

    fs_file *f = v->host.allocate(sizeof(fs_file));

    if(!f) return FS_NO_MEMORY;

    base_memset(f, 0, sizeof(*f));
    f->volume        = v;
    f->node          = (uint32_t)entry->id;
    f->fh            = n->fh;
    f->write_through = through || v->options.sync;

    // Close-to-open consistency: the open asks the server what the file is now, which NFSv4's OPEN tells.
    uint32_t  status = v->options.v4 ? NFS3_OK : attributes(v, &f->fh, &f->attr);
    fs_status result = nfsfs_status(status);

    if(result == FS_OK && !v->options.v4 && f->attr.type != NF3REG) result = FS_LOCKED;

    if(result == FS_OK) result = share_add(v, f, access, sharing);

    // NFSv4's server keeps the sharing too, so that other computers' programs meet it.
    if(result == FS_OK && v->options.v4 && (result = open_v4(v, f, access, sharing)) != FS_OK) share_release(v, f);

    if(result != FS_OK)
    {
        v->host.free(f);
        return result;
    }

    f->next  = v->files;
    v->files = f;
    *file    = f;
    return FS_OK;
}

static fs_status nfsfs_file_open(fs_volume *volume, const fs_entry *entry, fs_file **file)
{ return open_file(volume, entry, FS_OPEN_READ | FS_OPEN_WRITE, FS_SHARE_READ | FS_SHARE_WRITE, file); }

static fs_status nfsfs_file_open_shared(fs_volume *volume, const fs_entry *entry, unsigned access, unsigned sharing,
                                        fs_file **file)
{ return open_file(volume, entry, access, sharing, file); }

/** The process that calls. */
static uint64_t caller(const nfs_volume *v) { return v->host.process ? v->host.process(v->host.context) : 0; }

/** NFSv4's lock owner of @p process on @p f, made where @p make asks: NULL where it has none. */
static v4_lock *lock_owner_of(nfs_volume *v, fs_file *f, uint64_t process, bool make)
{
    for(v4_lock *l = f->v4_locks; l; l = l->next)
        if(l->process == process) return l;

    v4_lock *l = make ? v->host.allocate(sizeof(v4_lock)) : NULL;

    if(!l) return NULL;

    base_memset(l, 0, sizeof(*l));
    l->process = process;
    make_owner(&l->state.owner, 'L', ++owners, process);
    l->next     = f->v4_locks;
    f->v4_locks = l;
    return l;
}

/** The stateid NFSv4's READ and WRITE carry: the calling process's locks', where it locked, else the open's. */
static const nfs4_stateid *io_stateid(nfs_volume *v, fs_file *f)
{
    v4_lock *l = lock_owner_of(v, f, caller(v), false);

    return l && l->state.has_state ? &l->state.stateid : &f->stateid;
}

/**
 * Whether @p file may read or write @p length bytes from @p start: not while another owner, another open or another
 * process, holds a lock on any of them. NLM's locks are advisory, so servers never refuse a READ or a WRITE: DOS64's
 * own programs meet each other's locks here, as the kernel's locks.c makes them meet on a local disk.
 */
static bool unlocked(const fs_file *file, uint64_t start, uint64_t length)
{
    const share_entry *s = file->share;

    if(!s || !s->locks || !length) return true;

    uint64_t process = caller(file->volume);

    for(const lock_entry *l = s->locks; l; l = l->next)
        if((l->file != file || l->owner != process) && start < l->start + l->length && l->start < start + length)
            return false;

    return true;
}

static fs_status nfsfs_file_read(fs_file *file, uint64_t offset, void *buffer, size_t length, size_t *done)
{
    nfs_volume *v  = file->volume;
    uint8_t    *at = buffer;

    *done = 0;

    if(!unlocked(file, offset, length)) return FS_LOCK_VIOLATION;

    while(length)
    {
        uint32_t count = length < v->options.read_size ? (uint32_t)length : v->options.read_size, got = 0, status;
        bool     eof = false;

        NFS_CALL(v, status,
                 v->options.v4 ? nfs4_read(v->options.v4, &file->fh, io_stateid(v, file), offset, count, at, &got, &eof)
                               : nfs3_read(v->client, &file->fh, offset, count, at, &got, &eof, NULL));

        if(status != NFS3_OK) return *done ? FS_OK : nfsfs_status(status);

        // nfs4j answers a READ past the end with all the bytes asked for, and eof: the file ends where its size,
        // revalidated at the open and moved on by its own writes, says.
        if(eof && offset + got > file->attr.size)
            got = offset < file->attr.size ? (uint32_t)(file->attr.size - offset) : 0;

        *done += got;
        at += got;
        offset += got;
        length -= got;

        if(eof || !got) break;
    }

    return FS_OK;
}

static fs_status nfsfs_file_write(fs_file *file, uint64_t offset, const void *buffer, size_t length, size_t *done)
{
    nfs_volume    *v      = file->volume;
    const uint8_t *at     = buffer;
    uint32_t       stable = file->write_through ? NFS3_FILE_SYNC : NFS3_UNSTABLE;

    *done = 0;

    if(!unlocked(file, offset, length)) return FS_LOCK_VIOLATION;

    forget_parent(v, v->nodes[file->node - 1].path);

    while(length)
    {
        uint32_t count = length < v->options.write_size ? (uint32_t)length : v->options.write_size, written = 0;
        uint32_t committed = NFS3_FILE_SYNC, status;
        uint8_t  verifier[NFS3_WRITEVERF];

        NFS_CALL(v, status,
                 v->options.v4 ? nfs4_write(v->options.v4, &file->fh, io_stateid(v, file), offset, at, count, stable,
                                            &written, &committed, verifier)
                               : nfs3_write(v->client, &file->fh, offset, at, count, stable, &written, &committed,
                                            verifier, NULL));

        if(status != NFS3_OK) return nfsfs_status(status);

        if(!written) return FS_IO_ERROR;

        // What came back FILE_SYNC is on the server's disk; the rest is committed later, and a server that changed
        // its verifier between two writes may have lost the first.
        if(committed != NFS3_FILE_SYNC)
        {
            if(!file->verified)
            {
                base_memcpy(file->verifier, verifier, NFS3_WRITEVERF);
                file->verified = true;
            }
            else if(base_memcmp(file->verifier, verifier, NFS3_WRITEVERF))
                file->lost = true;

            file->unstable = true;
        }

        if(offset + written > file->attr.size) file->attr.size = offset + written;

        *done += written;
        at += written;
        offset += written;
        length -= written;
    }

    return FS_OK;
}

static fs_status nfsfs_file_truncate(fs_file *file, uint64_t size)
{
    nfs_volume *v = file->volume;
    nfs3_sattr  set;
    uint32_t    status;

    base_memset(&set, 0, sizeof(set));
    set.set_size = true;
    set.size     = size;
    forget_parent(v, v->nodes[file->node - 1].path);
    NFS_CALL(v, status,
             v->options.v4 ? nfs4_setattr(v->options.v4, &file->fh, file->opened ? &file->stateid : NULL, &set)
                           : nfs3_setattr(v->client, &file->fh, &set, NULL, NULL));

    if(status == NFS3_OK) file->attr.size = size;

    return nfsfs_status(status);
}

int nfsfs_commit(fs_file *file)
{
    nfs_volume *v = file->volume;

    if(!file->unstable && !file->lost) return 0;

    uint8_t  verifier[NFS3_WRITEVERF];
    uint32_t status;

    NFS_CALL(v, status,
             v->options.v4 ? nfs4_commit(v->options.v4, &file->fh, 0, 0, verifier)
                           : nfs3_commit(v->client, &file->fh, 0, 0, verifier));

    if(status != NFS3_OK)
    {
        tell(v, "nfs: %s: COMMIT of %s failed, %s", v->server, v->nodes[file->node - 1].path, nfs4_status_name(status));
        return nfs4_error(status);
    }

    bool lost = file->lost || (file->verified && base_memcmp(file->verifier, verifier, NFS3_WRITEVERF));

    file->unstable = false;
    file->verified = false;
    file->lost     = false;

    if(lost)
    {
        tell(v, "nfs: %s restarted: what was written to %s may be lost", v->server, v->nodes[file->node - 1].path);
        return ERROR_WRITE_FAULT;
    }

    return 0;
}

void nfsfs_attributes(fs_file *file, uint64_t *size, fs_time *created, fs_time *modified, fs_time *accessed)
{
    *size = file->attr.size;
    time_of(file->volume, &file->attr.mtime, modified);
    time_of(file->volume, &file->attr.atime, accessed);

    if(file->attr.has_create)
        time_of(file->volume, &file->attr.create, created);
    else
        *created = *modified;
}

void nfsfs_write_through_next(bool through) { write_through = through; }

static void nfsfs_file_close(fs_file *file)
{
    nfs_volume *v = file->volume;

    // NFS.IFS committed the file before, to tell a failure; this commits what is left after a failed one.
    nfsfs_commit(file);
    unlock_all(v, file, true, 0);

    if(v->options.v4) close_v4(v, file);

    share_release(v, file);

    for(fs_file **link = &v->files; *link; link = &(*link)->next)
        if(*link == file)
        {
            *link = file->next;
            break;
        }

    v->host.free(file);
}

/** NFSv4 creates a file by a GUARDED OPEN, closed at once: the file is opened again as DOS opens it. */
static uint32_t create_v4(nfs_volume *v, const nfs3_fh *dir, const char *name, uint32_t mode, nfs3_fh *fh,
                          nfs3_fattr *attr)
{
    nfs4_client     *v4 = v->options.v4;
    nfs4_owner       owner;
    nfs4_open_result opened;
    uint32_t         status, closed;

    make_owner(&owner, 'C', ++owners, 0);

    nfs4_open_args args = {dir,  name,  NULL, OPEN4_SHARE_ACCESS_READ, OPEN4_SHARE_DENY_NONE, NFS4_OPEN_GUARDED,
                           mode, &owner};

    NFS_CALL(v, status, nfs4_open(v4, &args, &opened));

    if(status != NFS4_OK) return status;

    *fh   = opened.fh;
    *attr = opened.attr;
    NFS_CALL(v, closed, nfs4_close(v4, &opened.fh, &owner, &opened.stateid));
    (void)closed;
    return NFS4_OK;
}

static fs_status nfsfs_create(fs_volume *volume, const fs_entry *directory, const char *name, uint8_t attributes,
                              fs_entry *created)
{
    nfs_volume *v   = (nfs_volume *)volume;
    node       *dir = node_of(v, directory->id);
    char        path[NFSFS_PATH_MAX];
    nfs3_sattr  set;
    nfs3_fh     fh;
    nfs3_fattr  attr;
    uint32_t    status;

    if(!dir) return FS_NOT_FOUND;

    if(!join(dir->path, name, path, sizeof(path))) return FS_NAME_INVALID;

    base_memset(&set, 0, sizeof(set));
    set.set_mode = true;
    attr.type    = NFS3_NONE;
    fh.length    = 0;
    forget(v, (uint32_t)directory->id);

    if(attributes & FS_ATTR_DIRECTORY)
    {
        set.mode = MODE_DIRECTORY;
        NFS_CALL(v, status,
                 v->options.v4 ? nfs4_mkdir(v->options.v4, &dir->fh, name, set.mode, &fh, &attr)
                               : nfs3_mkdir(v->client, &dir->fh, name, &set, &fh, &attr));
    }
    else
    {
        set.mode = (attributes & FS_ATTR_READ_ONLY) ? MODE_READ_ONLY : MODE_FILE;

        if(v->options.v4)
            status = create_v4(v, &dir->fh, name, set.mode, &fh, &attr);
        else
            NFS_CALL(v, status, nfs3_create(v->client, &dir->fh, name, NFS3_GUARDED, &set, NULL, &fh, &attr));
    }

    if(status != NFS3_OK) return nfsfs_status(status);

    if(!fh.length || attr.type == NFS3_NONE)
    {
        nfs3_fh dir_fh = dir->fh;

        if((status = look_up(v, &dir_fh, name, &fh, &attr)) != NFS3_OK) return nfsfs_status(status);
    }

    uint32_t id = intern(v, path);

    if(!id) return FS_NO_MEMORY;

    node *n = &v->nodes[id - 1];

    n->fh   = fh;
    n->type = (uint8_t)attr.type;
    n->link = false;
    entry_from(v, id, (uint32_t)directory->id, name, &attr, created);
    return FS_OK;
}

static fs_status nfsfs_remove(fs_volume *volume, const fs_entry *entry)
{
    nfs_volume *v = (nfs_volume *)volume;
    node       *n = node_of(v, entry->id);
    char        parent[NFSFS_PATH_MAX];
    nfs3_fh     dir;
    uint32_t    status;

    if(!n || entry->id == ROOT_ID) return FS_LOCKED;

    const char *name = split(n->path, parent, sizeof(parent));

    if((status = directory_of(v, n->path, &dir)) != NFS3_OK) return nfsfs_status(status);

    forget_parent(v, n->path);

    // A symbolic link goes itself, never what it points to. NFSv4's REMOVE takes files and directories alike.
    if(v->options.v4)
    {
        NFS_CALL(v, status, nfs4_remove(v->options.v4, &dir, name));

        if(n->type == NF3DIR && !n->link) forget(v, (uint32_t)entry->id);
    }
    else if(n->type == NF3DIR && !n->link)
    {
        NFS_CALL(v, status, nfs3_rmdir(v->client, &dir, name));
        forget(v, (uint32_t)entry->id);
    }
    else
        NFS_CALL(v, status, nfs3_remove(v->client, &dir, name));

    return nfsfs_status(status);
}

/** Moves every path the volume knows from below @p from to below @p to, as a directory's renaming does. */
static fs_status move_paths(nfs_volume *v, const char *from, const char *to)
{
    size_t from_length = base_strlen(from);

    for(uint32_t i = 0; i < v->count; i++)
    {
        node       *n    = &v->nodes[i];
        const char *rest = n->path + from_length;

        if(base_strncmp(n->path, from, from_length) || (*rest && *rest != '/')) continue;

        size_t length = base_strlen(to) + base_strlen(rest) + 1;
        char  *path   = v->host.allocate(length);

        if(!path) return FS_NO_MEMORY;

        base_strlcpy(path, to, length);
        base_strlcat(path, rest, length);
        v->host.free(n->path);
        n->path = path;
    }

    rehash(v);
    return FS_OK;
}

static fs_status nfsfs_rename(fs_volume *volume, const fs_entry *entry, const fs_entry *directory, const char *name,
                              fs_entry *renamed)
{
    nfs_volume *v  = (nfs_volume *)volume;
    node       *n  = node_of(v, entry->id);
    node       *to = node_of(v, directory->id);
    char        parent[NFSFS_PATH_MAX], path[NFSFS_PATH_MAX], old_path[NFSFS_PATH_MAX];
    nfs3_fh     from_fh, to_fh;
    uint32_t    status;

    if(!n || !to || entry->id == ROOT_ID) return FS_LOCKED;

    // DOS's rename never replaces a file, as NFS's does: another of the name, without regard to case, refuses it.
    fs_entry *found = v->host.allocate(sizeof(fs_entry));

    if(!found) return FS_NO_MEMORY;

    fs_status exists = fs_lookup(volume, directory, name, found);
    bool      other  = exists == FS_OK && found->id != entry->id;

    v->host.free(found);

    if(other) return FS_EXISTS;

    if(exists != FS_OK && exists != FS_NOT_FOUND) return exists;

    n  = node_of(v, entry->id);
    to = node_of(v, directory->id);

    const char *old_name = split(n->path, parent, sizeof(parent));

    if(!join(to->path, name, path, sizeof(path))) return FS_NAME_INVALID;

    if((status = directory_of(v, n->path, &from_fh)) != NFS3_OK) return nfsfs_status(status);

    to_fh = to->fh;
    base_strlcpy(old_path, n->path, sizeof(old_path));
    NFS_CALL(v, status,
             v->options.v4 ? nfs4_rename(v->options.v4, &from_fh, old_name, &to_fh, name)
                           : nfs3_rename(v->client, &from_fh, old_name, &to_fh, name));

    if(status != NFS3_OK) return nfsfs_status(status);

    // Every listing may hold what moved.
    forget_all(v);

    uint32_t had = find(v, path);

    // A name the volume met before, which the server let the rename take, is the moved one's now.
    if(had && had != entry->id)
    {
        char gone[NFSFS_PATH_MAX];

        base_snprintf(gone, sizeof(gone), "%s\x01%u", path, had);
        move_paths(v, path, gone);
    }

    fs_status moved = move_paths(v, old_path, path);

    if(moved != FS_OK) return moved;

    nfs3_fattr attr;

    n = node_of(v, entry->id);

    if((status = attributes(v, &n->fh, &attr)) != NFS3_OK) return nfsfs_status(status);

    entry_from(v, (uint32_t)entry->id, (uint32_t)directory->id, name, &attr, renamed);
    return FS_OK;
}

static fs_status nfsfs_set_attributes(fs_volume *volume, const fs_entry *entry, uint8_t wanted)
{
    nfs_volume *v = (nfs_volume *)volume;
    node       *n = node_of(v, entry->id);
    nfs3_fattr  attr;
    uint32_t    status;

    if(!n) return FS_NOT_FOUND;

    if((status = attributes(v, &n->fh, &attr)) != NFS3_OK) return nfsfs_status(status);

    // Hidden, system and archive are not kept by NFS: setting them changes nothing. Read-only takes "w" from all
    // three, and its clearing gives the owner's.
    if(attr.type != NF3REG || ((wanted & FS_ATTR_READ_ONLY) != 0) == !writable(v, &attr)) return FS_OK;

    nfs3_sattr set;

    base_memset(&set, 0, sizeof(set));
    set.set_mode = true;
    set.mode =
        (wanted & FS_ATTR_READ_ONLY) ? (attr.mode & 07777 & ~MODE_ALL_WRITE) : ((attr.mode & 07777) | MODE_OWNER_WRITE);
    forget_parent(v, n->path);
    NFS_CALL(v, status,
             v->options.v4 ? nfs4_setattr(v->options.v4, &n->fh, NULL, &set)
                           : nfs3_setattr(v->client, &n->fh, &set, NULL, NULL));
    return nfsfs_status(status);
}

static fs_status nfsfs_set_times(fs_volume *volume, const fs_entry *entry, const fs_time *created,
                                 const fs_time *modified, const fs_time *accessed)
{
    nfs_volume *v = (nfs_volume *)volume;
    node       *n = node_of(v, entry->id);
    nfs3_sattr  set;
    uint32_t    status;

    (void)created;  // NFSv3 has no creation time to set.

    if(!n) return FS_NOT_FOUND;

    if(!modified && !accessed) return FS_OK;

    base_memset(&set, 0, sizeof(set));

    if(modified)
    {
        set.set_mtime = NFS3_SET_TO_CLIENT_TIME;
        set.mtime     = nfs_time_of(v, modified);
    }

    if(accessed)
    {
        set.set_atime = NFS3_SET_TO_CLIENT_TIME;
        set.atime     = nfs_time_of(v, accessed);
    }

    forget_parent(v, n->path);
    NFS_CALL(v, status,
             v->options.v4 ? nfs4_setattr(v->options.v4, &n->fh, NULL, &set)
                           : nfs3_setattr(v->client, &n->fh, &set, NULL, NULL));
    return nfsfs_status(status);
}

static fs_status nfsfs_flush(fs_volume *volume)
{
    nfs_volume *v      = (nfs_volume *)volume;
    fs_status   result = FS_OK;

    for(fs_file *f = v->files; f; f = f->next)
        if(nfsfs_commit(f)) result = FS_IO_ERROR;

    return result;
}

// Locks: NLM's, unmonitored.

/** NLM's owner of @p process's locks: the machine's name and the process's whole id. */
static uint32_t owner_of(const nfs_volume *v, uint64_t process, uint8_t *owner, size_t size)
{
    size_t length = base_strlen(v->machine);

    if(length + sizeof(process) > size) length = size - sizeof(process);

    base_memcpy(owner, v->machine, length);

    for(size_t i = 0; i < sizeof(process); i++) owner[length + i] = (uint8_t)(process >> (8 * i));

    return (uint32_t)(length + sizeof(process));
}

static uint32_t nlm_call(nfs_volume *v, oncrpc_client *client, const fs_file *f, uint64_t process, uint64_t start,
                         uint64_t length, bool lock)
{
    uint8_t   owner[ONCRPC_MACHINE_NAME_MAX + 8];
    nlm_range range = {v->machine,       &f->fh, owner, owner_of(v, process, owner, sizeof(owner)),
                       (int32_t)process, start,  length};

    return lock ? nlm_nm_lock(client, &range, true, false, false, v->options.state) : nlm_unlock(client, &range);
}

/** Lets the server's lock of @p length bytes from @p start go: NFSv4's LOCKU by the process's owner, or NLM's. */
static void unlock_range(nfs_volume *v, fs_file *f, uint64_t process, uint64_t start, uint64_t length)
{
    if(v->options.v4)
    {
        v4_lock *l = lock_owner_of(v, f, process, false);
        uint32_t status;

        if(l && l->state.has_state) NFS_CALL(v, status, nfs4_locku(v->options.v4, &f->fh, &l->state, start, length));

        return;
    }

    oncrpc_client *client = v->host.lock_manager ? v->host.lock_manager(v->host.context) : NULL;

    if(client) nlm_call(v, client, f, process, start, length, false);
}

static void unlock_all(nfs_volume *v, fs_file *f, bool any_owner, uint64_t owner)
{
    share_entry *s = f->share;

    if(!s) return;

    for(lock_entry **link = &s->locks; *link;)
    {
        lock_entry *l = *link;

        if(l->file != f || (!any_owner && l->owner != owner))
        {
            link = &l->next;
            continue;
        }

        unlock_range(v, f, l->owner, l->start, l->length);
        *link = l->next;
        v->host.free(l);
    }
}

void nfsfs_unlock_process(fs_file *file, uint64_t process) { unlock_all(file->volume, file, false, process); }

/**
 * NFSv4's LOCK of @p length bytes from @p start for @p process: exclusive where the file is open for writing, shared
 * where it is open for reading alone, as servers take a write lock only through an open that writes.
 */
static fs_status lock_v4(nfs_volume *v, fs_file *f, uint64_t process, uint64_t start, uint64_t length)
{
    v4_lock    *l = lock_owner_of(v, f, process, true);
    nfs4_denied denied;
    uint32_t    status;

    if(!l) return FS_NO_MEMORY;

    NFS_CALL(v, status,
             nfs4_lock(v->options.v4, &f->fh, &l->state, &f->owner, &f->stateid, (f->access & FS_OPEN_WRITE) != 0,
                       start, length, &denied));

    if(status == NFS4_OK) return FS_OK;

    fs_status result = nfsfs_status(status);

    if(result == FS_UNSUPPORTED && !v->told_no_locks)
    {
        tell(v, "nfs: %s takes no locks: locks are not supported", v->server);
        v->told_no_locks = true;
    }
    else if(result != FS_LOCK_VIOLATION)
        tell(v, "nfs: %s: a lock on %s failed, %s", v->server, v->nodes[f->node - 1].path, nfs4_status_name(status));

    return result;
}

static fs_status nfsfs_file_lock(fs_file *file, uint64_t start, uint64_t length, bool lock)
{
    nfs_volume  *v     = file->volume;
    share_entry *s     = file->share;
    uint64_t     owner = caller(v);

    // NLM's length 0 runs to the end of the file; DOS's locks nothing.
    if(!s || !length) return FS_OK;

    if(!lock)
    {
        for(lock_entry **link = &s->locks; *link; link = &(*link)->next)
        {
            lock_entry *l = *link;

            if(l->file != file || l->owner != owner || l->start != start || l->length != length) continue;

            unlock_range(v, file, l->owner, start, length);
            *link = l->next;
            v->host.free(l);
            return FS_OK;
        }

        return FS_LOCK_VIOLATION;
    }

    // A range that overlaps one DOS64 has locked already is refused here, as NLM would merge two of one owner.
    for(lock_entry *l = s->locks; l; l = l->next)
        if(start < l->start + l->length && l->start < start + length) return FS_LOCK_VIOLATION;

    if(v->options.v4)
    {
        fs_status locked = lock_v4(v, file, owner, start, length);

        if(locked != FS_OK) return locked;

        lock_entry *l = v->host.allocate(sizeof(*l));

        if(!l)
        {
            unlock_range(v, file, owner, start, length);
            return FS_NO_MEMORY;
        }

        *l       = (lock_entry){s->locks, file, owner, start, length};
        s->locks = l;
        return FS_OK;
    }

    oncrpc_client *client = v->host.lock_manager ? v->host.lock_manager(v->host.context) : NULL;

    if(!client)
    {
        if(!v->told_no_locks) tell(v, "nfs: %s runs no lock manager: locks are not supported", v->server);

        v->told_no_locks = true;
        return FS_UNSUPPORTED;
    }

    uint32_t status;
    uint32_t waited = 0;

    while((status = nlm_call(v, client, file, owner, start, length, true)) == NLM4_DENIED_GRACE_PERIOD &&
          waited < GRACE_MS && v->host.wait)
    {
        v->host.wait(v->host.context, GRACE_RETRY_MS);
        waited += GRACE_RETRY_MS;
    }

    if(status != NLM4_GRANTED)
    {
        int error = nlm_error(status);

        if(error != ERROR_LOCK_VIOLATION)
            tell(v, "nfs: %s: a lock on %s failed, %s", v->server, v->nodes[file->node - 1].path,
                 nlm_status_name(status));

        if(error == ERROR_NOT_SUPPORTED && !v->told_no_locks)
        {
            tell(v, "nfs: %s runs no lock manager: locks are not supported", v->server);
            v->told_no_locks = true;
        }

        switch(error)
        {
            case ERROR_LOCK_VIOLATION:
                return FS_LOCK_VIOLATION;
            case ERROR_NOT_SUPPORTED:
                return FS_UNSUPPORTED;
            case ERROR_WRITE_PROTECT:
                return FS_READ_ONLY;
            case ERROR_NOT_READY:
                return FS_NOT_READY;
            default:
                return FS_IO_ERROR;
        }
    }

    lock_entry *l = v->host.allocate(sizeof(*l));

    if(!l)
    {
        nlm_call(v, client, file, owner, start, length, false);
        return FS_NO_MEMORY;
    }

    *l       = (lock_entry){s->locks, file, owner, start, length};
    s->locks = l;
    return FS_OK;
}

const fs_driver nfsfs_driver = {
    .name             = "NFS",
    .mount            = nfsfs_mount_device,
    .unmount          = nfsfs_unmount,
    .info             = nfsfs_info,
    .root             = nfsfs_root,
    .dir_open         = nfsfs_dir_open,
    .dir_read         = nfsfs_dir_read,
    .dir_close        = nfsfs_dir_close,
    .file_open        = nfsfs_file_open,
    .file_read        = nfsfs_file_read,
    .file_write       = nfsfs_file_write,
    .file_truncate    = nfsfs_file_truncate,
    .file_close       = nfsfs_file_close,
    .create           = nfsfs_create,
    .remove           = nfsfs_remove,
    .rename           = nfsfs_rename,
    .set_attributes   = nfsfs_set_attributes,
    .set_times        = nfsfs_set_times,
    .flush            = nfsfs_flush,
    .file_open_shared = nfsfs_file_open_shared,
    .file_lock        = nfsfs_file_lock,
};

fs_status nfsfs_mount(oncrpc_client *client, const nfsfs_options *options, const nfsfs_host *host, fs_volume **volume)
{
    nfs_volume *v = host->allocate(sizeof(nfs_volume));

    if(!v) return FS_NO_MEMORY;

    base_memset(v, 0, sizeof(*v));
    v->base.driver             = &nfsfs_driver;
    v->base.device.sector_size = 512;
    v->base.device.read_only   = false;
    v->base.device.allocate    = host->allocate;
    v->base.device.free        = host->free;
    v->client                  = client;
    v->host                    = *host;
    v->options                 = *options;
    base_strlcpy(v->server, options->server, sizeof(v->server));
    base_strlcpy(v->export_path, options->export_path, sizeof(v->export_path));
    base_strlcpy(v->machine, options->machine, sizeof(v->machine));
    v->options.server      = v->server;
    v->options.export_path = v->export_path;
    v->options.machine     = v->machine;

    if(!v->options.read_size) v->options.read_size = 4096;

    if(!v->options.write_size) v->options.write_size = 4096;

    // The label is the export's last name; the serial number is made from its file system's id.
    const char *last = base_strrchr(v->export_path, '/');

    base_strlcpy(v->label, last && last[1] ? last + 1 : v->server, sizeof(v->label));

    uint32_t status = attributes(v, &v->options.root, &v->root_attr);

    if(status == NFS3_OK && v->root_attr.type != NF3DIR) status = NFS3ERR_NOTDIR;

    if(status != NFS3_OK || intern(v, "") != ROOT_ID)
    {
        for(uint32_t i = 0; i < v->count; i++) host->free(v->nodes[i].path);

        if(v->nodes) host->free(v->nodes);

        host->free(v);
        return status != NFS3_OK ? nfsfs_status(status) : FS_NO_MEMORY;
    }

    v->serial =
        (uint32_t)(v->root_attr.fsid ^ (v->root_attr.fsid >> 32)) ^ (uint32_t)(v->root_attr.fileid * 2654435761u);

    if(!v->serial) v->serial = 1;

    v->nodes[0].fh   = v->options.root;
    v->nodes[0].type = NF3DIR;
    *volume          = &v->base;
    return FS_OK;
}