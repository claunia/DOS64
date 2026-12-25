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
 * @file afpfs.c
 * @brief An AFP volume as a DOS64 volume (D398).
 *
 * Every catalog node the volume meets gets a number of lib/fs's, which entries carry: the node's directory ID and its
 * name as the server spells it, and a directory's own ID, which AFP keeps through renames, so that a directory's
 * entries stay where they were when it is renamed or moved. A directory's listing, FPEnumerateExt2's (or the version's
 * enumeration), is kept while its modification date and the count of its offspring stay as they were, with each name
 * composed and turned into UTF-8 and given an 8.3 alias, as NFS.IFS's are; a name DOS cannot take is shown by its alias
 * alone.
 *
 * Only data forks are opened. A file that is replaced is truncated in place, so that its resource fork, its Finder
 * information and its creation date stay; a new one is FPCreateFile's soft create, whose type and creator the server
 * chooses. Sharing modes are FPOpenFork's deny modes, which the server keeps against every open, DOS64's own included.
 * Byte-range locks are the server's, on the fork's open; DOS64's own are checked first, so that DOS's rules (an
 * overlapping range refused, an unlock naming exactly a locked range) hold whatever the server merges. Times are the
 * server's seconds since 2000, its clock's offset from DOS64's UTC taken away.
 *
 * A call that finds the connection lost has it made again once, by the host, and is sent again. When the server took
 * the old session's forks with its token they stay as they were; otherwise the forks opened without deny modes or locks
 * are opened again, and the others fail with ERROR_NOT_READY from then on.
 */

#include "afpfs.h"

#include <stdarg.h>

#include <base/format.h>
#include <base/string.h>
#include <dos64/ifs.h>
#include <fs/names.h>

#include "afpname.h"
#include "afpproto.h"

#define ROOT_ID         1
#define BUCKETS         1024
#define CACHED          4            ///< Directories whose listings a volume keeps.
#define CLUSTER         4096         ///< The size of a cluster, as DOS64 counts space on a network drive.
#define ENUMERATE_COUNT 256          ///< Entries one enumeration asks for.
#define AFP_EPOCH       946684800    ///< 2000-01-01 00:00:00 UTC, AFP's times' start, in seconds since 1970.
#define USER_WRITE      0x04000000u  ///< FPUnixPrivs' access rights: the user's write bit (UARights).
#define READ_ONLY_BITS  (AFP_ATTR_WRITE_INHIBIT | AFP_ATTR_RENAME_INHIBIT | AFP_ATTR_DELETE_INHIBIT)

#define ERROR_FILENAME_EXCED_RANGE 206  ///< OS/2's, for a name longer than the server takes.

/** A catalog node the volume met. */
typedef struct
{
    char    *name;    ///< As the server spells it; "" for the root.
    uint16_t length;  ///< Of @c name, in bytes.
    uint32_t parent;  ///< The ID of the directory holding it.
    uint32_t id;      ///< Its node ID: a directory's ID.
    uint32_t next;    ///< The next in its hash chain.
    bool     directory;
    bool     read_only_at_close;  ///< Created read-only: made so when its creator's open closes.
} node;

/** An entry of a listing. */
typedef struct
{
    uint32_t node;
    uint32_t name;  ///< Where the listing's names have the name it is shown by.
    uint8_t  attributes;
    uint64_t size;
    fs_time  created, modified;
    char     alias[FS_SHORT_UTF8];
} item;

