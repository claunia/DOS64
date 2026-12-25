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
 * @file ext4ifs.c
 * @brief EXT4.IFS: ext2, ext3 and ext4 volumes, read-only, as an installable file system (D392, D394).
 *
 * A local file system driver over ext4read.c's reader: FS_MOUNT takes the volumes whose superblock is ext2's, ext3's or
 * ext4's, whose journal the reader replays in memory, and nothing is ever written to them: every call that would change
 * the volume answers ERROR_WRITE_PROTECT.
 *
 * Names are shown as DOS shows long names, and found without regard to case, though Linux's are case-sensitive: each
 * directory is listed once, its entries in their order on the disk, and kept in a small cache of listings. A name is
 * looked up as it was given, then without regard to case (the first entry in the directory's order, when several differ
 * only by case), then as an 8.3 alias. Every entry has an alias, made here as Windows makes them, unique in its
 * directory: the names that are 8.3 names in upper case already are their own, the others are given theirs in the
 * directory's order, so that of two names that differ only by case each has an alias of its own. A name DOS cannot
 * take (not UTF-8, a control character, one of \ : * ? " < > |, or a dot or a blank at its end) is shown by its alias
 * alone.
 *
 * A symbolic link is shown as what it points to, followed as Linux follows it (at most 40), under the link's own name:
 * a file or a directory; one that points nowhere, or into a loop, is not shown. Devices, FIFOs and sockets are files of
 * no size with the system attribute, which cannot be opened. Files get the archive attribute, read-only when their
 * owner may not write them, and names that start with a dot the hidden one. Times are in local time; the creation time
 * is the inode's where it keeps one, else its last write.
 *
 * The kernel runs one operation at a time and never enters a file system while one of its operations waits (D156), so
 * the reader, which a volume serves one caller at a time, needs no lock of its own.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <base/string.h>
#include <dos64/ifs.h>
#include <fs/names.h>
#include <nls/codepage.h>

#include "ext4read.h"

DOS64_FSD_EXPORT char          FS_NAME[]    = "EXT4";
DOS64_FSD_EXPORT unsigned long FS_ATTRIBUTE = FSA_LVL7 | FSA_LARGEFILE | FSA_VERSION(DOS64_IFS_VERSION);

#define ATTR_READ_ONLY 0x01
#define ATTR_HIDDEN    0x02
#define ATTR_SYSTEM    0x04
#define ATTR_DIRECTORY 0x10
#define ATTR_ARCHIVE   0x20

#define CACHED_LISTINGS    8       ///< Directories whose listings the volume keeps.
#define DISK_PATH          4096    ///< Bytes of a path as the disk names it, which symbolic links are resolved from.
#define MODE_OWNER_WRITE   0200    ///< Unix's permission for the owner to write.
#define INODE_FLAG_ENCRYPT 0x0800  ///< An encrypted file, which cannot be read.

#define SEARCH_SELF   0  ///< A search's index of ".".
#define SEARCH_PARENT 1  ///< A search's index of "..".
#define SEARCH_FIRST  2  ///< A search's index of the directory's first entry.

/** An entry of a directory's listing. */
typedef struct
{
    uint32_t inode;        ///< What it shows: a symbolic link's target, or the entry's own inode.
    uint32_t disk;         ///< Where the names buffer has its name as the disk keeps it, NUL-terminated.
    uint32_t shown;        ///< Where it has the name it is shown by.
    uint16_t disk_length;  ///< Bytes of the name on the disk.
    uint8_t  type;         ///< EXT4R_* of what it shows.
    bool     hidden;       ///< Its name starts with a dot.
    bool     usable;       ///< It has a name to be shown by.
    uint8_t  alias[FS_SHORT_NAME];
} item;

/** A directory's entries, but "." and "..", in their order on the disk, with their aliases. */
typedef struct listing
{
    struct listing *next;  ///< The next in its volume's cache.
    unsigned        refs;  ///< Searches that hold it.
    bool            cached;
    uint32_t        directory;
    uint16_t        codepage;  ///< The code page its aliases were made in.
    uint32_t        count;
    item           *items;
    char           *names;
} listing;

/** A volume mounted, which its VPB's vpi_work points to. */
typedef struct
{
    ext4r_volume  *reader;
    unsigned short hvpb;
    uint32_t       block_size;
    char           type[8];  ///< "ext2", "ext3" or "ext4".
    char           label[17];
    uint32_t       serial;
    listing       *listings;  ///< The cache, the most recently used first.
} volume;

/** What a path names. */
typedef struct
{
    uint32_t      inode;
    uint8_t       type;
    bool          root;
    unsigned long attributes;
    uint8_t       alias[FS_SHORT_NAME];  ///< Zero for the root.
} place;

/** An open file: in its sffsd. */
typedef struct
{
    uint32_t      inode;
    unsigned long attributes;
    uint8_t       alias[FS_SHORT_NAME];
} open_file;

/** A search: in its fsfsd, a pointer to this. */
typedef struct
{
    volume        *v;
    listing       *l;
    uint32_t       self, parent;  ///< The inodes of "." and "..".
    uint32_t       next;          ///< SEARCH_SELF, SEARCH_PARENT, or SEARCH_FIRST and the entry's index.
    unsigned short attr;
    char           pattern[CCHMAXPATH];
} search;

static char walk_path[DISK_PATH];  ///< The kernel runs one operation at a time: one buffer for each use does.
static char link_path[DISK_PATH];

// lwext4's memory, which it frees without saying how much: each block is led by its size, for realloc.

typedef struct
{
    size_t size;
    size_t unused;  ///< Keeps what follows aligned to 16 bytes.
} block_head;

void *ext4_user_malloc(size_t size)
{
    block_head *head = dos64k_alloc(sizeof(block_head) + size);

    if(!head) return NULL;

    head->size = size;
    return head + 1;
}

void *ext4_user_calloc(size_t count, size_t size)
{
    // dos64k_alloc() zeroes what it gives.
    if(size && count > SIZE_MAX / size - sizeof(block_head)) return NULL;

    return ext4_user_malloc(count * size);
}

void ext4_user_free(void *pointer)
{
    if(pointer) dos64k_free((block_head *)pointer - 1);
}

void *ext4_user_realloc(void *pointer, size_t size)
{
    if(!pointer) return ext4_user_malloc(size);

    void *bigger = ext4_user_malloc(size);

    if(!bigger) return NULL;

    size_t had = ((block_head *)pointer - 1)->size;

    base_memcpy(bigger, pointer, had < size ? had : size);
    ext4_user_free(pointer);
    return bigger;
}

// The volume.

static int error_of(int status)
{
    switch(status)
    {
        case EXT4R_OK:
            return 0;
        case EXT4R_E_NOT_FOUND:
        case EXT4R_E_LOOP:
            return ERROR_FILE_NOT_FOUND;
        case EXT4R_E_NOT_DIR:
            return ERROR_PATH_NOT_FOUND;
        case EXT4R_E_IS_DIR:
        case EXT4R_E_ENCRYPTED:
            return ERROR_ACCESS_DENIED;
        case EXT4R_E_NO_MEMORY:
            return ERROR_NOT_ENOUGH_MEMORY;
        case EXT4R_E_INVALID:
            return ERROR_INVALID_PARAMETER;
        default:
            return ERROR_GEN_FAILURE;
    }
}

static int read_sectors(void *context, uint64_t sector, uint32_t count, void *buffer)
{
    unsigned long done = count;

    return FSH_DOVOLIO(DVIO_OPREAD, DVIO_ALLOWFAIL | DVIO_ALLOWRETRY, (unsigned short)(uintptr_t)context, buffer, &done,
                       sector) ||
           done != count;
}

static volume *volume_of(unsigned short hVPB)
{
    struct vpfsi *fsi;
    struct vpfsd *fsd;
    volume       *v;

    if(FSH_GETVOLPARM(hVPB, &fsi, &fsd)) return NULL;

    base_memcpy(&v, fsd->vpi_work, sizeof(v));
    return v;
}

static const nls_codepage *codepage_of(uint16_t number)
{
    const nls_codepage *codepage = nls_codepage_find(number);

    return codepage ? codepage : nls_codepage_find(437);
}

/** The active code page's number, which the aliases are made in. */
static uint16_t active_codepage(void)
{
    unsigned short number = 437;

    FSH_QSYSINFO(QSI_CODEPAGE, &number, sizeof(number));
    return number;
}

// Times.

/** A time of the volume, UTC, as local time; a year DOS64 cannot keep is 0, unknown. */
static dos64_time time_of(const ext4r_time *t)
{
    int64_t local = dos64k_local_time(t->seconds);
    int64_t days = local / 86400, rest = local % 86400;

    if(rest < 0)
    {
        rest += 86400;
        days--;
    }

    // The civil date of a day counted from 1970-01-01, through eras of 400 years from 0000-03-01.
    days += 719468;

    int64_t  era  = (days >= 0 ? days : days - 146096) / 146097;
    uint32_t day  = (uint32_t)(days - era * 146097);
    uint32_t year = (day - day / 1460 + day / 36524 - day / 146096) / 365;
    uint32_t yday = day - (365 * year + year / 4 - year / 100);
    uint32_t mp   = (5 * yday + 2) / 153;
    uint32_t mday = yday - (153 * mp + 2) / 5 + 1;
    uint32_t mon  = mp < 10 ? mp + 3 : mp - 9;
    int64_t  full = (int64_t)year + era * 400 + (mon <= 2);

    if(full < 1 || full > 9999) return (dos64_time){0};

    return (dos64_time){(uint16_t)full,
                        (uint8_t)mon,
                        (uint8_t)mday,
                        (uint8_t)(rest / 3600),
                        (uint8_t)(rest / 60 % 60),
                        (uint8_t)(rest % 60),
                        (uint8_t)(t->nanoseconds / 10000000)};
}

static unsigned long attributes_of(uint8_t type, uint16_t mode, bool hidden)
{
    unsigned long attributes = type == EXT4R_DIRECTORY ? ATTR_DIRECTORY
                               : type == EXT4R_FILE    ? ATTR_ARCHIVE
                                                       : ATTR_SYSTEM;

    if(type != EXT4R_DIRECTORY && !(mode & MODE_OWNER_WRITE)) attributes |= ATTR_READ_ONLY;

    if(hidden) attributes |= ATTR_HIDDEN;

    return attributes;
}

static void status_of(const ext4r_stat *stat, unsigned long attributes, const uint8_t alias[FS_SHORT_NAME],
                      FILESTATUS_DOS64 *fs)
{
    base_memset(fs, 0, sizeof(*fs));
    fs->ftLastWrite  = time_of(&stat->modified);
    fs->ftLastAccess = time_of(&stat->accessed);
    fs->ftCreation   = stat->has_created ? time_of(&stat->created) : fs->ftLastWrite;
    fs->cbFile       = stat->type == EXT4R_FILE ? stat->size : 0;
    fs->cbFileAlloc  = fs->cbFile;
    fs->ullFileId    = stat->inode;
    fs->attrFile     = attributes;

    if(alias && alias[0])
        fs_short_name_format(alias, codepage_of(active_codepage()), fs->szShortName, sizeof(fs->szShortName));
}

// Listings.

/** Whether DOS can take a name as a long name. */
static bool showable(const char *name, size_t length)
{
    if(!length || name[length - 1] == '.' || name[length - 1] == ' ') return false;

    for(size_t at = 0; at < length;)
    {
        uint32_t c;
        size_t   n = nls_utf8_decode(name + at, length - at, &c);

        if(!n || c < 0x20 || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' ||
           c == '|')
            return false;

        at += n;
    }

    return true;
}

/** A name DOS cannot take, with each byte or character it cannot take made '_', to make its alias from. */
static void sanitize(const char *name, size_t length, char *out)
{
    size_t to = 0;

    for(size_t at = 0; at < length;)
    {
        uint32_t c;
        size_t   n = nls_utf8_decode(name + at, length - at, &c);

        if(!n || c < 0x20 || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' ||
           c == '|')
        {
            out[to++] = '_';
            at += n ? n : 1;
            continue;
        }

        base_memcpy(out + to, name + at, n);
        to += n;
        at += n;
    }

    out[to] = '\0';
}

typedef struct
{
    const listing *l;
} taken_names;

static bool alias_taken(void *context, const uint8_t name[FS_SHORT_NAME])
{
    const listing *l = ((const taken_names *)context)->l;

    for(uint32_t i = 0; i < l->count; i++)
        if(!base_memcmp(l->items[i].alias, name, FS_SHORT_NAME)) return true;

    return false;
}

static void free_listing(listing *l)
{
    dos64k_free(l->items);
    dos64k_free(l->names);
    dos64k_free(l);
}

static void release_listing(listing *l)
{
    if(l && !--l->refs && !l->cached) free_listing(l);
}

/** Appends @p length bytes and a NUL to a listing's names: their place, or UINT32_MAX without memory. */
static uint32_t add_name(listing *l, size_t *used, size_t *size, const char *name, size_t length)
{
    if(*used + length + 1 > *size)
    {
        size_t bigger = (*size ? *size : 1024) * 2;

        while(bigger < *used + length + 1) bigger *= 2;

        char *names = dos64k_alloc(bigger);

        if(!names) return UINT32_MAX;

        if(l->names) base_memcpy(names, l->names, *used);

        dos64k_free(l->names);
        l->names = names;
        *size    = bigger;
    }

    uint32_t at = (uint32_t)*used;

    base_memcpy(l->names + at, name, length);
    l->names[at + length] = '\0';
    *used += length + 1;
    return at;
}

/** Gives every entry its alias: the 8.3 names in upper case their own, then the others in the directory's order. */
static void make_aliases(listing *l, const nls_codepage *codepage, size_t *used, size_t *size)
{
    taken_names taken = {l};
    char       *clean = dos64k_alloc(EXT4R_NAME_MAX + 1);

    if(!clean) return;

    for(uint32_t i = 0; i < l->count; i++)
    {
        item       *e    = &l->items[i];
        const char *name = l->names + e->disk;

        if(showable(name, e->disk_length) && !fs_name_needs_long(name, codepage))
            fs_short_name_parse(name, codepage, e->alias);
    }

    for(uint32_t i = 0; i < l->count; i++)
    {
        item       *e    = &l->items[i];
        const char *name = l->names + e->disk;
        bool        can  = showable(name, e->disk_length);
        uint8_t     alias[FS_SHORT_NAME];

        if(e->alias[0]) continue;

        // A name that is 8.3 but for its case is its own alias, in upper case, when no other entry has it.
        if(!(can && fs_short_name_parse(name, codepage, alias) && !alias_taken(&taken, alias)))
        {
            if(!can) sanitize(name, e->disk_length, clean);

            if(!fs_alias_make(can ? name : clean, codepage, alias_taken, &taken, alias)) continue;
        }

        base_memcpy(e->alias, alias, FS_SHORT_NAME);
    }

    dos64k_free(clean);

    // The names DOS cannot take are shown by their aliases.
    for(uint32_t i = 0; i < l->count; i++)
    {
        item *e = &l->items[i];

        if(showable(l->names + e->disk, e->disk_length))
        {
            e->shown  = e->disk;
            e->usable = true;
        }
        else if(e->alias[0])
        {
            char     shown[FS_SHORT_UTF8];
            size_t   length = fs_short_name_format(e->alias, codepage, shown, sizeof(shown));
            uint32_t at     = add_name(l, used, size, shown, length);

            e->shown  = at;
            e->usable = at != UINT32_MAX;
        }
    }
}

/**
 * Lists directory @p directory, which @p path names as the disk does ("" for the root), for symbolic links to be
 * resolved from: its entries, a link as what it points to.
 */
static int build_listing(volume *v, uint32_t directory, const char *path, uint16_t codepage, listing **out)
{
    listing     *l     = dos64k_alloc(sizeof(*l));
    ext4r_entry *entry = dos64k_alloc(sizeof(*entry));
    size_t       used = 0, size = 0, capacity = 0;
    uint64_t     position = 0;
    int          status   = l && entry ? EXT4R_OK : EXT4R_E_NO_MEMORY;

    if(l)
    {
        l->directory = directory;
        l->codepage  = codepage;
    }

    while(status == EXT4R_OK)
    {
        int r = ext4r_next(v->reader, directory, &position, entry);

        if(r <= 0)
        {
            status = r;
            break;
        }

        if(!base_strcmp(entry->name, ".") || !base_strcmp(entry->name, "..")) continue;

        uint32_t inode = entry->stat.inode;
        uint8_t  type  = entry->stat.type;

        if(type == EXT4R_SYMLINK)
        {
            size_t     length = base_strlen(path);
            ext4r_stat target;

            // One that points nowhere, or into a loop, is left out.
            if(length + 1 + entry->length + 1 > sizeof(link_path)) continue;

            base_memcpy(link_path, path, length);
            link_path[length] = '/';
            base_memcpy(link_path + length + 1, entry->name, entry->length + 1u);

            if(ext4r_lookup(v->reader, link_path, EXT4R_FOLLOW, &target) != EXT4R_OK) continue;

            inode = target.inode;
            type  = target.type;
        }

        if(l->count == capacity)
        {
            uint32_t bigger = capacity ? (uint32_t)capacity * 2 : 64;
            item    *items  = dos64k_alloc(bigger * sizeof(item));

            if(!items)
            {
                status = EXT4R_E_NO_MEMORY;
                break;
            }

            if(l->items) base_memcpy(items, l->items, l->count * sizeof(item));

            dos64k_free(l->items);
            l->items = items;
            capacity = bigger;
        }

        uint32_t at = add_name(l, &used, &size, entry->name, entry->length);

        if(at == UINT32_MAX)
        {
            status = EXT4R_E_NO_MEMORY;
            break;
        }

        item *e = &l->items[l->count++];

        base_memset(e, 0, sizeof(*e));
        e->inode       = inode;
        e->type        = type;
        e->disk        = at;
        e->disk_length = entry->length;
        e->hidden      = entry->name[0] == '.';
    }

    dos64k_free(entry);

    if(status == EXT4R_OK) make_aliases(l, codepage_of(codepage), &used, &size);

    if(status != EXT4R_OK)
    {
        if(l) free_listing(l);

        return error_of(status);
    }

    *out = l;
    return 0;
}

/** The listing of a directory, from the cache or made; the caller holds it until release_listing(). */
static int get_listing(volume *v, uint32_t directory, const char *path, uint16_t codepage, listing **out)
{
    listing **link = &v->listings;

    for(; *link; link = &(*link)->next)
        if((*link)->directory == directory && (*link)->codepage == codepage)
        {
            listing *found = *link;

            // The most recently used goes first.
            *link       = found->next;
            found->next = v->listings;
            v->listings = found;
            found->refs++;
            *out = found;
            return 0;
        }

    listing *l;
    int      error = build_listing(v, directory, path, codepage, &l);

    if(error) return error;

    l->next     = v->listings;
    l->cached   = true;
    l->refs     = 1;
    v->listings = l;

    // The least recently used beyond the cache's size go, or wait for the searches that hold them.
    link = &v->listings;

    for(unsigned n = 0; *link; n++)
    {
        if(n < CACHED_LISTINGS)
        {
            link = &(*link)->next;
            continue;
        }

        listing *gone = *link;

        *link        = gone->next;
        gone->cached = false;

        if(!gone->refs) free_listing(gone);
    }

    *out = l;
    return 0;
}

static void forget_listings(volume *v)
{
    while(v->listings)
    {
        listing *gone = v->listings;

        v->listings  = gone->next;
        gone->cached = false;

        if(!gone->refs) free_listing(gone);
    }
}

/**
 * The entry of a listing a name gives: as written, then without regard to case, then as an alias; -1 for none.
 * @p by_alias tells which.
 */
static int find_item(const listing *l, const char *name, size_t length, const nls_codepage *codepage, bool *by_alias)
{
    *by_alias = false;

    for(uint32_t i = 0; i < l->count; i++)
    {
        const char *shown = l->names + l->items[i].shown;

        if(l->items[i].usable && base_strlen(shown) == length && !base_memcmp(shown, name, length)) return (int)i;
    }

    for(uint32_t i = 0; i < l->count; i++)
        if(l->items[i].usable && !nls_utf8_casecmp(l->names + l->items[i].shown, name)) return (int)i;

    uint8_t parsed[FS_SHORT_NAME];

    if(!fs_short_name_parse(name, codepage, parsed)) return -1;

    for(uint32_t i = 0; i < l->count; i++)
        if(l->items[i].usable && !base_memcmp(l->items[i].alias, parsed, FS_SHORT_NAME))
        {
            *by_alias = true;
            return (int)i;
        }

    return -1;
}

// Paths.

/** The part of a canonical name the volume walks: "\DIR\FILE" of "C:\DIR\FILE". */
static const char *on_volume(const char *name)
{
    if(name[0] && name[1] == ':') name += 2;

    return name;
}

/**
 * Walks a canonical name, whose aliases are those of code page @p codepage. A name missing on the way is
 * ERROR_FILE_NOT_FOUND, as lib/fs's walk tells it, and a file on the way ERROR_PATH_NOT_FOUND. With @p named, writes
 * the path from the volume's root with each name as the disk shows it: the long name, or the alias where the path
 * gave the alias. In another code page @p named_codepage, whose aliases are others, a name given by its alias is the
 * entry's as that code page shows it: its long name, or its alias there when DOS cannot take its long name.
 */
static int walk_in(volume *v, const char *canonical, uint16_t codepage, place *out, char *named, size_t named_size,
                   uint16_t named_codepage)
{
    const char *path     = on_volume(canonical);
    size_t      disk_end = 0, named_end = 0;
    ext4r_stat  stat;

    base_memset(out, 0, sizeof(*out));
    out->inode      = EXT4R_ROOT;
    out->type       = EXT4R_DIRECTORY;
    out->root       = true;
    out->attributes = ATTR_DIRECTORY;
    walk_path[0]    = '\0';

    if(named)
    {
        if(named_size < 2) return ERROR_BUFFER_OVERFLOW;

        base_strlcpy(named, "\\", named_size);
        named_end = 1;
    }

    while(*path)
    {
        while(*path == '\\') path++;

        if(!*path) break;

        const char *end = path;

        while(*end && *end != '\\') end++;

        size_t length = (size_t)(end - path);
        char   component[CCHMAXPATH];

        if(length >= sizeof(component)) return ERROR_PATH_NOT_FOUND;

        base_memcpy(component, path, length);
        component[length] = '\0';

        if(out->type != EXT4R_DIRECTORY) return ERROR_PATH_NOT_FOUND;

        listing *l;
        int      error = get_listing(v, out->inode, walk_path, codepage, &l);

        if(error) return error;

        bool by_alias;
        int  index = find_item(l, component, length, codepage_of(l->codepage), &by_alias);

        if(index < 0)
        {
            release_listing(l);
            return ERROR_FILE_NOT_FOUND;
        }

        const item *e = &l->items[index];

        // A name DOS cannot take is shown by its alias, which names it as an alias does.
        if(e->shown != e->disk) by_alias = true;

        if(named)
        {
            char        alias[FS_SHORT_UTF8];
            const char *shown = l->names + e->shown;
            char       *spare = NULL;

            if(by_alias && named_codepage == codepage)
            {
                fs_short_name_format(e->alias, codepage_of(named_codepage), alias, sizeof(alias));
                shown = alias;
            }
            else if(by_alias)
            {
                // The aliases are made in the code page: in another, the entry is named as that code page's listing
                // shows it, by its long name, or by the alias it has there when DOS cannot take its long name.
                listing *now;
                int      found = (spare = dos64k_alloc(CCHMAXPATH))
                                     ? get_listing(v, out->inode, walk_path, named_codepage, &now)
                                     : ERROR_NOT_ENOUGH_MEMORY;

                if(found)
                {
                    dos64k_free(spare);
                    release_listing(l);
                    return found;
                }

                for(uint32_t i = 0; i < now->count && shown != spare; i++)
                    if(now->items[i].inode == e->inode && now->items[i].usable &&
                       base_strlcpy(spare, now->names + now->items[i].shown, CCHMAXPATH) < CCHMAXPATH)
                        shown = spare;

                release_listing(now);
            }

            size_t n = base_strlen(shown);

            if(named_end + (named_end > 1) + n + 1 > named_size)
            {
                dos64k_free(spare);
                release_listing(l);
                return ERROR_BUFFER_OVERFLOW;
            }

            if(named_end > 1) named[named_end++] = '\\';

            base_memcpy(named + named_end, shown, n + 1);
            named_end += n;
            dos64k_free(spare);
        }

        // The path as the disk names it, from which the reader resolves the symbolic links of the next names.
        if(disk_end + 1 + e->disk_length + 1 > sizeof(walk_path))
        {
            release_listing(l);
            return ERROR_PATH_NOT_FOUND;
        }

        walk_path[disk_end++] = '/';
        base_memcpy(walk_path + disk_end, l->names + e->disk, e->disk_length + 1u);
        disk_end += e->disk_length;

        out->inode = e->inode;
        out->type  = e->type;
        out->root  = false;
        base_memcpy(out->alias, e->alias, FS_SHORT_NAME);

        bool hidden = e->hidden;

        release_listing(l);

        if((error = error_of(ext4r_stat_inode(v->reader, out->inode, &stat)))) return error;

        out->attributes = attributes_of(out->type, stat.mode, hidden);
        path            = end;
    }

    return 0;
}

/** Walks a canonical name in the active code page; @p named as walk_in() writes it. */
static int walk(volume *v, const char *canonical, place *out, char *named, size_t named_size)
{
    uint16_t codepage = active_codepage();

    return walk_in(v, canonical, codepage, out, named, named_size, codepage);
}

/** Splits a canonical name into its directory, which @p dir gets, and its last name, which it returns; NULL for a root.
 */
static const char *split(const char *name, char *dir, size_t size)
{
    const char *last = base_strrchr(name, '\\');

    if(!last || !last[1]) return NULL;

    size_t length = (size_t)(last - name);

    if(length + 2 > size) return NULL;

    base_memcpy(dir, name, length);
    dir[length]     = '\\';
    dir[length + 1] = '\0';

    // "C:\" keeps its backslash; "C:\DIR\" loses it.
    if(length > 0 && dir[length - 1] != ':') dir[length] = '\0';

    return last + 1;
}

// The entry points.

DOS64_FSD_EXPORT int FS_INIT(char *szParm, const dos64_driver_info *pInfo, void *pMiniFSD, unsigned short usInstance)
{
    (void)pInfo, (void)pMiniFSD, (void)usInstance;

    // A parameter is refused, the driver saying nothing, as the kernel tells the user (D279).
    for(const char *p = szParm; p && *p; p++)
        if(*p != ' ' && *p != '\t') return ERROR_INVALID_PARAMETER;

    return 0;
}

/** Whether the volume's superblock, 1024 bytes from its start, has ext2's magic number. */
static bool has_magic(unsigned short hVPB, uint32_t sector_size, const char *boot)
{
    uint8_t magic[2];

    if(sector_size >= 2048)
        base_memcpy(magic, boot + 1024 + 56, sizeof(magic));
    else
    {
        uint8_t *buffer = dos64k_alloc(sector_size);

        if(!buffer || read_sectors((void *)(uintptr_t)hVPB, (1024 + 56) / sector_size, 1, buffer))
        {
            dos64k_free(buffer);
            return false;
        }

        base_memcpy(magic, buffer + (1024 + 56) % sector_size, sizeof(magic));
        dos64k_free(buffer);
    }

    return magic[0] == 0x53 && magic[1] == 0xEF;
}

DOS64_FSD_EXPORT int FS_MOUNT(unsigned short flag, struct vpfsi *pvpfsi, struct vpfsd *pvpfsd, unsigned short hVPB,
                              char *pBoot)
{
    volume *v;

    base_memcpy(&v, pvpfsd->vpi_work, sizeof(v));

    if(flag == MOUNT_VOL_REMOVED) return 0;

    if(flag == MOUNT_RELEASE)
    {
        if(!v) return 0;

        forget_listings(v);
        ext4r_unmount(v->reader);
        dos64k_free(v);
        base_memset(pvpfsd->vpi_work, 0, sizeof(pvpfsd->vpi_work));
        return 0;
    }

    if(flag != MOUNT_MOUNT) return ERROR_NOT_SUPPORTED;

    uint32_t sector_size = pvpfsi->vpi_bsize;

    if(sector_size < 512 || sector_size > 4096 || pvpfsi->vpi_totsec < 4096 / sector_size ||
       !has_magic(hVPB, sector_size, pBoot))
        return ERROR_VOLUME_NOT_MOUNTED;

    ext4r_volume *reader;
    int           status = ext4r_mount(read_sectors, (void *)(uintptr_t)hVPB, sector_size, pvpfsi->vpi_totsec, &reader);

    if(status == EXT4R_E_UNSUPPORTED) dos64k_log("EXT4.IFS: a volume needs a feature the driver does not read");

    if(status == EXT4R_E_IO) return ERROR_GEN_FAILURE;

    if(status == EXT4R_E_NO_MEMORY) return ERROR_NOT_ENOUGH_MEMORY;

    if(status != EXT4R_OK) return ERROR_VOLUME_NOT_MOUNTED;

    ext4r_info info;

    ext4r_get_info(reader, &info);

    if(!(v = dos64k_alloc(sizeof(*v))))
    {
        ext4r_unmount(reader);
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    v->reader     = reader;
    v->hvpb       = hVPB;
    v->block_size = info.block_size;
    base_strlcpy(v->label, info.label, sizeof(v->label));

    // The serial number is the first four bytes of the UUID, as Linux's blkid writes them first.
    v->serial =
        (uint32_t)info.uuid[0] << 24 | (uint32_t)info.uuid[1] << 16 | (uint32_t)info.uuid[2] << 8 | info.uuid[3];

    // ext4 for the features ext3 lacks (extents, 64-bit, flexible groups, huge files, large inodes' extra fields...),
    // ext3 for a journal, else ext2.
    bool four = (info.incompat & ~0x0006u) || (info.ro_compat & ~0x0003u);

    base_strlcpy(v->type, four ? "ext4" : (info.compat & 0x0004) ? "ext3" : "ext2", sizeof(v->type));

    pvpfsi->vpi_vid = v->serial ? v->serial : 1;
    base_strlcpy(pvpfsi->vpi_text, v->label, sizeof(pvpfsi->vpi_text));
    base_memcpy(pvpfsd->vpi_work, &v, sizeof(v));
    dos64k_log("EXT4.IFS: mounts %s volume \"%s\"%s", v->type, v->label,
               info.replayed ? ", its journal replayed in memory" : "");
    return 0;
}

DOS64_FSD_EXPORT int FS_FSINFO(unsigned short flag, unsigned short hVPB, char *pData, unsigned short cbData,
                               unsigned short level)
{
    volume *v = volume_of(hVPB);

    if(!v) return ERROR_INVALID_DRIVE;

    if(flag == INFO_SET) return ERROR_WRITE_PROTECT;

    if(flag != INFO_RETRIEVE) return ERROR_INVALID_FUNCTION;

    if(level != FSIL_DOS64) return ERROR_NOT_SUPPORTED;

    if(cbData < sizeof(FSINFO_DOS64)) return ERROR_BUFFER_OVERFLOW;

    ext4r_info    info;
    FSINFO_DOS64  out;
    struct vpfsi *fsi;
    struct vpfsd *fsd;

    ext4r_get_info(v->reader, &info);
    FSH_GETVOLPARM(hVPB, &fsi, &fsd);
    base_memset(&out, 0, sizeof(out));
    base_strlcpy(out.szFileSystem, v->type, sizeof(out.szFileSystem));
    base_strlcpy(out.szLabel, v->label, sizeof(out.szLabel));
    out.ulSerial       = v->serial;
    out.cbSector       = fsi->vpi_bsize;
    out.cbCluster      = info.block_size;
    out.cClusters      = info.blocks;
    out.cClustersAvail = info.free_blocks;
    base_memcpy(pData, &out, sizeof(out));
    return 0;
}

DOS64_FSD_EXPORT int FS_CHDIR(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pDir,
                              unsigned short iCurDirEnd)
{
    (void)pcdfsd, (void)iCurDirEnd;

    if(flag == CD_FREE) return 0;

    volume *v = volume_of(pcdfsi->cdi_hVPB);
    place   p;

    if(!v) return ERROR_INVALID_DRIVE;

    int error = walk(v, flag == CD_VERIFY ? pcdfsi->cdi_curdir : pDir, &p, NULL, 0);

    if(!error && p.type != EXT4R_DIRECTORY) error = ERROR_PATH_NOT_FOUND;

    return error == ERROR_FILE_NOT_FOUND ? ERROR_PATH_NOT_FOUND : error;
}

DOS64_FSD_EXPORT int FS_PATHINFO(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName,
                                 unsigned short iCurDirEnd, unsigned short level, char *pData, unsigned short cbData)
{
    (void)pcdfsd, (void)iCurDirEnd;

    volume *v = volume_of(pcdfsi->cdi_hVPB);
    place   p;

    if(!v) return ERROR_INVALID_DRIVE;

    if(level == FIL_CASEPRESERVED)
    {
        if(flag != PI_RETRIEVE) return ERROR_INVALID_FUNCTION;

        if(cbData < 4) return ERROR_BUFFER_OVERFLOW;

        // The drive's letter, then the path as the disk names it.
        pData[0] = pName[0];
        pData[1] = ':';
        return walk(v, pName, &p, pData + 2, (size_t)cbData - 2);
    }

    if(level != FIL_DOS64) return ERROR_NOT_SUPPORTED;

    int error = walk(v, pName, &p, NULL, 0);

    if(error) return error;

    if(flag == PI_SET) return ERROR_WRITE_PROTECT;

    if(flag != PI_RETRIEVE) return ERROR_INVALID_FUNCTION;

    if(cbData < sizeof(FILESTATUS_DOS64)) return ERROR_BUFFER_OVERFLOW;

    ext4r_stat       stat;
    FILESTATUS_DOS64 fs;

    if((error = error_of(ext4r_stat_inode(v->reader, p.inode, &stat)))) return error;

    status_of(&stat, p.attributes, p.alias, &fs);
    base_memcpy(pData, &fs, sizeof(fs));
    return 0;
}

DOS64_FSD_EXPORT int FS_FILEATTRIBUTE(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName,
                                      unsigned short iCurDirEnd, unsigned short *pAttr)
{
    (void)pcdfsd, (void)iCurDirEnd;

    volume *v = volume_of(pcdfsi->cdi_hVPB);
    place   p;

    if(!v) return ERROR_INVALID_DRIVE;

    int error = walk(v, pName, &p, NULL, 0);

    if(error) return error;

    if(flag == FA_SET) return ERROR_WRITE_PROTECT;

    if(flag != FA_RETRIEVE) return ERROR_INVALID_FUNCTION;

    *pAttr = (unsigned short)p.attributes;
    return 0;
}

// Searches.

static search *search_of(struct fsfsd *pfsfsd)
{
    search *s;

    base_memcpy(&s, pfsfsd->fsd_work, sizeof(s));
    return s;
}

static bool is_dots(const char *name) { return !base_strcmp(name, ".") || !base_strcmp(name, ".."); }

/** Whether an entry is one the search returns: its attributes allowed, its long name or its alias matching. */
static bool wanted(const search *s, const char *name, const char *alias, unsigned long attributes)
{
    unsigned may  = s->attr & (ATTR_HIDDEN | ATTR_SYSTEM | ATTR_DIRECTORY);
    unsigned must = (unsigned)(s->attr >> 8) & 0x3F;

    if((attributes & (ATTR_HIDDEN | ATTR_SYSTEM | ATTR_DIRECTORY)) & ~may) return false;

    if((attributes & must) != must) return false;

    if(!(s->attr & FILE_NON83) && !is_dots(name) && alias[0] && base_strcmp(name, alias)) return false;

    return !FSH_WILDMATCH((char *)s->pattern, (char *)name) ||
           (alias[0] && !FSH_WILDMATCH((char *)s->pattern, (char *)alias));
}

/** Writes the record of an entry; false when it does not fit. */
static bool record_out(const char *name, const ext4r_stat *stat, unsigned long attributes,
                       const uint8_t alias[FS_SHORT_NAME], unsigned long long position, char **at, unsigned short *left,
                       unsigned short flags)
{
    size_t length = base_strnlen(name, CCHMAXNAME_DOS64);
    size_t needed = FINDBUF_DOS64_SIZE(length) + ((flags & FF_GETPOS) ? sizeof(position) : 0);

    if(needed > *left) return false;

    if(flags & FF_GETPOS)
    {
        base_memcpy(*at, &position, sizeof(position));
        *at += sizeof(position);
    }

    FINDBUF_DOS64 *record = (FINDBUF_DOS64 *)(void *)*at;

    status_of(stat, attributes, alias, &record->fs);
    record->cbName = (unsigned short)length;
    base_memcpy(record->szName, name, length);
    record->szName[length] = '\0';
    *at += FINDBUF_DOS64_SIZE(length);
    *left = (unsigned short)(*left - needed);
    return true;
}

/** Fills @p pData with up to @p *pcMatch matching records, from the search's next entry. */
static int find_some(search *s, char *pData, unsigned short cbData, unsigned short *pcMatch, unsigned short level,
                     unsigned short flags)
{
    if(level != FIL_DOS64) return ERROR_NOT_SUPPORTED;

    const nls_codepage *codepage     = codepage_of(s->l->codepage);
    unsigned short      wanted_count = *pcMatch ? *pcMatch : 1, found = 0, left = cbData;
    char               *at = pData;

    *pcMatch = 0;

    while(found < wanted_count && s->next < SEARCH_FIRST + s->l->count)
    {
        uint32_t       index = s->next;
        const char    *name;
        uint32_t       inode;
        bool           hidden              = false;
        uint8_t        type                = EXT4R_DIRECTORY;
        uint8_t        none[FS_SHORT_NAME] = {0};
        const uint8_t *alias               = none;
        ext4r_stat     stat;

        if(index < SEARCH_FIRST)
        {
            name  = index == SEARCH_SELF ? "." : "..";
            inode = index == SEARCH_SELF ? s->self : s->parent;
        }
        else
        {
            const item *e = &s->l->items[index - SEARCH_FIRST];

            if(!e->usable)
            {
                s->next++;
                continue;
            }

            name   = s->l->names + e->shown;
            inode  = e->inode;
            hidden = e->hidden;
            type   = e->type;
            alias  = e->alias;
        }

        // An entry whose inode cannot be read is left out.
        if(ext4r_stat_inode(s->v->reader, inode, &stat) != EXT4R_OK)
        {
            s->next++;
            continue;
        }

        unsigned long attributes                 = attributes_of(type, stat.mode, hidden);
        char          shown_alias[FS_SHORT_UTF8] = "";

        if(alias[0]) fs_short_name_format(alias, codepage, shown_alias, sizeof(shown_alias));

        if(!wanted(s, name, shown_alias, attributes))
        {
            s->next++;
            continue;
        }

        // The position is the entry's index and one: a search goes on with the entry after it.
        if(!record_out(name, &stat, attributes, alias, (unsigned long long)index + 1, &at, &left, flags))
        {
            if(!found) return ERROR_BUFFER_OVERFLOW;

            break;
        }

        s->next++;
        found++;
    }

    *pcMatch = found;
    return found ? 0 : ERROR_NO_MORE_FILES;
}

DOS64_FSD_EXPORT int FS_FINDFIRST(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd,
                                  unsigned short attr, struct fsfsi *pfsfsi, struct fsfsd *pfsfsd, char *pData,
                                  unsigned short cbData, unsigned short *pcMatch, unsigned short level,
                                  unsigned short flags)
{
    (void)pcdfsd, (void)iCurDirEnd;

    volume *v = volume_of(pcdfsi->cdi_hVPB);

    base_memset(pfsfsd->fsd_work, 0, sizeof(pfsfsd->fsd_work));

    if(!v) return ERROR_INVALID_DRIVE;

    if(level != FIL_DOS64) return ERROR_NOT_SUPPORTED;

    char        dir[CCHMAXPATH];
    const char *last = split(pName, dir, sizeof(dir));
    place       p;

    if(!last || base_strlen(last) >= CCHMAXPATH) return ERROR_PATH_NOT_FOUND;

    int error = walk(v, dir, &p, NULL, 0);

    if(!error && p.type != EXT4R_DIRECTORY) error = ERROR_PATH_NOT_FOUND;

    if(error) return error == ERROR_FILE_NOT_FOUND ? ERROR_PATH_NOT_FOUND : error;

    search *s = dos64k_alloc(sizeof(*s));

    if(!s) return ERROR_NOT_ENOUGH_MEMORY;

    s->v    = v;
    s->attr = attr;
    s->self = p.inode;
    s->next = p.root ? SEARCH_FIRST : SEARCH_SELF;
    base_strlcpy(s->pattern, last, sizeof(s->pattern));

    // ".." is the directory's own, as the disk keeps it: its parent, where a symbolic link was not followed to it.
    ext4r_stat parent;

    s->parent = !p.root && ext4r_find(v->reader, p.inode, "..", 2, &parent) == EXT4R_OK ? parent.inode : p.inode;

    // walk() left walk_path naming the directory as the disk does.
    if((error = get_listing(v, p.inode, walk_path, active_codepage(), &s->l)))
    {
        dos64k_free(s);
        return error;
    }

    pfsfsi->fsi_hVPB = pcdfsi->cdi_hVPB;
    base_memcpy(pfsfsd->fsd_work, &s, sizeof(s));
    return find_some(s, pData, cbData, pcMatch, level, flags);
}

DOS64_FSD_EXPORT int FS_FINDNEXT(struct fsfsi *pfsfsi, struct fsfsd *pfsfsd, char *pData, unsigned short cbData,
                                 unsigned short *pcMatch, unsigned short level, unsigned short flags)
{
    (void)pfsfsi;

    search *s = search_of(pfsfsd);

    return s ? find_some(s, pData, cbData, pcMatch, level, flags) : ERROR_INVALID_HANDLE;
}

DOS64_FSD_EXPORT int FS_FINDFROMNAME(struct fsfsi *pfsfsi, struct fsfsd *pfsfsd, char *pData, unsigned short cbData,
                                     unsigned short *pcMatch, unsigned short level, unsigned long long position,
                                     char *pName, unsigned short flags)
{
    (void)pfsfsi, (void)pName;

    search *s = search_of(pfsfsd);

    if(!s) return ERROR_INVALID_HANDLE;

    // The listing of a volume never written keeps its order: the position tells the entry to go on after.
    s->next = (uint32_t)(position > SEARCH_FIRST + s->l->count ? SEARCH_FIRST + s->l->count : position);
    return find_some(s, pData, cbData, pcMatch, level, flags);
}

DOS64_FSD_EXPORT int FS_FINDCLOSE(struct fsfsi *pfsfsi, struct fsfsd *pfsfsd)
{
    (void)pfsfsi;

    search *s = search_of(pfsfsd);

    if(!s) return 0;

    release_listing(s->l);
    dos64k_free(s);
    base_memset(pfsfsd->fsd_work, 0, sizeof(pfsfsd->fsd_work));
    return 0;
}

// Files.

static open_file *open_of(struct sffsd *psffsd) { return (open_file *)(void *)psffsd->sfd_work; }

DOS64_FSD_EXPORT int FS_OPENCREATE(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd,
                                   struct sffsi *psffsi, struct sffsd *psffsd, unsigned long ulOpenMode,
                                   unsigned short usOpenFlag, unsigned short *pusAction, unsigned short usAttr,
                                   char *pcEABuf, unsigned short *pfgenflag)
{
    (void)pcdfsd, (void)iCurDirEnd, (void)usAttr, (void)pcEABuf;

    volume *v = volume_of(pcdfsi->cdi_hVPB);
    place   p;

    if(pfgenflag) *pfgenflag = 0;

    base_memset(psffsd->sfd_work, 0, sizeof(psffsd->sfd_work));

    if(!v) return ERROR_INVALID_DRIVE;

    int error = walk(v, pName, &p, NULL, 0);

    if(error == ERROR_FILE_NOT_FOUND && (usOpenFlag & 0xF0) == OPEN_ACTION_CREATE_IF_NEW)
    {
        // A file to be made: the volume cannot take it, where its directory is there to hold it.
        char  dir[CCHMAXPATH];
        place d;

        if(!split(pName, dir, sizeof(dir)) || walk(v, dir, &d, NULL, 0) || d.type != EXT4R_DIRECTORY)
            return ERROR_PATH_NOT_FOUND;

        return ERROR_WRITE_PROTECT;
    }

    if(error) return error;

    unsigned long access = ulOpenMode & DOS64_OPEN_ACCESS;

    if(p.type == EXT4R_DIRECTORY) return ERROR_ACCESS_DENIED;

    if((usOpenFlag & 0x0F) == OPEN_ACTION_FAIL_IF_EXISTS) return ERROR_FILE_EXISTS;

    if((usOpenFlag & 0x0F) == OPEN_ACTION_REPLACE_IF_EXISTS || access == DOS64_OPEN_WRITE ||
       access == DOS64_OPEN_READ_WRITE)
        return ERROR_WRITE_PROTECT;

    ext4r_stat stat;

    if((error = error_of(ext4r_stat_inode(v->reader, p.inode, &stat)))) return error;

    // Devices, FIFOs and sockets have nothing to read here, and encrypted files cannot be read.
    if(p.type != EXT4R_FILE || (stat.flags & INODE_FLAG_ENCRYPT)) return ERROR_ACCESS_DENIED;

    open_file *o = open_of(psffsd);

    o->inode      = p.inode;
    o->attributes = p.attributes;
    base_memcpy(o->alias, p.alias, FS_SHORT_NAME);

    psffsi->sfi_mtime     = time_of(&stat.modified);
    psffsi->sfi_atime     = time_of(&stat.accessed);
    psffsi->sfi_ctime     = stat.has_created ? time_of(&stat.created) : psffsi->sfi_mtime;
    psffsi->sfi_sizel     = (long long)stat.size;
    psffsi->sfi_positionl = 0;
    psffsi->sfi_type      = STYPE_FILE;
    psffsi->sfi_DOSattr   = (unsigned char)p.attributes;
    psffsi->sfi_fileid    = p.inode;

    if(pusAction) *pusAction = FILE_EXISTED;

    return 0;
}

DOS64_FSD_EXPORT int FS_READ(struct sffsi *psffsi, struct sffsd *psffsd, char *pData, unsigned long *pLen,
                             unsigned short IOflag)
{
    (void)IOflag;

    volume    *v    = volume_of(psffsi->sfi_hVPB);
    open_file *o    = open_of(psffsd);
    size_t     done = 0;

    if(!v || !o->inode)
    {
        *pLen = 0;
        return ERROR_INVALID_HANDLE;
    }

    int status = ext4r_read(v->reader, o->inode, (uint64_t)psffsi->sfi_positionl, pData, *pLen, &done);

    psffsi->sfi_positionl += (long long)done;
    *pLen = (unsigned long)done;
    return error_of(status);
}

DOS64_FSD_EXPORT int FS_CHGFILEPTRL(struct sffsi *psffsi, struct sffsd *psffsd, long long offset, unsigned short type,
                                    unsigned short IOflag)
{
    (void)psffsd, (void)IOflag;

    if(type > CFP_RELEND) return ERROR_INVALID_FUNCTION;

    long long base = type == CFP_RELBEGIN ? 0 : type == CFP_RELCUR ? psffsi->sfi_positionl : psffsi->sfi_sizel;

    if(base + offset < 0) return ERROR_SEEK;

    psffsi->sfi_positionl = base + offset;
    return 0;
}

DOS64_FSD_EXPORT int FS_FILEINFO(unsigned short flag, struct sffsi *psffsi, struct sffsd *psffsd, unsigned short level,
                                 char *pData, unsigned short cbData, unsigned short IOflag)
{
    (void)IOflag;

    volume    *v = volume_of(psffsi->sfi_hVPB);
    open_file *o = open_of(psffsd);

    if(!v || !o->inode) return ERROR_INVALID_HANDLE;

    if(flag == FI_SET) return ERROR_WRITE_PROTECT;

    if(flag != FI_RETRIEVE) return ERROR_INVALID_FUNCTION;

    if(level != FIL_DOS64) return ERROR_NOT_SUPPORTED;

    if(cbData < sizeof(FILESTATUS_DOS64)) return ERROR_BUFFER_OVERFLOW;

    ext4r_stat       stat;
    FILESTATUS_DOS64 fs;
    int              error = error_of(ext4r_stat_inode(v->reader, o->inode, &stat));

    if(error) return error;

    status_of(&stat, o->attributes, o->alias, &fs);
    base_memcpy(pData, &fs, sizeof(fs));
    return 0;
}

DOS64_FSD_EXPORT int FS_CLOSE(unsigned short type, unsigned short IOflag, struct sffsi *psffsi, struct sffsd *psffsd)
{
    (void)IOflag, (void)psffsi;

    if(type == FS_CL_FORSYS) base_memset(psffsd->sfd_work, 0, sizeof(psffsd->sfd_work));

    return 0;
}

DOS64_FSD_EXPORT int FS_COMMIT(unsigned short type, unsigned short IOflag, struct sffsi *psffsi, struct sffsd *psffsd)
{
    (void)type, (void)IOflag, (void)psffsi, (void)psffsd;

    return 0;
}

DOS64_FSD_EXPORT int FS_FLUSHBUF(unsigned short hVPB, unsigned short flag)
{
    (void)hVPB, (void)flag;

    return 0;
}

DOS64_FSD_EXPORT void FS_EXIT(unsigned short uid, unsigned long long pid, unsigned short pdb)
{ (void)uid, (void)pid, (void)pdb; }

DOS64_FSD_EXPORT int FS_PROCESSNAME(char *pNameBuf)
{
    (void)pNameBuf;

    return 0;
}

DOS64_FSD_EXPORT int FS_SHUTDOWN(unsigned short type, unsigned long reserved)
{
    (void)type, (void)reserved;

    return 0;
}

DOS64_FSD_EXPORT int FS_FSCTL(union argdat *pArgDat, unsigned short iArgType, unsigned short func, char *pParm,
                              unsigned long lenParm, unsigned long *plenParmIO, char *pData, unsigned long lenData,
                              unsigned long *plenDataIO)
{
    (void)plenParmIO;

    switch(func)
    {
        case FSCTL_FUNC_EASIZE:
        {
            unsigned short sizes[2] = {0, 0};

            if(lenData < sizeof(sizes)) return ERROR_BUFFER_OVERFLOW;

            base_memcpy(pData, sizes, sizeof(sizes));

            if(plenDataIO) *plenDataIO = sizeof(sizes);

            return 0;
        }
        case FSCTL_FUNC_CODEPAGE:
            // The aliases of a listing are its code page's: listings are made again in the new one as they are used.
            return 0;
        case FSCTL_FUNC_RECODE:
        {
            unsigned short from;

            if(iArgType != FSCTL_ARG_CURNAME || lenParm < sizeof(from) || !pData || !lenData)
                return ERROR_INVALID_PARAMETER;

            base_memcpy(&from, pParm, sizeof(from));

            volume *v = volume_of(pArgDat->cd.pcdfsi->cdi_hVPB);
            char    out[CCHMAXPATH];
            place   p;

            if(!v) return ERROR_INVALID_DRIVE;

            // The path's aliases are found in the listings of the code page it was written in, and written in the
            // active one; its long names stay as they are.
            int error = walk_in(v, pData, from, &p, out, sizeof(out), active_codepage());

            if(error) return error;

            if(base_strlen(out) >= lenData) return ERROR_BUFFER_OVERFLOW;

            base_strlcpy(pData, out, lenData);

            if(plenDataIO) *plenDataIO = (unsigned long)base_strlen(out) + 1;

            return 0;
        }
        default:
            return ERROR_NOT_SUPPORTED;
    }
}

// What a read-only volume refuses.

DOS64_FSD_EXPORT int FS_DELETE(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pFile, unsigned short iCurDirEnd)
{
    (void)pcdfsi, (void)pcdfsd, (void)pFile, (void)iCurDirEnd;

    return ERROR_WRITE_PROTECT;
}

DOS64_FSD_EXPORT int FS_MKDIR(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd,
                              char *pEABuf, unsigned short flags)
{
    (void)pcdfsi, (void)pcdfsd, (void)pName, (void)iCurDirEnd, (void)pEABuf, (void)flags;

    return ERROR_WRITE_PROTECT;
}

DOS64_FSD_EXPORT int FS_MOVE(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pSrc, unsigned short iSrcCurDirEnd,
                             char *pDst, unsigned short iDstCurDirEnd, unsigned short flags)
{
    (void)pcdfsi, (void)pcdfsd, (void)pSrc, (void)iSrcCurDirEnd, (void)pDst, (void)iDstCurDirEnd, (void)flags;

    return ERROR_WRITE_PROTECT;
}

DOS64_FSD_EXPORT int FS_RMDIR(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd)
{
    (void)pcdfsi, (void)pcdfsd, (void)pName, (void)iCurDirEnd;

    return ERROR_WRITE_PROTECT;
}

DOS64_FSD_EXPORT int FS_NEWSIZEL(struct sffsi *psffsi, struct sffsd *psffsd, unsigned long long len,
                                 unsigned short IOflag)
{
    (void)psffsi, (void)psffsd, (void)len, (void)IOflag;

    return ERROR_WRITE_PROTECT;
}

DOS64_FSD_EXPORT int FS_WRITE(struct sffsi *psffsi, struct sffsd *psffsd, char *pData, unsigned long *pLen,
                              unsigned short IOflag)
{
    (void)psffsi, (void)psffsd, (void)pData, (void)IOflag;

    *pLen = 0;
    return ERROR_WRITE_PROTECT;
}

DOS64_FSD_EXPORT int FS_COPY(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pSrc,
                             unsigned short iSrcCurDirEnd, char *pDst, unsigned short iDstCurDirEnd,
                             unsigned short nameType)
{
    (void)flag, (void)pcdfsi, (void)pcdfsd, (void)pSrc, (void)iSrcCurDirEnd, (void)pDst, (void)iDstCurDirEnd,
        (void)nameType;

    return ERROR_CANNOT_COPY;
}

// What a local file system without locks, devices or a network does not do.

DOS64_FSD_EXPORT int FS_ATTACH(unsigned short flag, char *pDev, struct vpfsd *pvpfsd, struct cdfsd *pcdfsd, void *pParm,
                               unsigned short *pLen)
{
    (void)flag, (void)pDev, (void)pvpfsd, (void)pcdfsd, (void)pParm, (void)pLen;

    return ERROR_NOT_SUPPORTED;
}

DOS64_FSD_EXPORT int FS_FILELOCKSL(struct sffsi *psffsi, struct sffsd *psffsd, struct filelockl *pUnLockRange,
                                   struct filelockl *pLockRange, unsigned long timeout, unsigned long flags)
{
    (void)psffsi, (void)psffsd, (void)pUnLockRange, (void)pLockRange, (void)timeout, (void)flags;

    return ERROR_NOT_SUPPORTED;
}

DOS64_FSD_EXPORT int FS_IOCTL(struct sffsi *psffsi, struct sffsd *psffsd, unsigned short cat, unsigned short func,
                              char *pParm, unsigned long lenMaxParm, unsigned long *plenInOutParm, char *pData,
                              unsigned long lenMaxData, unsigned long *plenInOutData)
{
    (void)psffsi, (void)psffsd, (void)cat, (void)func, (void)pParm, (void)lenMaxParm, (void)plenInOutParm, (void)pData,
        (void)lenMaxData, (void)plenInOutData;

    return ERROR_NOT_SUPPORTED;
}

DOS64_FSD_EXPORT int FS_VERIFYUNCNAME(unsigned short flag, char *pName)
{
    (void)flag, (void)pName;

    return ERROR_NOT_SUPPORTED;
}