/** A directory's entries, with their aliases. */
typedef struct listing
{
    struct listing     *next;  ///< The next in its volume's cache.
    unsigned            refs;  ///< Searches that hold it.
    bool                cached;
    uint32_t            directory;  ///< The node listed.
    const nls_codepage *codepage;   ///< The one its aliases were made in.
    int32_t             modified;   ///< The directory's modification date when it was listed,
    uint32_t            offspring;  ///< and its offspring.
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

typedef struct afp_vol
{
    fs_volume     base;
    afp_client   *client;
    afpfs_host    host;
    afpfs_options options;
    char          server[256];
    char          label[256];
    uint32_t      serial;
    uint32_t      root;  ///< The directory ID of the drive's root.
    bool          unix_privileges, read_only;
    uint16_t      file_bitmap, dir_bitmap;

    node    *nodes;  ///< Of each number, from ROOT_ID: nodes[number - 1].
    uint32_t count, capacity;
    uint32_t buckets[BUCKETS];

    listing        *listings;  ///< The cache, the most recently used first.
    struct fs_file *files;     ///< The files open on it.
    lock_entry     *locks;     ///< The locks DOS64 holds on them.
} afp_vol;

struct fs_dir
{
    afp_vol *volume;
    listing *listing;
    uint32_t next;
};

struct fs_file
{
    afp_vol        *volume;
    struct fs_file *next;  ///< The next open on the volume.
    uint32_t        node;
    uint16_t        fork;  ///< FPOpenFork's reference.
    uint16_t        mode;  ///< FPOpenFork's access and deny modes.
    bool            lost;  ///< The connection was made again without the fork: every call fails.
    uint64_t        size;
    int32_t         created, modified;
};

static void tell(afp_vol *v, const char *format, ...) __attribute__((format(printf, 2, 3)));

static void tell(afp_vol *v, const char *format, ...)
{
    char    message[256];
    va_list args;

    if(!v->host.log) return;

    va_start(args, format);
    base_vsnprintf(message, sizeof(message), format, args);
    va_end(args);
    v->host.log(v->host.context, message);
}

/** The DOS error of the last call that lib/fs has no status for, kept for afpfs_take_error(). */
static int pending_error;

int afpfs_take_error(void)
{
    int error = pending_error;

    pending_error = 0;
    return error;
}

/** Whether @p result tells that the connection or the session was lost. */
static bool lost_connection(int32_t result)
{
    return result == AFP_E_DSI(DSI_E_TRANSPORT) || result == AFP_E_DSI(DSI_E_CLOSED) ||
           result == AFP_E_DSI(DSI_E_BAD_REPLY) || result == AFP_SESS_CLOSED || result == AFP_ASP_SESS_CLOSED;
}

/** Keeps @p error for the entry points, which give it instead of the adapter's general failure. */
static fs_status kept(int error)
{
    pending_error = error;
    return FS_IO_ERROR;
}

fs_status afpfs_status(int32_t result)
{
    if(lost_connection(result)) return FS_NOT_READY;

    switch(result)
    {
        case AFP_NO_ERR:
            return FS_OK;
        case AFP_ACCESS_DENIED:
        case AFP_OBJECT_LOCKED:
        case AFP_CANT_MOVE:
        case AFP_OBJECT_TYPE_ERR:
        case AFP_CANT_RENAME:
            // lib/fs's FS_LOCKED is ERROR_ACCESS_DENIED through drivers/fs's adapter.
            return FS_LOCKED;
        case AFP_OBJECT_NOT_FOUND:
            return FS_NOT_FOUND;
        case AFP_DIR_NOT_FOUND:
            return FS_NOT_DIRECTORY;
        case AFP_OBJECT_EXISTS:
            return FS_EXISTS;
        case AFP_DISK_FULL:
        case AFP_DISK_QUOTA_EXCEEDED:
        case AFP_E_OUT_OF_RANGE:
            return FS_NO_SPACE;
        case AFP_VOL_LOCKED:
            return FS_READ_ONLY;
        case AFP_DIR_NOT_EMPTY:
            return FS_NOT_EMPTY;
        case AFP_CALL_NOT_SUPPORTED:
            return FS_UNSUPPORTED;
        case AFP_DENY_CONFLICT:
        case AFP_FILE_BUSY:
            return FS_SHARING_VIOLATION;
        case AFP_LOCK_ERR:
        case AFP_RANGE_OVERLAP:
        case AFP_RANGE_NOT_LOCKED:
            return FS_LOCK_VIOLATION;
        case AFP_E_BAD_NAME:
            return FS_NAME_INVALID;
        case AFP_E_NO_MEMORY:
            return FS_NO_MEMORY;
        case AFP_TOO_MANY_FILES_OPEN:
            return kept(ERROR_TOO_MANY_OPEN_FILES);
        case AFP_NO_MORE_LOCKS:
            return kept(ERROR_SHARING_BUFFER_EXCEEDED);
        case AFP_PARAM_ERR:
            return kept(ERROR_INVALID_PARAMETER);
        case AFP_E_NAME_TOO_LONG:
            return kept(ERROR_FILENAME_EXCED_RANGE);
        default:
            return FS_IO_ERROR;
    }
}

/** The status of @p result, a failure the adapter makes general logged with what was asked. */
static fs_status failed(afp_vol *v, int32_t result, const char *what)
{
    fs_status status = afpfs_status(result);

    if(status == FS_IO_ERROR && !pending_error)
        tell(v, "afp: %s: %s failed, result %ld", v->server, what, (long)result);

    return status;
}

/// Calls on the session.

static void reopen_forks(afp_vol *v);

/**
 * Whether a call is to be made again: once, after the host made the connection again, where the connection or the
 * session was lost.
 */
static bool again(afp_vol *v, int32_t result, bool *tried)
{
    if(!lost_connection(result) || *tried || !v->host.reconnect) return false;

    *tried = true;

    uint16_t volume = v->options.volume;
    bool     forks  = false;

    if(!v->host.reconnect(v->host.context, &volume, &forks)) return false;

    v->options.volume = volume;

    if(!forks) reopen_forks(v);

    return true;
}

static void busy(afp_vol *v, bool on)
{
    if(v->host.busy) v->host.busy(v->host.context, on);
}

#define AFP_CALL(v, result, call)               \
    do                                          \
    {                                           \
        bool tried_ = false;                    \
        do                                      \
        {                                       \
            busy((v), true);                    \
            (result) = (call);                  \
            busy((v), false);                   \
        } while(again((v), (result), &tried_)); \
    } while(0)

/// Times: AFP's are the server's seconds since 2000; DOS keeps local time.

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

/** An AFP time as DOS's local time; never set, DOS's earliest. */
static void time_of(const afp_vol *v, int32_t t, fs_time *out)
{
    if(t == AFP_TIME_NEVER)
    {
        *out = (fs_time){1980, 1, 1, 0, 0, 0, 0};
        return;
    }

    int64_t seconds = (int64_t)t + AFP_EPOCH - v->options.offset;

    if(v->host.to_local) seconds = v->host.to_local(seconds);

    int64_t  days = seconds >= 0 ? seconds / 86400 : (seconds - 86399) / 86400;
    int64_t  rest = seconds - days * 86400, year;
    unsigned month, day;

    date_from_days(days, &year, &month, &day);

    if(year < 1980) year = 1980, month = 1, day = 1, rest = 0;

    *out = (fs_time){(uint16_t)year,
                     (uint8_t)month,
                     (uint8_t)day,
                     (uint8_t)(rest / 3600),
                     (uint8_t)(rest / 60 % 60),
                     (uint8_t)(rest % 60),
                     0};
}

static int32_t afp_time_of(const afp_vol *v, const fs_time *t)
{
    int64_t seconds = days_from_date(t->year, t->month, t->day) * 86400 + t->hour * 3600 + t->minute * 60 + t->second;

    if(v->host.from_local) seconds = v->host.from_local(seconds);

    seconds = seconds - AFP_EPOCH + v->options.offset;

    if(seconds <= -0x7FFFFFFFll) seconds = -0x7FFFFFFFll;

    if(seconds > 0x7FFFFFFFll) seconds = 0x7FFFFFFFll;

    return (int32_t)seconds;
}

/// The numbers of catalog nodes.

static uint32_t hash(uint32_t parent, const char *name, size_t length)
{
    uint32_t h = 2166136261u ^ parent;

    for(size_t i = 0; i < length; i++) h = (h ^ (uint8_t)name[i]) * 16777619u;

    return h % BUCKETS;
}

static node *node_of(afp_vol *v, uint64_t id) { return id >= ROOT_ID && id <= v->count ? &v->nodes[id - 1] : NULL; }

/** The number of @p name in directory @p parent, or 0 when the volume never met it. */
static uint32_t find(const afp_vol *v, uint32_t parent, const char *name, size_t length)
{
    for(uint32_t id = v->buckets[hash(parent, name, length)]; id; id = v->nodes[id - 1].next)
    {
        const node *n = &v->nodes[id - 1];

        if(id != ROOT_ID && n->parent == parent && n->length == length && !base_memcmp(n->name, name, length))
            return id;
    }

    return 0;
}

/** The number of @p name in directory @p parent, given one when it has none: 0 when there is no memory. */
static uint32_t intern(afp_vol *v, uint32_t parent, const char *name, size_t length)
{
    uint32_t id = find(v, parent, name, length);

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

    char *copy = v->host.allocate(length + 1);

    if(!copy) return 0;

    base_memcpy(copy, name, length);
    copy[length] = 0;

    uint32_t h = hash(parent, name, length);
    node    *n = &v->nodes[v->count];

    base_memset(n, 0, sizeof(*n));
    n->name       = copy;
    n->length     = (uint16_t)length;
    n->parent     = parent;
    n->next       = v->buckets[h];
    v->buckets[h] = ++v->count;
    return v->count;
}

/** Rebuilds the hash chains, after names changed. */
static void rehash(afp_vol *v)
{
    base_memset(v->buckets, 0, sizeof(v->buckets));

    for(uint32_t i = 0; i < v->count; i++)
    {
        uint32_t h = hash(v->nodes[i].parent, v->nodes[i].name, v->nodes[i].length);

        v->nodes[i].next = v->buckets[h];
        v->buckets[h]    = i + 1;
    }
}

/** Where calls find node @p id: its directory's ID and its name, or the root's own ID and no name. */
static void address(const afp_vol *v, uint32_t id, uint32_t *dir, const char **name, size_t *length)
{
    const node *n = &v->nodes[id - 1];

    if(id == ROOT_ID)
    {
        *dir    = v->root;
        *name   = "";
        *length = 0;
        return;
    }

    *dir    = n->parent;
    *name   = n->name;
    *length = n->length;
}

/// Listings.

static void listing_free(afp_vol *v, listing *l)
{
    if(l->items) v->host.free(l->items);

    if(l->names) v->host.free(l->names);

    v->host.free(l);
}

/** Takes @p l out of its volume's cache: freed at once, or when its last search ends. */
static void listing_drop(afp_vol *v, listing *l)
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

/** Drops the listing of node @p id, which the volume changed. */
static void forget(afp_vol *v, uint32_t id)
{
    for(listing *l = v->listings; l; l = l->next)
        if(l->directory == id)
        {
            listing_drop(v, l);
            return;
        }
}

/** Drops the listing of the directory that holds node @p id. */
static void forget_parent(afp_vol *v, uint32_t id)
{
    node *n = node_of(v, id);

    if(!n || id == ROOT_ID) return;

    for(listing *l = v->listings; l; l = l->next)
    {
        node *dir = node_of(v, l->directory);

        if(dir && dir->id == n->parent)
        {
            listing_drop(v, l);
            return;
        }
    }
}

static void forget_all(afp_vol *v)
{
    while(v->listings) listing_drop(v, v->listings);
}

/** Whether DOS can take @p name as a long name: no control character, none of \ / : * ? " < > |, no end in . or a
 * blank. */
static bool dos_name(const char *name)
{
    size_t length = base_strlen(name);

    if(!length || name[length - 1] == '.' || name[length - 1] == ' ') return false;

    for(const uint8_t *p = (const uint8_t *)name; *p; p++)
        if(*p < 0x20 || *p == 0x7F || base_strchr("\\/:*?\"<>|", *p)) return false;

    return true;
}

static uint8_t attributes_of(const afp_vol *v, bool directory, uint16_t attributes, uint32_t unix_access,
                             const char *name)
{
    uint8_t dos = directory ? FS_ATTR_DIRECTORY : FS_ATTR_ARCHIVE;

    // The Finder hides invisible items and those whose names begin with a dot.
    if((attributes & AFP_ATTR_INVISIBLE) || name[0] == '.') dos |= FS_ATTR_HIDDEN;

    if(attributes & AFP_ATTR_SYSTEM) dos |= FS_ATTR_SYSTEM;

    if(!directory &&
       ((attributes & AFP_ATTR_WRITE_INHIBIT) || v->read_only || (v->unix_privileges && !(unix_access & USER_WRITE))))
        dos |= FS_ATTR_READ_ONLY;

    return dos;
}

/** An entry of a directory, as the server listed it. */
typedef struct
{
    char    *name;    ///< As the server spells it.
    char    *shown;   ///< Composed, UTF-8; NULL when it cannot be.
    bool     usable;  ///< DOS can take @c shown as a long name.
    uint16_t length;  ///< Of @c name.
    bool     directory;
    uint16_t attributes;
    uint32_t id;
    int32_t  created, modified;
    uint64_t size;
    uint32_t unix_access;
} raw_entry;

typedef struct
{
    afp_vol   *volume;
    raw_entry *entries;
    uint32_t   count, capacity;
    size_t     names;  ///< Bytes of all of their shown names and aliases.
    bool       failed;
} raw_list;

static bool add_raw(void *context, const afp_entry *entry)
{
    raw_list *l = context;
    afp_vol  *v = l->volume;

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

    raw_entry *r = &l->entries[l->count];
    char       utf8[FS_NAME_MAX];

    base_memset(r, 0, sizeof(*r));

    if(!(r->name = v->host.allocate((size_t)entry->name_length + 1)))
    {
        l->failed = true;
        return false;
    }

    base_memcpy(r->name, entry->name, entry->name_length);
    r->name[entry->name_length] = 0;
    r->length                   = entry->name_length;
    r->directory                = entry->directory;
    r->attributes               = entry->attributes;
    r->id                       = entry->node_id;
    r->created                  = entry->created;
    r->modified                 = entry->modified;
    r->size                     = entry->data_length;
    r->unix_access              = entry->unix_access;

    // A name UTF-8 cannot give back to the server as it was, one too long, or one DOS cannot take, is shown by its
    // alias alone, made from what it can of the name.
    if(afp_name_to_utf8(v->client, entry->name, entry->name_length, utf8, sizeof(utf8)) == AFP_NO_ERR)
    {
        size_t length = base_strlen(utf8) + 1;

        if((r->shown = v->host.allocate(length))) base_memcpy(r->shown, utf8, length);

        r->usable = r->shown && dos_name(utf8);
    }

    l->names += (r->shown ? base_strlen(r->shown) + 1 : 0) + FS_SHORT_UTF8;
    l->count++;
    return true;
}

static void raw_free(raw_list *l)
{
    for(uint32_t i = 0; i < l->count; i++)
    {
        l->volume->host.free(l->entries[i].name);

        if(l->entries[i].shown) l->volume->host.free(l->entries[i].shown);
    }

    if(l->entries) l->volume->host.free(l->entries);
}

/**
 * Reads directory @p dir's entries, as many enumerations as it takes, until the server has no more: the offspring count
 * cannot tell when, as Netatalk's may be one it has not counted again yet.
 */
static int32_t read_directory(afp_vol *v, uint32_t dir, raw_list *l)
{
    int32_t result = AFP_NO_ERR;

    for(uint32_t start = 1;;)
    {
        uint16_t got = 0;

        AFP_CALL(v, result,
                 afp_enumerate(v->client, v->options.volume, dir, start, ENUMERATE_COUNT, v->file_bitmap, v->dir_bitmap,
                               add_raw, l, &got));

        // No more entries is how a listing ends.
        if(result == AFP_OBJECT_NOT_FOUND) return AFP_NO_ERR;

        if(result != AFP_NO_ERR || l->failed || !got) return result;

        start += got;
    }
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
 * given theirs in the directory's order, so that of two names that differ only by case each has an alias of its own;
 * a name DOS cannot take (NULL in @p names) is shown by its alias alone.
 */
static void make_aliases(afp_vol *v, listing *l, char *const *names, const bool *usable)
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

        if(!own && !fs_alias_make(names[i] ? names[i] : "_", codepage, name_taken, &taken, alias)) continue;

        fs_short_name_format(alias, codepage, l->items[i].alias, sizeof(l->items[i].alias));
        base_memcpy(taken.names[taken.count++], alias, FS_SHORT_NAME);
    }

    v->host.free(taken.names);
}

/** Makes the listing of node @p id, directory @p dir, from its raw entries @p raw. */
static listing *build(afp_vol *v, uint32_t id, uint32_t dir, raw_list *raw)
{
    listing *l      = v->host.allocate(sizeof(listing));
    char   **shown  = v->host.allocate((raw->count ? raw->count : 1) * sizeof(char *));
    bool    *usable = v->host.allocate((raw->count ? raw->count : 1) * sizeof(bool));

    if(!l || !shown || !usable) goto failed;

    base_memset(l, 0, sizeof(*l));
    l->directory = id;
    l->codepage  = v->base.device.codepage;
    l->items     = v->host.allocate((raw->count ? raw->count : 1) * sizeof(item));
    l->names     = v->host.allocate(raw->names ? raw->names : 1);

    if(!l->items || !l->names) goto failed;

    for(uint32_t i = 0; i < raw->count; i++)
    {
        raw_entry *r       = &raw->entries[i];
        uint32_t   node_id = intern(v, dir, r->name, r->length);

        if(!node_id) goto failed;

        node *n = &v->nodes[node_id - 1];

        n->id        = r->id;
        n->directory = r->directory;

        item *it = &l->items[l->count];

        base_memset(it, 0, sizeof(*it));
        it->node       = node_id;
        it->attributes = attributes_of(v, r->directory, r->attributes, r->unix_access, r->shown ? r->shown : r->name);
        it->size       = r->directory ? 0 : r->size;
        time_of(v, r->modified, &it->modified);
        time_of(v, r->created, &it->created);
        shown[l->count]  = r->shown;
        usable[l->count] = r->usable;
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

    v->host.free(shown);
    v->host.free(usable);
    return l;

failed:
    if(l) listing_free(v, l);

    if(shown) v->host.free(shown);

    if(usable) v->host.free(usable);

    return NULL;
}

/** The listing of node @p id: the volume's kept one while the directory is unchanged, or one read now. */
static fs_status list(afp_vol *v, uint32_t id, listing **out)
{
    node     *dir = node_of(v, id);
    afp_entry state;
    int32_t   result;

    if(!dir) return FS_NOT_FOUND;

    if(!dir->directory) return FS_NOT_DIRECTORY;

    uint32_t dir_id = id == ROOT_ID ? v->root : dir->id;

    // The directory's modification date and offspring tell whether it changed.
    AFP_CALL(v, result,
             afp_get_file_dir_parms(v->client, v->options.volume, dir_id, "", 0, 0,
                                    AFP_FD_MOD_DATE | AFP_DIR_OFFSPRING_COUNT, &state));

    if(result != AFP_NO_ERR) return failed(v, result, "FPGetFileDirParms");

    if(!state.directory) return FS_NOT_DIRECTORY;

    for(listing **link = &v->listings; *link; link = &(*link)->next)
    {
        listing *l = *link;

        if(l->directory != id) continue;

        if(l->modified == state.modified && l->offspring == state.offspring && l->codepage == v->base.device.codepage)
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

    raw_list raw = {v, NULL, 0, 0, 0, false};

    result = read_directory(v, dir_id, &raw);

    if(result != AFP_NO_ERR || raw.failed)
    {
        raw_free(&raw);
        return raw.failed ? FS_NO_MEMORY : failed(v, result, "FPEnumerate");
    }

    listing *l = build(v, id, dir_id, &raw);

    raw_free(&raw);

    if(!l) return FS_NO_MEMORY;

    l->modified  = state.modified;
    l->offspring = state.offspring;

    // The oldest goes when the cache is full.
    unsigned count = 0;

    for(listing *k = v->listings; k; k = k->next) count++;

    if(count >= CACHED)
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
    e->accessed   = it->modified;
    e->id         = it->node;
    e->parent     = l->directory;
    e->position   = it->node;  // Unique in the directory and kept while it is: FS_FINDFROMNAME finds it again.
}

/** An entry of node @p id in node @p parent, named @p name, from its parameters @p a. */
static void entry_from(afp_vol *v, uint32_t id, uint32_t parent, const char *name, const afp_entry *a, fs_entry *e)
{
    base_memset(e, 0, sizeof(*e));
    base_strlcpy(e->name, name, sizeof(e->name));
    e->attributes = attributes_of(v, a->directory, a->attributes, a->unix_access, name);
    e->size       = a->directory ? 0 : a->data_length;
    time_of(v, a->modified, &e->modified);
    time_of(v, a->created, &e->created);
    e->accessed = e->modified;
    e->id       = id;
    e->parent   = parent;
    e->position = id;
}

/** FPGetFileDirParms of node @p id. */
static int32_t parameters(afp_vol *v, uint32_t id, afp_entry *a)
{
    uint32_t    dir;
    const char *name;
    size_t      length;
    int32_t     result;

    address(v, id, &dir, &name, &length);
    AFP_CALL(v, result,
             afp_get_file_dir_parms(v->client, v->options.volume, dir, name, length, v->file_bitmap, v->dir_bitmap, a));
    return result;
}

/** The server's spelling of @p name, UTF-8, into @p out: AFP_NO_ERR, or why it cannot be one. */
static int32_t spelled(afp_vol *v, const char *name, char *out, size_t size, size_t *length)
{ return afp_name_from_utf8(v->client, name, base_strlen(name), out, size, length); }

/// The driver.

static fs_status afpfs_mount_device(const fs_device *device, fs_volume **volume)
{
    (void)device, (void)volume;
    return FS_NOT_FS;
}

static void unlock_all(afp_vol *v, fs_file *f, bool any_owner, uint64_t owner);

static void free_volume(afp_vol *v)
{
    forget_all(v);

    for(uint32_t i = 0; i < v->count; i++) v->host.free(v->nodes[i].name);

    if(v->nodes) v->host.free(v->nodes);

    v->host.free(v);
}

static void afpfs_unmount(fs_volume *volume)
{
    afp_vol *v = (afp_vol *)volume;
    int32_t  result;

    // Files the kernel left open, as it forces a detachment, let their locks and forks go.
    while(v->files)
    {
        fs_file *f = v->files;

        v->files = f->next;
        unlock_all(v, f, true, 0);

        if(!f->lost)
        {
            busy(v, true);
            result = afp_close_fork(v->client, f->fork);
            busy(v, false);
            (void)result;
        }

        v->host.free(f);
    }

    busy(v, true);
    result = afp_close_vol(v->client, v->options.volume);
    busy(v, false);
    (void)result;

    void (*unmounted)(void *) = v->host.unmounted;
    void *context             = v->host.context;

    free_volume(v);

    if(unmounted) unmounted(context);
}

static fs_status afpfs_info(fs_volume *volume, fs_volume_info *info)
{
    afp_vol   *v = (afp_vol *)volume;
    afp_volume parms;
    int32_t    result;

    AFP_CALL(v, result,
             afp_get_vol_parms(v->client, v->options.volume, afp_volume_bitmap(v->client) & ~AFP_VOL_NAME, &parms));

    if(result != AFP_NO_ERR) return failed(v, result, "FPGetVolParms");

    base_memset(info, 0, sizeof(*info));
    base_strlcpy(info->type, "AFP", sizeof(info->type));
    base_strlcpy(info->label, v->label, sizeof(info->label));
    info->serial        = v->serial;
    info->cluster_size  = CLUSTER;
    info->clusters      = parms.bytes_total / CLUSTER;
    info->free_clusters = parms.bytes_free / CLUSTER;
    return FS_OK;
}

static fs_status afpfs_root(fs_volume *volume, fs_entry *entry)
{
    afp_vol  *v = (afp_vol *)volume;
    afp_entry a;
    int32_t   result = parameters(v, ROOT_ID, &a);

    if(result != AFP_NO_ERR) return failed(v, result, "FPGetFileDirParms");

    entry_from(v, ROOT_ID, 0, "", &a, entry);
    entry->attributes = FS_ATTR_DIRECTORY;
    return FS_OK;
}

static fs_status afpfs_dir_open(fs_volume *volume, const fs_entry *directory, fs_dir **dir)
{
    afp_vol  *v = (afp_vol *)volume;
    listing  *l;
    fs_status status = list(v, (uint32_t)directory->id, &l);

    if(status != FS_OK) return status;

    if(!(*dir = v->host.allocate(sizeof(fs_dir)))) return FS_NO_MEMORY;

    (*dir)->volume  = v;
    (*dir)->listing = l;
    (*dir)->next    = 0;
    l->refs++;
    return FS_OK;
}

static fs_status afpfs_dir_read(fs_dir *dir, fs_entry *entry)
{
    listing *l = dir->listing;

    if(dir->next >= l->count) return FS_END;

    entry_of(l, &l->items[dir->next++], entry);
    return FS_OK;
}

static void afpfs_dir_close(fs_dir *dir)
{
    afp_vol *v = dir->volume;
    listing *l = dir->listing;

    if(!--l->refs && !l->cached) listing_free(v, l);

    v->host.free(dir);
}

/** The process that calls. */
static uint64_t caller(const afp_vol *v) { return v->host.process ? v->host.process(v->host.context) : 0; }

/** Whether @p f holds a lock of DOS64's. */
static bool has_locks(const afp_vol *v, const fs_file *f)
{
    for(const lock_entry *l = v->locks; l; l = l->next)
        if(l->file == f) return true;

    return false;
}

/** FPOpenFork of @p f's data fork, in its mode, without making the connection again. */
static int32_t open_fork(afp_vol *v, fs_file *f, afp_entry *a)
{
    uint32_t    dir;
    const char *name;
    size_t      length;
    int32_t     result;

    address(v, f->node, &dir, &name, &length);
    busy(v, true);
    result = afp_open_fork(v->client, v->options.volume, dir, name, length, f->mode, v->file_bitmap, &f->fork, a);
    busy(v, false);
    return result;
}

/**
 * After a reconnection that did not keep the old session's forks: those opened without deny modes and without locks
 * are opened again; the others are lost, as their sharing and locks may be another's now.
 */
static void reopen_forks(afp_vol *v)
{
    for(fs_file *f = v->files; f; f = f->next)
    {
        afp_entry a;

        if(f->lost) continue;

        if((f->mode & (AFP_ACCESS_DENY_READ | AFP_ACCESS_DENY_WRITE)) || has_locks(v, f) ||
           open_fork(v, f, &a) != AFP_NO_ERR)
        {
            f->lost = true;
            tell(v, "afp: %s: an open file was lost with the connection: its calls fail", v->server);
        }
    }
}

static fs_status open_file(fs_volume *volume, const fs_entry *entry, unsigned access, unsigned sharing, fs_file **file)
{
    afp_vol *v = (afp_vol *)volume;
    node    *n = node_of(v, entry->id);

    if(!n) return FS_NOT_FOUND;

    if(n->directory) return FS_IS_DIRECTORY;

    fs_file *f = v->host.allocate(sizeof(fs_file));

    if(!f) return FS_NO_MEMORY;

    base_memset(f, 0, sizeof(*f));
    f->volume = v;
    f->node   = (uint32_t)entry->id;

    // The data fork, for reading at least; DOS's sharing as FPOpenFork's deny modes, which the server keeps.
    f->mode = (uint16_t)(((access & FS_OPEN_WRITE) ? AFP_ACCESS_WRITE : 0) |
                         ((access & FS_OPEN_READ) || !(access & FS_OPEN_WRITE) ? AFP_ACCESS_READ : 0) |
                         ((sharing & FS_SHARE_READ) ? 0 : AFP_ACCESS_DENY_READ) |
                         ((sharing & FS_SHARE_WRITE) ? 0 : AFP_ACCESS_DENY_WRITE));

    afp_entry a;
    int32_t   result;
    bool      tried = false;

    do result = open_fork(v, f, &a);
    while(again(v, result, &tried));

    if(result != AFP_NO_ERR)
    {
        v->host.free(f);
        return result == AFP_DENY_CONFLICT ? FS_SHARING_VIOLATION : failed(v, result, "FPOpenFork");
    }

    f->size     = a.data_length;
    f->created  = a.created;
    f->modified = a.modified;
    f->next     = v->files;
    v->files    = f;
    *file       = f;
    return FS_OK;
}

static fs_status afpfs_file_open(fs_volume *volume, const fs_entry *entry, fs_file **file)
{ return open_file(volume, entry, FS_OPEN_READ | FS_OPEN_WRITE, FS_SHARE_READ | FS_SHARE_WRITE, file); }

static fs_status afpfs_file_open_shared(fs_volume *volume, const fs_entry *entry, unsigned access, unsigned sharing,
                                        fs_file **file)
{ return open_file(volume, entry, access, sharing, file); }

/**
 * Whether @p file may read or write @p length bytes from @p start: not while another owner, another open or another
 * process, holds a lock of DOS64's on any of them. The server keeps its locks against other forks; this keeps them
 * against other processes that share one.
 */
static bool unlocked(const fs_file *file, uint64_t start, uint64_t length)
{
    const afp_vol *v = file->volume;

    if(!v->locks || !length) return true;

    uint64_t process = caller(v);

    for(const lock_entry *l = v->locks; l; l = l->next)
        if(l->file->node == file->node && (l->file != file || l->owner != process) && start < l->start + l->length &&
           l->start < start + length)
            return false;

    return true;
}

static fs_status afpfs_file_read(fs_file *file, uint64_t offset, void *buffer, size_t length, size_t *done)
{
    afp_vol *v = file->volume;
    int32_t  result;

    *done = 0;

    if(file->lost) return FS_NOT_READY;

    if(!unlocked(file, offset, length)) return FS_LOCK_VIOLATION;

    // A server may give fewer bytes than asked before the fork's end, without kFPEOFErr, as Services for Macintosh
    // gives at most what it sends at once: the rest is asked for again while the fork, as its open found it and its
    // writes made it, has more.
    for(;;)
    {
        size_t got = 0;

        AFP_CALL(v, result,
                 afp_read(v->client, file->fork, offset + *done, (uint8_t *)buffer + *done, length - *done, &got));

        if(file->lost) return FS_NOT_READY;

        *done += got;

        if(result != AFP_NO_ERR || !got || *done == length || offset + *done >= file->size) break;
    }

    // The bytes read before a failure are given.
    if(result != AFP_NO_ERR && !*done) return failed(v, result, "FPRead");

    return FS_OK;
}

static fs_status afpfs_file_write(fs_file *file, uint64_t offset, const void *buffer, size_t length, size_t *done)
{
    afp_vol *v = file->volume;
    int32_t  result;

    *done = 0;

    if(file->lost) return FS_NOT_READY;

    if(!unlocked(file, offset, length)) return FS_LOCK_VIOLATION;

    forget_parent(v, file->node);
    AFP_CALL(v, result, afp_write(v->client, file->fork, offset, buffer, length, done));

    if(file->lost) return FS_NOT_READY;

    if(offset + *done > file->size) file->size = offset + *done;

    if(result != AFP_NO_ERR) return failed(v, result, "FPWrite");

    // A short write is a full disk.
    return *done < length ? FS_NO_SPACE : FS_OK;
}

/** The data fork's length set in place: its resource fork and Finder information stay. */
static fs_status afpfs_file_truncate(fs_file *file, uint64_t size)
{
    afp_vol *v = file->volume;
    int32_t  result;

    if(file->lost) return FS_NOT_READY;

    forget_parent(v, file->node);
    AFP_CALL(v, result, afp_set_fork_length(v->client, file->fork, size));

    if(result != AFP_NO_ERR) return failed(v, result, "FPSetForkParms");

    file->size = size;
    return FS_OK;
}

int afpfs_commit(fs_file *file)
{
    afp_vol *v = file->volume;
    int32_t  result;

    if(file->lost) return ERROR_NOT_READY;

    AFP_CALL(v, result, afp_flush_fork(v->client, file->fork));

    if(result == AFP_NO_ERR) return 0;

    // What the server could not write is a write fault; a connection lost for good, a drive not ready.
    fs_status status = failed(v, result, "FPFlushFork");

    afpfs_take_error();
    return status == FS_NOT_READY ? ERROR_NOT_READY : ERROR_WRITE_FAULT;
}

void afpfs_attributes(fs_file *file, uint64_t *size, fs_time *created, fs_time *modified, fs_time *accessed)
{
    *size = file->size;
    time_of(file->volume, file->modified, modified);
    time_of(file->volume, file->created, created);
    *accessed = *modified;
}

/** Sets (@p set) or clears the attribute bits @p bits of node @p id, of a file or of a directory. */
static int32_t set_bits(afp_vol *v, uint32_t id, bool directory, uint16_t bits, bool set)
{
    uint32_t    dir;
    const char *name;
    size_t      length;
    afp_entry   in;
    int32_t     result;

    base_memset(&in, 0, sizeof(in));
    in.attributes = (uint16_t)(bits | (set ? AFP_ATTR_SET_CLEAR : 0));
    address(v, id, &dir, &name, &length);
    AFP_CALL(v, result,
             afp_set_parms(v->client, directory ? AFP_SET_DIR_PARMS : AFP_SET_FILE_PARMS, v->options.volume, dir, name,
                           length, AFP_FD_ATTRIBUTES, &in));
    return result;
}

static void afpfs_file_close(fs_file *file)
{
    afp_vol *v = file->volume;
    node    *n = &v->nodes[file->node - 1];
    int32_t  result;

    unlock_all(v, file, true, 0);

    if(!file->lost)
    {
        AFP_CALL(v, result, afp_close_fork(v->client, file->fork));
        (void)result;
    }

    // A file created read-only is made so as its creator closes it, as DOS lets that open write it.
    if(n->read_only_at_close)
    {
        n->read_only_at_close = false;
        set_bits(v, file->node, false, READ_ONLY_BITS, true);
    }

    forget_parent(v, file->node);

    for(fs_file **link = &v->files; *link; link = &(*link)->next)
        if(*link == file)
        {
            *link = file->next;
            break;
        }

    v->host.free(file);
}

static fs_status afpfs_create(fs_volume *volume, const fs_entry *directory, const char *name, uint8_t attributes,
                              fs_entry *created)
{
    afp_vol *v   = (afp_vol *)volume;
    node    *dir = node_of(v, directory->id);
    char     spelling[AFP_NAME_MAX + 1];
    size_t   length;
    int32_t  result;

    if(!dir || !dir->directory) return FS_NOT_FOUND;

    if((result = spelled(v, name, spelling, sizeof(spelling), &length)) != AFP_NO_ERR) return afpfs_status(result);

    uint32_t dir_id = directory->id == ROOT_ID ? v->root : dir->id, new_id = 0;

    forget(v, (uint32_t)directory->id);

    if(attributes & FS_ATTR_DIRECTORY)
        AFP_CALL(v, result, afp_create_dir(v->client, v->options.volume, dir_id, spelling, length, &new_id));
    else
        // A soft create: the server gives its type and creator; an existing file is never replaced by it.
        AFP_CALL(v, result, afp_create_file(v->client, v->options.volume, dir_id, spelling, length, false));

    if(result != AFP_NO_ERR) return failed(v, result, "FPCreate");

    uint32_t id = intern(v, dir_id, spelling, length);

    if(!id) return FS_NO_MEMORY;

    afp_entry a;

    v->nodes[id - 1].directory = (attributes & FS_ATTR_DIRECTORY) != 0;

    if((result = parameters(v, id, &a)) != AFP_NO_ERR) return failed(v, result, "FPGetFileDirParms");

    node *n = &v->nodes[id - 1];

    n->id        = a.node_id;
    n->directory = a.directory;

    // Hidden and system at once; read-only when the open that follows the create closes.
    uint16_t bits = (uint16_t)(((attributes & FS_ATTR_HIDDEN) ? AFP_ATTR_INVISIBLE : 0) |
                               ((attributes & FS_ATTR_SYSTEM) ? AFP_ATTR_SYSTEM : 0));

    if(bits && set_bits(v, id, n->directory, bits, true) == AFP_NO_ERR) a.attributes |= bits;

    n = &v->nodes[id - 1];

    if(!n->directory && (attributes & FS_ATTR_READ_ONLY)) n->read_only_at_close = true;

    entry_from(v, id, (uint32_t)directory->id, name, &a, created);
    return FS_OK;
}

static fs_status afpfs_remove(fs_volume *volume, const fs_entry *entry)
{
    afp_vol    *v = (afp_vol *)volume;
    node       *n = node_of(v, entry->id);
    uint32_t    dir;
    const char *name;
    size_t      length;
    int32_t     result;

    if(!n || entry->id == ROOT_ID) return FS_LOCKED;

    // Both forks go, as deleting it on a Macintosh does.
    address(v, (uint32_t)entry->id, &dir, &name, &length);
    forget_parent(v, (uint32_t)entry->id);
    AFP_CALL(v, result, afp_delete(v->client, v->options.volume, dir, name, length));

    if(n->directory) forget(v, (uint32_t)entry->id);

    return result == AFP_NO_ERR ? FS_OK : failed(v, result, "FPDelete");
}

static fs_status afpfs_rename(fs_volume *volume, const fs_entry *entry, const fs_entry *directory, const char *name,
                              fs_entry *renamed)
{
    afp_vol *v  = (afp_vol *)volume;
    node    *n  = node_of(v, entry->id);
    node    *to = node_of(v, directory->id);
    char     spelling[AFP_NAME_MAX + 1];
    size_t   length;
    int32_t  result;

    if(!n || !to || !to->directory || entry->id == ROOT_ID) return FS_LOCKED;

    // DOS's rename never replaces a file: another of the name, without regard to case, refuses it.
    fs_entry *found = v->host.allocate(sizeof(fs_entry));

    if(!found) return FS_NO_MEMORY;

    fs_status exists = fs_lookup(volume, directory, name, found);
    bool      other  = exists == FS_OK && found->id != entry->id;

    v->host.free(found);

    if(other) return FS_EXISTS;

    if(exists != FS_OK && exists != FS_NOT_FOUND) return exists;

    if((result = spelled(v, name, spelling, sizeof(spelling), &length)) != AFP_NO_ERR) return afpfs_status(result);

    n  = node_of(v, entry->id);
    to = node_of(v, directory->id);

    uint32_t    from_dir, to_dir = directory->id == ROOT_ID ? v->root : to->id;
    const char *old_name;
    size_t      old_length;

    address(v, (uint32_t)entry->id, &from_dir, &old_name, &old_length);

    // Both forks and the Finder information go with it.
    AFP_CALL(
        v, result,
        afp_move_and_rename(v->client, v->options.volume, from_dir, old_name, old_length, to_dir, spelling, length));

    if(result != AFP_NO_ERR) return failed(v, result, "FPMoveAndRename");

    // Every listing may hold what moved.
    forget_all(v);

    // A node the volume met before by the new name is the moved one's now.
    uint32_t had = find(v, to_dir, spelling, length);

    if(had && had != entry->id) v->nodes[had - 1].parent = 0;

    n          = node_of(v, entry->id);
    char *copy = v->host.allocate(length + 1);

    if(!copy) return FS_NO_MEMORY;

    base_memcpy(copy, spelling, length);
    copy[length] = 0;
    v->host.free(n->name);
    n->name   = copy;
    n->length = (uint16_t)length;
    n->parent = to_dir;
    rehash(v);

    afp_entry a;

    if((result = parameters(v, (uint32_t)entry->id, &a)) != AFP_NO_ERR) return failed(v, result, "FPGetFileDirParms");

    entry_from(v, (uint32_t)entry->id, (uint32_t)directory->id, name, &a, renamed);
    return FS_OK;
}

static fs_status afpfs_set_attributes(fs_volume *volume, const fs_entry *entry, uint8_t wanted)
{
    afp_vol  *v = (afp_vol *)volume;
    node     *n = node_of(v, entry->id);
    afp_entry a;
    int32_t   result;

    if(!n) return FS_NOT_FOUND;

    if(entry->id == ROOT_ID) return FS_OK;

    if((result = parameters(v, (uint32_t)entry->id, &a)) != AFP_NO_ERR) return failed(v, result, "FPGetFileDirParms");

    // Hidden is the Finder's invisible flag, system its system bit; read-only the Finder's Locked, write, rename and
    // delete inhibit together. The archive attribute is not kept.
    uint16_t set = 0, clear = 0;

    if(wanted & FS_ATTR_HIDDEN)
        set |= AFP_ATTR_INVISIBLE;
    else if(a.attributes & AFP_ATTR_INVISIBLE)
        clear |= AFP_ATTR_INVISIBLE;

    if(wanted & FS_ATTR_SYSTEM)
        set |= AFP_ATTR_SYSTEM;
    else if(a.attributes & AFP_ATTR_SYSTEM)
        clear |= AFP_ATTR_SYSTEM;

    if(!a.directory)
    {
        if(wanted & FS_ATTR_READ_ONLY)
            set |= READ_ONLY_BITS;
        else if(a.attributes & READ_ONLY_BITS)
            clear |= a.attributes & READ_ONLY_BITS;
    }

    set &= (uint16_t)~a.attributes;
    forget_parent(v, (uint32_t)entry->id);

    if(set && (result = set_bits(v, (uint32_t)entry->id, a.directory, set, true)) != AFP_NO_ERR)
        return failed(v, result, "FPSetFileDirParms");

    if(clear && (result = set_bits(v, (uint32_t)entry->id, a.directory, clear, false)) != AFP_NO_ERR)
        return failed(v, result, "FPSetFileDirParms");

    return FS_OK;
}

static fs_status afpfs_set_times(fs_volume *volume, const fs_entry *entry, const fs_time *created,
                                 const fs_time *modified, const fs_time *accessed)
{
    afp_vol    *v = (afp_vol *)volume;
    node       *n = node_of(v, entry->id);
    afp_entry   in;
    uint16_t    bitmap = 0;
    uint32_t    dir;
    const char *name;
    size_t      length;
    int32_t     result;

    (void)accessed;  // AFP keeps no access time.

    if(!n) return FS_NOT_FOUND;

    base_memset(&in, 0, sizeof(in));

    if(created && created->year)
    {
        in.created = afp_time_of(v, created);
        bitmap |= AFP_FD_CREATE_DATE;
    }

    if(modified && modified->year)
    {
        in.modified = afp_time_of(v, modified);
        bitmap |= AFP_FD_MOD_DATE;
    }

    if(!bitmap) return FS_OK;

    forget_parent(v, (uint32_t)entry->id);
    address(v, (uint32_t)entry->id, &dir, &name, &length);
    AFP_CALL(v, result,
             afp_set_parms(v->client, AFP_SET_FILE_DIR_PARMS, v->options.volume, dir, name, length, bitmap, &in));

    if(result != AFP_NO_ERR) return failed(v, result, "FPSetFileDirParms");

    // An open file's own times follow.
    for(fs_file *f = v->files; f; f = f->next)
        if(f->node == entry->id)
        {
            if(bitmap & AFP_FD_CREATE_DATE) f->created = in.created;

            if(bitmap & AFP_FD_MOD_DATE) f->modified = in.modified;
        }

    return FS_OK;
}

static fs_status afpfs_flush(fs_volume *volume)
{
    afp_vol *v = (afp_vol *)volume;
    int32_t  result;

    AFP_CALL(v, result, afp_flush(v->client, v->options.volume));
    return result == AFP_NO_ERR ? FS_OK : failed(v, result, "FPFlush");
}

// Locks: the server's, on each open's fork, DOS64's own checked first.

static void unlock_all(afp_vol *v, fs_file *f, bool any_owner, uint64_t owner)
{
    for(lock_entry **link = &v->locks; *link;)
    {
        lock_entry *l = *link;

        if(l->file != f || (!any_owner && l->owner != owner))
        {
            link = &l->next;
            continue;
        }

        if(!f->lost)
        {
            int32_t result;

            AFP_CALL(v, result, afp_byte_range_lock(v->client, f->fork, true, l->start, l->length));
            (void)result;
        }

        *link = l->next;
        v->host.free(l);
    }
}

void afpfs_unlock_process(fs_file *file, uint64_t process) { unlock_all(file->volume, file, false, process); }

static fs_status afpfs_file_lock(fs_file *file, uint64_t start, uint64_t length, bool lock)
{
    afp_vol *v     = file->volume;
    uint64_t owner = caller(v);
    int32_t  result;

    // A length of 0 locks nothing.
    if(!length) return FS_OK;

    if(file->lost) return FS_NOT_READY;

    if(!lock)
    {
        for(lock_entry **link = &v->locks; *link; link = &(*link)->next)
        {
            lock_entry *l = *link;

            if(l->file != file || l->owner != owner || l->start != start || l->length != length) continue;

            AFP_CALL(v, result, afp_byte_range_lock(v->client, file->fork, true, start, length));
            *link = l->next;
            v->host.free(l);
            return FS_OK;
        }

        return FS_LOCK_VIOLATION;
    }

    // A range that overlaps one DOS64 holds on the file is refused here, whatever the server would merge.
    for(lock_entry *l = v->locks; l; l = l->next)
        if(l->file->node == file->node && start < l->start + l->length && l->start < start + length)
            return FS_LOCK_VIOLATION;

    AFP_CALL(v, result, afp_byte_range_lock(v->client, file->fork, false, start, length));

    if(result == AFP_E_OUT_OF_RANGE) return FS_LOCK_VIOLATION;

    if(result != AFP_NO_ERR) return failed(v, result, "FPByteRangeLock");

    lock_entry *l = v->host.allocate(sizeof(*l));

    if(!l)
    {
        AFP_CALL(v, result, afp_byte_range_lock(v->client, file->fork, true, start, length));
        return FS_NO_MEMORY;
    }

    *l       = (lock_entry){v->locks, file, owner, start, length};
    v->locks = l;
    return FS_OK;
}

const fs_driver afpfs_driver = {
    .name             = "AFP",
    .mount            = afpfs_mount_device,
    .unmount          = afpfs_unmount,
    .info             = afpfs_info,
    .root             = afpfs_root,
    .dir_open         = afpfs_dir_open,
    .dir_read         = afpfs_dir_read,
    .dir_close        = afpfs_dir_close,
    .file_open        = afpfs_file_open,
    .file_read        = afpfs_file_read,
    .file_write       = afpfs_file_write,
    .file_truncate    = afpfs_file_truncate,
    .file_close       = afpfs_file_close,
    .create           = afpfs_create,
    .remove           = afpfs_remove,
    .rename           = afpfs_rename,
    .set_attributes   = afpfs_set_attributes,
    .set_times        = afpfs_set_times,
    .flush            = afpfs_flush,
    .file_open_shared = afpfs_file_open_shared,
    .file_lock        = afpfs_file_lock,
};

/** Makes the directory @p path, '/' between names below the volume's root, the drive's root. */
static fs_status set_root(afp_vol *v, const char *path)
{
    char     *walk = v->host.allocate(AFPFS_PATH_MAX + 2);
    fs_entry *e    = v->host.allocate(sizeof(fs_entry));
    fs_status status;

    if(!walk || !e)
        status = FS_NO_MEMORY;
    else
    {
        walk[0] = '\\';
        base_strlcpy(walk + 1, path, AFPFS_PATH_MAX + 1);

        for(char *p = walk; *p; p++)
            if(*p == '/') *p = '\\';

        status = fs_walk(&v->base, walk, e);

        if(status == FS_OK && !(e->attributes & FS_ATTR_DIRECTORY)) status = FS_NOT_DIRECTORY;

        if(status == FS_OK)
        {
            v->root = v->nodes[e->id - 1].id;
            forget_all(v);
        }
    }

    if(walk) v->host.free(walk);

    if(e) v->host.free(e);

    return status;
}

fs_status afpfs_mount(afp_client *client, const afpfs_options *options, const afpfs_host *host, fs_volume **volume)
{
    afp_vol *v = host->allocate(sizeof(afp_vol));

    if(!v) return FS_NO_MEMORY;

    base_memset(v, 0, sizeof(*v));
    v->base.driver             = &afpfs_driver;
    v->base.device.sector_size = 512;
    v->base.device.allocate    = host->allocate;
    v->base.device.free        = host->free;
    v->base.device.codepage    = nls_codepage_find(437);  // until the adapter gives the active one
    v->client                  = client;
    v->host                    = *host;
    v->options                 = *options;
    v->root                    = AFP_ROOT_DIR_ID;
    base_strlcpy(v->server, options->server, sizeof(v->server));
    base_strlcpy(v->label, options->label, sizeof(v->label));
    v->options.server = v->server;
    v->options.label  = v->label;
    v->options.path   = "";

    // Read-only volumes, and AFP 3's UNIX privileges, which tell what the user may write.
    v->read_only       = (options->attributes & AFP_VOL_READ_ONLY) != 0;
    v->unix_privileges = client->version >= AFP_VERSION_3_0 && (options->attributes & AFP_VOL_SUPPORTS_UNIX_PRIVS);
    v->base.device.read_only = v->read_only;
    v->file_bitmap           = afp_file_bitmap(client, v->unix_privileges);
    v->dir_bitmap            = afp_dir_bitmap(client, v->unix_privileges);

    // The serial number is made from the volume's creation date.
    v->serial = (uint32_t)options->created * 2654435761u;

    if(!v->serial) v->serial = 1;

    if(intern(v, AFP_ROOT_PARENT_ID, "", 0) != ROOT_ID)
    {
        free_volume(v);
        return FS_NO_MEMORY;
    }

    v->nodes[0].id        = AFP_ROOT_DIR_ID;
    v->nodes[0].directory = true;

    afp_entry a;
    int32_t   result = parameters(v, ROOT_ID, &a);
    fs_status status = result == AFP_NO_ERR ? FS_OK : afpfs_status(result);

    if(status == FS_OK && !a.directory) status = FS_NOT_DIRECTORY;

    // A directory below the volume, as NET USE named it, is the root.
    if(status == FS_OK && options->path && options->path[0]) status = set_root(v, options->path);

    if(status != FS_OK)
    {
        free_volume(v);
        return status;
    }

    v->nodes[0].id = v->root;
    *volume        = &v->base;
    return FS_OK;
}