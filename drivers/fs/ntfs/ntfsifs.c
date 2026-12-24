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
 * @file ntfsifs.c
 * @brief NTFS.IFS: NTFS volumes, read only, through the NTFS reader on DOS64's installable file system interface.
 *
 * A local FSD (D392) that only translates: FS_MOUNT takes the volumes whose boot sector says "NTFS    " and mounts
 * them with the reader (ntfsread.h, D393), whose sectors come through FSH_DOVOLIO; paths are opened through the
 * reader, which finds long names and Windows' own short names without regard to case; nothing is ever written, so
 * whatever would change the volume answers ERROR_WRITE_PROTECT.
 *
 * Every name has an 8.3 alias, as DOS64's file systems give them, made when a directory is listed and kept with its
 * listing: Windows' short name of the name when it has one the active code page can spell, else the long name itself
 * when it is an 8.3 name, else an alias made as Windows makes them (fs_alias_make()), unique in its directory, in the
 * order of the directory's index. As the volume never changes, a listing stays true: the last few are kept, so that
 * searches, aliases and the short names of FIL_DOS64 do not list a directory again; a change of code page drops them.
 * A path that names a directory or a file by an alias the reader does not know is walked a name at a time through
 * those listings.
 *
 * Times are NTFS's, UTC, given in local time through dos64k_local_time(); the attributes are NTFS's DOS ones. A file's
 * id is its MFT record's number, the same for each of its names. The reader is not reentrant, and the kernel never
 * enters an FSD twice at once (D392), which serialises every call.
 */

#include <base/string.h>
#include <fs/names.h>
#include <nls/codepage.h>

#include <dos64/ifs.h>

#include "ntfsread.h"

DOS64_FSD_EXPORT char          FS_NAME[]    = "NTFS";
DOS64_FSD_EXPORT unsigned long FS_ATTRIBUTE = FSA_LVL7 | FSA_LARGEFILE | FSA_VERSION(DOS64_IFS_VERSION);

#define LISTINGS   8     ///< The directories' listings kept, for each volume.
#define LONG_PATH  4096  ///< Bytes of a path of long names: an alias of 12 bytes may stand for a name of 765.
#define DOS_ATTRS  0x37  ///< NTFS's attributes that are DOS's: read-only, hidden, system, directory, archive.
#define LABEL_SIZE (3 * 128 + 1)

#define POSITION_SELF   0xFFFFFFFFFFFFFFFEull  ///< The position of ".".
#define POSITION_PARENT 0xFFFFFFFFFFFFFFFDull  ///< The position of "..".

/** One name of a directory's listing. */
typedef struct
{
    struct ntfs_rd_info info;
    uint32_t            name;      ///< Where its long name starts in the listing's names.
    uint16_t            name_len;  ///< Its length in bytes.
    bool                aliased;   ///< It has an alias, @c alias.
    uint8_t             alias[FS_SHORT_NAME];
} dir_entry;

/** A directory's names, in the order of its index, with their aliases. */
typedef struct
{
    uint64_t            dir;  ///< The directory's MFT record.
    const nls_codepage *codepage;
    dir_entry          *entries;
    uint32_t            count, capacity;
    char               *names;
    uint32_t            names_used, names_capacity;
    uint32_t           *hash;  ///< The entries by alias, each its index and one, 0 for none.
    uint32_t            hash_size;
    unsigned            refs;  ///< The cache's and each search's.
    uint64_t            used;  ///< When it was last asked for, to drop the oldest.
    bool                failed;
} listing;

/** A volume: in its VPB's vpfsd, a pointer to this. */
typedef struct volume
{
    struct ntfs_rd_volume *rd;
    unsigned short         hvpb;
    uint32_t               sector_size;
    uint64_t               serial;
    char                   label[64];
    listing               *cache[LISTINGS];
    struct volume         *next;
} volume;

/** An open file: in its sffsd, a pointer to this. */
typedef struct
{
    volume              *v;
    struct ntfs_rd_file *file;
    char                *path;  ///< Its path of long names, for FIL_DOS64's short name.
} open_file;

#define DOTS_SELF    0  ///< "." comes next.
#define DOTS_PARENT  1  ///< ".." comes next.
#define DOTS_ENTRIES 2  ///< The directory's names come next.

/** A search: in its fsfsd, a pointer to this. */
typedef struct
{
    volume             *v;
    listing            *l;
    struct ntfs_rd_info self, parent;  ///< What "." and ".." show.
    bool                root;
    int                 stage;  ///< DOTS_*.
    uint32_t            next;   ///< The index of the entry to look at next.
    unsigned short      attr;
    char                pattern[CCHMAXPATH];
} search;

static bool                started;        ///< The reader is ready.
static const nls_codepage *codepage;       ///< The active code page, which the aliases are made in.
static volume             *volumes;        ///< Every volume mounted, for a change of code page.
static uint64_t            listing_clock;  ///< Counts the listings asked for.

// The reader's services.

static void log_message(const char *message) { dos64k_log("NTFS.IFS: %s", message); }

static const struct ntfs_rd_host host = {dos64k_alloc, dos64k_free, log_message};

static int error_of(int error)
{
    switch(error)
    {
        case 0:
            return 0;
        case NTFS_RD_ENOENT:
        case NTFS_RD_ENAMETOOLONG:
            return ERROR_FILE_NOT_FOUND;
        case NTFS_RD_ENOTDIR:
            return ERROR_PATH_NOT_FOUND;
        case NTFS_RD_ENOMEM:
            return ERROR_NOT_ENOUGH_MEMORY;
        case NTFS_RD_EACCES:
        case NTFS_RD_EISDIR:
            return ERROR_ACCESS_DENIED;
        case NTFS_RD_EOPNOTSUPP:
            return ERROR_NOT_SUPPORTED;
        case NTFS_RD_EINVAL:
            return ERROR_INVALID_NAME;
        default:
            return ERROR_GEN_FAILURE;
    }
}

static const nls_codepage *active_codepage(void)
{
    unsigned short number = 437;

    FSH_QSYSINFO(QSI_CODEPAGE, &number, sizeof(number));

    const nls_codepage *found = nls_codepage_find(number);

    return found ? found : nls_codepage_find(437);
}

/** The volume of a VPB, or NULL. */
static volume *volume_of(unsigned short hVPB)
{
    struct vpfsi *fsi;
    struct vpfsd *fsd;
    volume       *v;

    if(FSH_GETVOLPARM(hVPB, &fsi, &fsd)) return NULL;

    base_memcpy(&v, fsd->vpi_work, sizeof(v));
    return v;
}

static int device_read(void *context, uint64_t sector, uint32_t count, void *buffer)
{
    unsigned long done = count;

    return FSH_DOVOLIO(DVIO_OPREAD, DVIO_ALLOWFAIL | DVIO_ALLOWRETRY, (unsigned short)(uintptr_t)context, buffer, &done,
                       sector) ||
           done != count;
}

// Times: NTFS's, 100 ns units since 1601 in UTC, as DOS64's local dos64_time.

static dos64_time time_of(uint64_t ntfs)
{
    if(!ntfs) return (dos64_time){0};

    int64_t ticks   = (int64_t)(ntfs - 116444736000000000ull);  // Since 1970.
    int64_t seconds = ticks / 10000000, rest = ticks % 10000000;

    if(rest < 0)
    {
        rest += 10000000;
        seconds--;
    }

    seconds = dos64k_local_time(seconds);

    int64_t days = seconds / 86400, of_day = seconds % 86400;

    if(of_day < 0)
    {
        of_day += 86400;
        days--;
    }

    // The civil date of a day count, in the proleptic Gregorian calendar, by eras of 400 years from 1 March 0000.
    days += 719468;

    int64_t  era   = (days >= 0 ? days : days - 146096) / 146097;
    uint64_t doe   = (uint64_t)(days - era * 146097);
    uint64_t yoe   = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    uint64_t doy   = doe - (365 * yoe + yoe / 4 - yoe / 100);
    uint64_t mp    = (5 * doy + 2) / 153;
    unsigned day   = (unsigned)(doy - (153 * mp + 2) / 5 + 1);
    unsigned month = (unsigned)(mp < 10 ? mp + 3 : mp - 9);
    int64_t  year  = (int64_t)yoe + era * 400 + (month <= 2);

    if(year < 1 || year > 65535) return (dos64_time){0};

    return (dos64_time){(uint16_t)year,
                        (uint8_t)month,
                        (uint8_t)day,
                        (uint8_t)(of_day / 3600),
                        (uint8_t)(of_day / 60 % 60),
                        (uint8_t)(of_day % 60),
                        (uint8_t)(rest / 100000)};
}

static void status_out(const struct ntfs_rd_info *info, const char *short_name, FILESTATUS_DOS64 *fs)
{
    base_memset(fs, 0, sizeof(*fs));
    fs->ftCreation   = time_of(info->creation);
    fs->ftLastAccess = time_of(info->last_access);
    fs->ftLastWrite  = time_of(info->last_write);
    fs->cbFile       = info->size;
    fs->cbFileAlloc  = info->allocated;
    fs->ullFileId    = info->mft_record;
    fs->attrFile     = info->attributes & DOS_ATTRS;
    base_strlcpy(fs->szShortName, short_name, sizeof(fs->szShortName));
}

// Listings.

static uint32_t alias_hash(const uint8_t alias[FS_SHORT_NAME])
{
    uint32_t hash = 2166136261u;

    for(int i = 0; i < FS_SHORT_NAME; i++) hash = (hash ^ alias[i]) * 16777619u;

    return hash;
}

/** The entry of an alias, or NULL. */
static dir_entry *by_alias(const listing *l, const uint8_t alias[FS_SHORT_NAME])
{
    if(!l->hash_size) return NULL;

    for(uint32_t at = alias_hash(alias) & (l->hash_size - 1);; at = (at + 1) & (l->hash_size - 1))
    {
        uint32_t index = l->hash[at];

        if(!index) return NULL;

        if(!base_memcmp(l->entries[index - 1].alias, alias, FS_SHORT_NAME)) return &l->entries[index - 1];
    }
}

static bool alias_taken(void *context, const uint8_t name[FS_SHORT_NAME]) { return by_alias(context, name) != NULL; }

static void alias_add(listing *l, uint32_t index)
{
    uint32_t at = alias_hash(l->entries[index].alias) & (l->hash_size - 1);

    while(l->hash[at]) at = (at + 1) & (l->hash_size - 1);

    l->hash[at]               = index + 1;
    l->entries[index].aliased = true;
}

static const char *name_of(const listing *l, const dir_entry *e) { return l->names + e->name; }

/** Gives each name its alias: Windows' short names first, then the 8.3 names, then aliases made for the rest. */
static bool make_aliases(listing *l)
{
    uint32_t size = 16;

    while(size < 2 * l->count) size *= 2;

    if(!(l->hash = dos64k_alloc(size * sizeof(*l->hash)))) return false;

    base_memset(l->hash, 0, size * sizeof(*l->hash));
    l->hash_size = size;

    // The entries' short names from the volume, which their listing put in alias, unless one is given twice.
    for(uint32_t i = 0; i < l->count; i++)
        if(l->entries[i].aliased)
        {
            l->entries[i].aliased = false;

            if(!by_alias(l, l->entries[i].alias)) alias_add(l, i);
        }

    // The long names that are 8.3 names, in upper case.
    for(uint32_t i = 0; i < l->count; i++)
    {
        dir_entry *e = &l->entries[i];

        if(!e->aliased && fs_short_name_parse(name_of(l, e), l->codepage, e->alias) && !by_alias(l, e->alias))
            alias_add(l, i);
    }

    // The rest, as Windows makes them; a name every alias of which is taken keeps none.
    for(uint32_t i = 0; i < l->count; i++)
    {
        dir_entry *e = &l->entries[i];

        if(!e->aliased && fs_alias_make(name_of(l, e), l->codepage, alias_taken, l, e->alias)) alias_add(l, i);
    }

    return true;
}

static bool grow(void **block, uint32_t *capacity, uint32_t used, uint32_t needed, size_t item)
{
    if(used + needed <= *capacity) return true;

    uint32_t wanted = *capacity ? *capacity : 64;

    while(wanted < used + needed) wanted *= 2;

    void *bigger = dos64k_alloc((size_t)wanted * item);

    if(!bigger) return false;

    if(*block)
    {
        base_memcpy(bigger, *block, (size_t)used * item);
        dos64k_free(*block);
    }

    *block    = bigger;
    *capacity = wanted;
    return true;
}

static int add_entry(void *context, const struct ntfs_rd_dirent *entry)
{
    listing *l = context;

    if(entry->name_len > CCHMAXNAME_DOS64 ||
       !grow((void **)&l->entries, &l->capacity, l->count, 1, sizeof(dir_entry)) ||
       !grow((void **)&l->names, &l->names_capacity, l->names_used, (uint32_t)entry->name_len + 1, 1))
    {
        l->failed = true;
        return 1;
    }

    dir_entry *e = &l->entries[l->count++];

    base_memset(e, 0, sizeof(*e));
    e->info     = entry->info;
    e->name     = l->names_used;
    e->name_len = (uint16_t)entry->name_len;
    base_memcpy(l->names + l->names_used, entry->name, entry->name_len);
    l->names[l->names_used + entry->name_len] = '\0';
    l->names_used += (uint32_t)entry->name_len + 1;

    // Windows' short name, when the code page spells it, is kept for make_aliases() to give.
    e->aliased = entry->short_name_len && fs_short_name_parse(entry->short_name, l->codepage, e->alias);
    return 0;
}

static void listing_put(listing *l)
{
    if(!l || --l->refs) return;

    dos64k_free(l->entries);
    dos64k_free(l->names);
    dos64k_free(l->hash);
    dos64k_free(l);
}

static void forget_listings(volume *v)
{
    for(int i = 0; i < LISTINGS; i++)
    {
        listing_put(v->cache[i]);
        v->cache[i] = NULL;
    }
}

/** The listing of an open directory, from the volume's cache or read now, which the caller lets go with listing_put().
 */
static int listing_get(volume *v, struct ntfs_rd_file *dir, listing **out)
{
    struct ntfs_rd_info info;
    int                 error = ntfs_rd_stat(dir, &info);

    if(error) return error_of(error);

    if(!(info.attributes & NTFS_RD_ATTR_DIRECTORY)) return ERROR_PATH_NOT_FOUND;

    for(int i = 0; i < LISTINGS; i++)
        if(v->cache[i] && v->cache[i]->dir == info.mft_record && v->cache[i]->codepage == codepage)
        {
            v->cache[i]->refs++;
            v->cache[i]->used = ++listing_clock;
            *out              = v->cache[i];
            return 0;
        }

    listing *l = dos64k_alloc(sizeof(*l));

    if(!l) return ERROR_NOT_ENOUGH_MEMORY;

    base_memset(l, 0, sizeof(*l));
    l->dir      = info.mft_record;
    l->codepage = codepage;
    l->refs     = 1;
    error       = ntfs_rd_list(dir, add_entry, l);

    if(l->failed)
        error = ERROR_NOT_ENOUGH_MEMORY;
    else if(error)
        error = error_of(error);
    else if(!make_aliases(l))
        error = ERROR_NOT_ENOUGH_MEMORY;

    if(error)
    {
        listing_put(l);
        return error;
    }

    // Kept in place of the one asked for longest ago.
    int slot = 0;

    for(int i = 0; i < LISTINGS; i++)
    {
        if(!v->cache[i])
        {
            slot = i;
            break;
        }

        if(v->cache[i]->used < v->cache[slot]->used) slot = i;
    }

    listing_put(v->cache[slot]);
    v->cache[slot] = l;
    l->refs++;
    l->used = ++listing_clock;
    *out    = l;
    return 0;
}

/** The entry of a file in a listing: of its names, the one @p given names, by its alias or its long name. */
static const dir_entry *entry_of(const listing *l, uint64_t mft_record, const char *given)
{
    const dir_entry *first = NULL;
    uint8_t          alias[FS_SHORT_NAME];
    bool             short_given = fs_short_name_parse(given, l->codepage, alias);

    for(uint32_t i = 0; i < l->count; i++)
    {
        const dir_entry *e = &l->entries[i];

        if(e->info.mft_record != mft_record) continue;

        if((short_given && e->aliased && !base_memcmp(e->alias, alias, FS_SHORT_NAME)) ||
           !base_strcasecmp(name_of(l, e), given))
            return e;

        if(!first) first = e;
    }

    return first;
}

static void alias_text(const listing *l, const dir_entry *e, char *out, size_t size)
{
    if(e && e->aliased)
        fs_short_name_format(e->alias, l->codepage, out, size);
    else if(size)
        out[0] = '\0';
}

// Paths.

/** The part of a canonical name the volume has: "\DIR\FILE" of "C:\DIR\FILE". */
static const char *on_volume(const char *name)
{
    if(name[0] && name[1] == ':') name += 2;

    return *name ? name : "\\";
}

/** The last name of a path, after its last backslash. */
static const char *last_name(const char *path)
{
    const char *last = base_strrchr(path, '\\');

    return last ? last + 1 : path;
}

/** Appends "\name" of @p length bytes to a path; false when it does not fit. */
static bool append(char *path, size_t size, const char *name, size_t length)
{
    size_t used = base_strlen(path);

    if(used == 1 && path[0] == '\\') used = 0;

    if(used + 1 + length >= size) return false;

    path[used] = '\\';
    base_memcpy(path + used + 1, name, length);
    path[used + 1 + length] = '\0';
    return true;
}

/**
 * Opens a path, "\DIR\FILE", whose names may be long names, Windows' short names or the aliases of the listings,
 * writing to @p long_path (LONG_PATH bytes) the path of long names the reader opens, and to @p named, when not NULL,
 * each name as the disk has it, its alias where the path gave its alias. A name not found is ERROR_FILE_NOT_FOUND,
 * wherever it is in the path.
 */
static int walk(volume *v, const char *path, struct ntfs_rd_file **file, char *long_path, char *named,
                size_t named_size)
{
    // What the reader finds by itself needs no listing.
    if(!named && base_strlen(path) < LONG_PATH)
    {
        int error = ntfs_rd_open(v->rd, path, file);

        if(!error)
        {
            base_strlcpy(long_path, path, LONG_PATH);
            return 0;
        }

        if(error != NTFS_RD_ENOENT) return error_of(error);
    }

    struct ntfs_rd_file *at;
    int                  error = error_of(ntfs_rd_open(v->rd, "\\", &at));

    if(error) return error;

    base_strlcpy(long_path, "\\", LONG_PATH);

    if(named) base_strlcpy(named, "\\", named_size);

    for(const char *p = path; *p && !error;)
    {
        while(*p == '\\') p++;

        size_t length = 0;

        while(p[length] && p[length] != '\\') length++;

        if(!length) break;

        char given[CCHMAXNAME_DOS64 + 1];

        if(length >= sizeof(given))
        {
            error = ERROR_FILE_NOT_FOUND;
            break;
        }

        base_memcpy(given, p, length);
        given[length] = '\0';
        p += length;

        size_t               had = base_strlen(long_path);
        struct ntfs_rd_file *child;
        listing             *l = NULL;
        const dir_entry     *e = NULL;
        uint8_t              alias[FS_SHORT_NAME];

        if(!append(long_path, LONG_PATH, given, length))
        {
            error = ERROR_FILE_NOT_FOUND;
            break;
        }

        // The reader finds long names and Windows' short names; the aliases made here are found in the listing.
        int missing = ntfs_rd_open(v->rd, long_path, &child);

        long_path[had] = '\0';

        if(missing && missing != NTFS_RD_ENOENT)
        {
            error = error_of(missing);
            break;
        }

        if(missing || named) error = listing_get(v, at, &l);

        if(!error && !missing && l)
        {
            struct ntfs_rd_info info;

            if(!(error = error_of(ntfs_rd_stat(child, &info)))) e = entry_of(l, info.mft_record, given);
        }
        else if(!error && missing && (!fs_short_name_parse(given, l->codepage, alias) || !(e = by_alias(l, alias))))
            error = ERROR_FILE_NOT_FOUND;

        const char *disk = e ? name_of(l, e) : given;

        if(!error && !append(long_path, LONG_PATH, disk, base_strlen(disk))) error = ERROR_FILE_NOT_FOUND;

        // Each name as the disk has it: its alias where the path gave its alias, else its long name.
        if(!error && named)
        {
            char shown[FS_SHORT_UTF8];
            bool by_short = e && e->aliased && fs_short_name_parse(given, l->codepage, alias) &&
                            !base_memcmp(alias, e->alias, FS_SHORT_NAME) && base_strcasecmp(disk, given);

            if(by_short) alias_text(l, e, shown, sizeof(shown));

            if(!append(named, named_size, by_short ? shown : disk, base_strlen(by_short ? shown : disk)))
                error = ERROR_BUFFER_OVERFLOW;
        }

        if(missing && !error) error = error_of(ntfs_rd_open(v->rd, long_path, &child));

        listing_put(l);

        if(error)
        {
            if(!missing) ntfs_rd_close(child);

            break;
        }

        ntfs_rd_close(at);
        at = child;
    }

    if(error)
    {
        ntfs_rd_close(at);
        return error;
    }

    *file = at;
    return 0;
}

/** The alias of the file at @p long_path, of MFT record @p mft_record, named @p given there: "" for the root. */
static void short_name_of(volume *v, const char *long_path, uint64_t mft_record, const char *given, char *out,
                          size_t size)
{
    out[0] = '\0';

    const char *last = base_strrchr(long_path, '\\');

    if(!last || !last[1]) return;

    char *parent = dos64k_alloc(LONG_PATH);

    if(!parent) return;

    size_t length = (size_t)(last - long_path);

    base_memcpy(parent, long_path, length ? length : 1);
    parent[length ? length : 1] = '\0';

    struct ntfs_rd_file *dir;
    listing             *l;

    if(!ntfs_rd_open(v->rd, parent, &dir))
    {
        if(!listing_get(v, dir, &l))
        {
            alias_text(l, entry_of(l, mft_record, given), out, size);
            listing_put(l);
        }

        ntfs_rd_close(dir);
    }

    dos64k_free(parent);
}

/** Opens a path, giving what describes it and, when @p short_name is not NULL, its alias. */
static int describe(volume *v, const char *name, struct ntfs_rd_info *info, char *short_name, size_t size)
{
    char *long_path = dos64k_alloc(LONG_PATH);

    if(!long_path) return ERROR_NOT_ENOUGH_MEMORY;

    struct ntfs_rd_file *file;
    const char          *path  = on_volume(name);
    int                  error = walk(v, path, &file, long_path, NULL, 0);

    if(!error)
    {
        error = error_of(ntfs_rd_stat(file, info));
        ntfs_rd_close(file);

        if(!error && short_name) short_name_of(v, long_path, info->mft_record, last_name(path), short_name, size);
    }

    dos64k_free(long_path);
    return error;
}

// The entry points.

DOS64_FSD_EXPORT int FS_INIT(char *szParm, const dos64_driver_info *pInfo, void *pMiniFSD, unsigned short usInstance)
{
    (void)pInfo, (void)pMiniFSD, (void)usInstance;

    for(const char *p = szParm; p && *p; p++)
        if(*p != ' ' && *p != '\t')
        {
            dos64k_print("NTFS.IFS: unknown parameter %s", p);
            return ERROR_INVALID_PARAMETER;
        }

    if(!started)
    {
        int error = ntfs_rd_init(&host);

        if(error)
        {
            dos64k_print("NTFS.IFS: the reader did not start (%d)", error);
            return error_of(error);
        }

        started = true;
    }

    return 0;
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
        ntfs_rd_unmount(v->rd);

        for(volume **link = &volumes; *link; link = &(*link)->next)
            if(*link == v)
            {
                *link = v->next;
                break;
            }

        dos64k_free(v);
        base_memset(pvpfsd->vpi_work, 0, sizeof(pvpfsd->vpi_work));
        return 0;
    }

    if(flag != MOUNT_MOUNT) return ERROR_NOT_SUPPORTED;

    static const char oem[8] = {'N', 'T', 'F', 'S', ' ', ' ', ' ', ' '};
    unsigned long     size   = pvpfsi->vpi_bsize;

    if(!started || size < 512 || size > 4096 || (size & (size - 1)) || base_memcmp(pBoot + 3, oem, sizeof(oem)))
        return ERROR_VOLUME_NOT_MOUNTED;

    if(!(v = dos64k_alloc(sizeof(*v)))) return ERROR_NOT_ENOUGH_MEMORY;

    base_memset(v, 0, sizeof(*v));
    codepage       = active_codepage();
    v->hvpb        = hVPB;
    v->sector_size = (uint32_t)size;

    struct ntfs_rd_device device = {device_read, (void *)(uintptr_t)hVPB, (uint32_t)size, pvpfsi->vpi_totsec};
    int                   error  = ntfs_rd_mount(&device, &v->rd);

    if(error)
    {
        dos64k_free(v);
        return error == NTFS_RD_ENOMEM ? ERROR_NOT_ENOUGH_MEMORY
               : error == NTFS_RD_EIO  ? ERROR_GEN_FAILURE
                                       : ERROR_VOLUME_NOT_MOUNTED;
    }

    char *label = dos64k_alloc(LABEL_SIZE);

    if(label)
    {
        ntfs_rd_volume_label(v->rd, label, LABEL_SIZE, &v->serial);

        // Cut where a character starts, as the VPB's text holds 63 bytes.
        size_t length = base_strnlen(label, sizeof(v->label) - 1);

        if(label[length])
            while(length && ((uint8_t)label[length] & 0xC0) == 0x80) length--;

        base_memcpy(v->label, label, length);
        v->label[length] = '\0';
        dos64k_free(label);
    }
    else
        ntfs_rd_volume_label(v->rd, v->label, 1, &v->serial);

    v->next = volumes;
    volumes = v;

    pvpfsi->vpi_vid = (uint32_t)v->serial ? (uint32_t)v->serial : 1;
    base_strlcpy(pvpfsi->vpi_text, v->label, sizeof(pvpfsi->vpi_text));
    base_memcpy(pvpfsd->vpi_work, &v, sizeof(v));
    dos64k_log("NTFS.IFS: volume \"%s\" mounted, serial %04lX-%04lX", v->label,
               (unsigned long)(v->serial >> 16) & 0xFFFF, (unsigned long)v->serial & 0xFFFF);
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

    struct ntfs_rd_volume_info *info = dos64k_alloc(sizeof(*info));

    if(!info) return ERROR_NOT_ENOUGH_MEMORY;

    int error = error_of(ntfs_rd_volume_info(v->rd, info));

    if(!error)
    {
        FSINFO_DOS64 out;

        base_memset(&out, 0, sizeof(out));
        base_strlcpy(out.szFileSystem, "NTFS", sizeof(out.szFileSystem));
        base_strlcpy(out.szLabel, v->label, sizeof(out.szLabel));
        out.ulSerial       = (uint32_t)v->serial;
        out.cbSector       = v->sector_size;
        out.cbCluster      = info->cluster_size;
        out.cClusters      = info->clusters;
        out.cClustersAvail = info->free_clusters;
        base_memcpy(pData, &out, sizeof(out));
    }

    dos64k_free(info);
    return error;
}

DOS64_FSD_EXPORT int FS_CHDIR(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pDir,
                              unsigned short iCurDirEnd)
{
    (void)pcdfsd, (void)iCurDirEnd;

    if(flag == CD_FREE) return 0;

    volume             *v = volume_of(pcdfsi->cdi_hVPB);
    struct ntfs_rd_info info;

    if(!v) return ERROR_INVALID_DRIVE;

    int error = describe(v, flag == CD_VERIFY ? pcdfsi->cdi_curdir : pDir, &info, NULL, 0);

    if(!error && !(info.attributes & NTFS_RD_ATTR_DIRECTORY)) error = ERROR_PATH_NOT_FOUND;

    return error == ERROR_FILE_NOT_FOUND ? ERROR_PATH_NOT_FOUND : error;
}

DOS64_FSD_EXPORT int FS_PATHINFO(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName,
                                 unsigned short iCurDirEnd, unsigned short level, char *pData, unsigned short cbData)
{
    (void)pcdfsd, (void)iCurDirEnd;

    volume *v = volume_of(pcdfsi->cdi_hVPB);

    if(!v) return ERROR_INVALID_DRIVE;

    if(level == FIL_CASEPRESERVED)
    {
        if(flag != PI_RETRIEVE) return ERROR_INVALID_FUNCTION;

        if(cbData < 4) return ERROR_BUFFER_OVERFLOW;

        char *long_path = dos64k_alloc(LONG_PATH);

        if(!long_path) return ERROR_NOT_ENOUGH_MEMORY;

        // The drive's letter, then the path as the disk names it.
        struct ntfs_rd_file *file;
        int                  error = walk(v, on_volume(pName), &file, long_path, pData + 2, (size_t)cbData - 2);

        if(!error)
        {
            ntfs_rd_close(file);
            pData[0] = pName[0];
            pData[1] = ':';
        }

        dos64k_free(long_path);
        return error;
    }

    if(level != FIL_DOS64) return ERROR_NOT_SUPPORTED;

    if(cbData < sizeof(FILESTATUS_DOS64)) return ERROR_BUFFER_OVERFLOW;

    struct ntfs_rd_info info;
    char                short_name[FS_SHORT_UTF8];
    int                 error = describe(v, pName, &info, short_name, sizeof(short_name));

    if(error) return error;

    if(flag == PI_SET) return ERROR_WRITE_PROTECT;

    if(flag != PI_RETRIEVE) return ERROR_INVALID_FUNCTION;

    FILESTATUS_DOS64 fs;

    status_out(&info, short_name, &fs);
    base_memcpy(pData, &fs, sizeof(fs));
    return 0;
}

DOS64_FSD_EXPORT int FS_FILEATTRIBUTE(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName,
                                      unsigned short iCurDirEnd, unsigned short *pAttr)
{
    (void)pcdfsd, (void)iCurDirEnd;

    volume             *v = volume_of(pcdfsi->cdi_hVPB);
    struct ntfs_rd_info info;

    if(!v) return ERROR_INVALID_DRIVE;

    int error = describe(v, pName, &info, NULL, 0);

    if(error) return error;

    if(flag == FA_SET) return ERROR_WRITE_PROTECT;

    if(flag != FA_RETRIEVE) return ERROR_INVALID_FUNCTION;

    *pAttr = (unsigned short)(info.attributes & DOS_ATTRS);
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

/** Whether a name is one the search returns: its attributes allowed, its long name or alias matching. */
static bool wanted(const search *s, const char *name, const char *short_name, uint32_t attributes)
{
    unsigned may  = s->attr & 0x16;
    unsigned must = (unsigned)(s->attr >> 8) & 0x3F;

    attributes &= DOS_ATTRS;

    if((attributes & 0x16) & ~may) return false;

    if((attributes & must) != must) return false;

    if(!(s->attr & FILE_NON83) && !is_dots(name) && short_name[0] && base_strcmp(name, short_name)) return false;

    return !FSH_WILDMATCH((char *)s->pattern, (char *)name) ||
           (short_name[0] && !FSH_WILDMATCH((char *)s->pattern, (char *)short_name));
}

/** Writes one record; false when it does not fit. */
static bool record_out(const char *name, const char *short_name, const struct ntfs_rd_info *info,
                       unsigned long long position, char **at, unsigned short *left, unsigned short flags)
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

    status_out(info, short_name, &record->fs);
    record->cbName = (unsigned short)length;
    base_memcpy(record->szName, name, length);
    record->szName[length] = '\0';
    *at += FINDBUF_DOS64_SIZE(length);
    *left = (unsigned short)(*left - needed);
    return true;
}

/** Fills @p pData with up to @p *pcMatch matching records, one when it is 0. */
static int find_some(search *s, char *pData, unsigned short cbData, unsigned short *pcMatch, unsigned short level,
                     unsigned short flags)
{
    if(level != FIL_DOS64) return ERROR_NOT_SUPPORTED;

    unsigned short wanted_count = *pcMatch ? *pcMatch : 1, found = 0, left = cbData;
    char          *at = pData;

    while(found < wanted_count)
    {
        const char                *name;
        char                       short_name[FS_SHORT_UTF8] = "";
        const struct ntfs_rd_info *info;
        unsigned long long         position;
        int                        stage = s->stage;
        uint32_t                   next  = s->next;

        if(stage == DOTS_SELF || stage == DOTS_PARENT)
        {
            bool self = stage == DOTS_SELF;

            name     = self ? "." : "..";
            info     = self ? &s->self : &s->parent;
            position = self ? POSITION_SELF : POSITION_PARENT;
            stage++;
        }
        else if(next < s->l->count)
        {
            const dir_entry *e = &s->l->entries[next++];

            name     = name_of(s->l, e);
            info     = &e->info;
            position = next;
            alias_text(s->l, e, short_name, sizeof(short_name));
        }
        else
            break;

        if(wanted(s, name, short_name, info->attributes))
        {
            // A record that does not fit is given first by the next call.
            if(!record_out(name, short_name, info, position, &at, &left, flags))
            {
                if(!found) return ERROR_BUFFER_OVERFLOW;

                break;
            }

            found++;
        }

        s->stage = stage;
        s->next  = next;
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

    const char *path    = on_volume(pName);
    const char *pattern = last_name(path);
    search     *s       = dos64k_alloc(sizeof(*s));
    char       *dir     = dos64k_alloc(2 * LONG_PATH);

    if(!s || !dir)
    {
        dos64k_free(s);
        dos64k_free(dir);
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    base_memset(s, 0, sizeof(*s));
    s->v    = v;
    s->attr = attr;

    // The directory: the path without its last name, the pattern.
    char                *long_path = dir + LONG_PATH;
    size_t               length    = (size_t)(pattern - path);
    struct ntfs_rd_file *file;
    int                  error = ERROR_PATH_NOT_FOUND;

    if(length && length < LONG_PATH && base_strlen(pattern) < sizeof(s->pattern))
    {
        base_memcpy(dir, path, length > 1 ? length - 1 : 1);
        dir[length > 1 ? length - 1 : 1] = '\0';
        base_strlcpy(s->pattern, pattern[0] ? pattern : "*", sizeof(s->pattern));
        s->root = length == 1;
        error   = walk(v, dir, &file, long_path, NULL, 0);
    }

    if(!error)
    {
        error = listing_get(v, file, &s->l);

        if(!error) error = error_of(ntfs_rd_stat(file, &s->self));

        ntfs_rd_close(file);
    }

    // ".." shows its parent, or, for a directory of the root, which has no entry, the directory itself.
    s->parent = s->self;

    if(!error && !s->root)
    {
        const char *last = base_strrchr(long_path, '\\');

        if(last && last != long_path)
        {
            long_path[last - long_path] = '\0';

            if(!ntfs_rd_open(v->rd, long_path, &file))
            {
                ntfs_rd_stat(file, &s->parent);
                ntfs_rd_close(file);
            }
        }
    }

    dos64k_free(dir);

    if(error)
    {
        listing_put(s->l);
        dos64k_free(s);
        return error == ERROR_FILE_NOT_FOUND ? ERROR_PATH_NOT_FOUND : error;
    }

    s->stage         = s->root ? DOTS_ENTRIES : DOTS_SELF;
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

    // The listing does not change, so a position is the entry's index and one: the search goes on after it.
    if(position == POSITION_SELF)
        s->stage = DOTS_PARENT;
    else
    {
        s->stage = DOTS_ENTRIES;
        s->next  = position == POSITION_PARENT ? 0 : (uint32_t)(position > s->l->count ? s->l->count : position);
    }

    return find_some(s, pData, cbData, pcMatch, level, flags);
}

DOS64_FSD_EXPORT int FS_FINDCLOSE(struct fsfsi *pfsfsi, struct fsfsd *pfsfsd)
{
    (void)pfsfsi;

    search *s = search_of(pfsfsd);

    if(!s) return 0;

    listing_put(s->l);
    dos64k_free(s);
    base_memset(pfsfsd->fsd_work, 0, sizeof(pfsfsd->fsd_work));
    return 0;
}

// Files.

static open_file *open_of(struct sffsd *psffsd)
{
    open_file *o;

    base_memcpy(&o, psffsd->sfd_work, sizeof(o));
    return o;
}

DOS64_FSD_EXPORT int FS_OPENCREATE(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd,
                                   struct sffsi *psffsi, struct sffsd *psffsd, unsigned long ulOpenMode,
                                   unsigned short usOpenFlag, unsigned short *pusAction, unsigned short usAttr,
                                   char *pcEABuf, unsigned short *pfgenflag)
{
    (void)pcdfsd, (void)iCurDirEnd, (void)usAttr, (void)pcEABuf;

    volume *v = volume_of(pcdfsi->cdi_hVPB);

    if(pfgenflag) *pfgenflag = 0;

    base_memset(psffsd->sfd_work, 0, sizeof(psffsd->sfd_work));

    if(!v) return ERROR_INVALID_DRIVE;

    open_file *o = dos64k_alloc(sizeof(*o));
    char      *p = dos64k_alloc(2 * LONG_PATH);

    if(!o || !p)
    {
        dos64k_free(o);
        dos64k_free(p);
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    struct ntfs_rd_info info;
    unsigned long       access  = ulOpenMode & DOS64_OPEN_ACCESS;
    bool                writing = access == DOS64_OPEN_WRITE || access == DOS64_OPEN_READ_WRITE;
    int                 error   = walk(v, on_volume(pName), &o->file, p, NULL, 0);

    if(!error)
    {
        error = error_of(ntfs_rd_stat(o->file, &info));

        if(!error && (info.attributes & NTFS_RD_ATTR_DIRECTORY))
            error = ERROR_ACCESS_DENIED;
        else if(!error && (usOpenFlag & 0x0F) == OPEN_ACTION_FAIL_IF_EXISTS)
            error = ERROR_FILE_EXISTS;
        else if(!error && (writing || (usOpenFlag & 0x0F) == OPEN_ACTION_REPLACE_IF_EXISTS))
            error = ERROR_WRITE_PROTECT;

        if(error) ntfs_rd_close(o->file);
    }
    else if(error == ERROR_FILE_NOT_FOUND && (usOpenFlag & 0xF0) == OPEN_ACTION_CREATE_IF_NEW)
    {
        // A file is made in a directory that is there, which the volume refuses.
        const char          *path = on_volume(pName);
        size_t               cut  = (size_t)(last_name(path) - path);
        struct ntfs_rd_file *dir;

        base_memcpy(p, path, cut > 1 ? cut - 1 : 1);
        p[cut > 1 ? cut - 1 : 1] = '\0';
        error                    = ERROR_PATH_NOT_FOUND;

        if(cut && cut < LONG_PATH && !walk(v, p, &dir, p + LONG_PATH, NULL, 0))
        {
            struct ntfs_rd_info d;

            if(!ntfs_rd_stat(dir, &d) && (d.attributes & NTFS_RD_ATTR_DIRECTORY)) error = ERROR_WRITE_PROTECT;

            ntfs_rd_close(dir);
        }
    }

    if(error)
    {
        dos64k_free(o);
        dos64k_free(p);
        return error;
    }

    o->v                  = v;
    o->path               = p;
    psffsi->sfi_sizel     = (long long)info.size;
    psffsi->sfi_positionl = 0;
    psffsi->sfi_ctime     = time_of(info.creation);
    psffsi->sfi_atime     = time_of(info.last_access);
    psffsi->sfi_mtime     = time_of(info.last_write);
    psffsi->sfi_DOSattr   = (unsigned char)(info.attributes & DOS_ATTRS);
    psffsi->sfi_fileid    = info.mft_record;
    psffsi->sfi_type      = STYPE_FILE;
    base_memcpy(psffsd->sfd_work, &o, sizeof(o));

    if(pusAction) *pusAction = FILE_EXISTED;

    return 0;
}

DOS64_FSD_EXPORT int FS_READ(struct sffsi *psffsi, struct sffsd *psffsd, char *pData, unsigned long *pLen,
                             unsigned short IOflag)
{
    (void)IOflag;

    open_file *o = open_of(psffsd);

    if(!o)
    {
        *pLen = 0;
        return ERROR_INVALID_HANDLE;
    }

    size_t done  = 0;
    int    error = ntfs_rd_read(o->file, (uint64_t)psffsi->sfi_positionl, pData, *pLen, &done);

    psffsi->sfi_positionl += (long long)done;
    *pLen = (unsigned long)done;
    return error_of(error);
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
    (void)psffsi, (void)IOflag;

    open_file *o = open_of(psffsd);

    if(!o) return ERROR_INVALID_HANDLE;

    if(flag == FI_SET) return ERROR_WRITE_PROTECT;

    if(flag != FI_RETRIEVE) return ERROR_INVALID_FUNCTION;

    if(level != FIL_DOS64) return ERROR_NOT_SUPPORTED;

    if(cbData < sizeof(FILESTATUS_DOS64)) return ERROR_BUFFER_OVERFLOW;

    struct ntfs_rd_info info;
    char                short_name[FS_SHORT_UTF8];
    int                 error = error_of(ntfs_rd_stat(o->file, &info));

    if(error) return error;

    short_name_of(o->v, o->path, info.mft_record, last_name(o->path), short_name, sizeof(short_name));

    FILESTATUS_DOS64 fs;

    status_out(&info, short_name, &fs);
    base_memcpy(pData, &fs, sizeof(fs));
    return 0;
}

DOS64_FSD_EXPORT int FS_CLOSE(unsigned short type, unsigned short IOflag, struct sffsi *psffsi, struct sffsd *psffsd)
{
    (void)IOflag, (void)psffsi;

    open_file *o = open_of(psffsd);

    if(type != FS_CL_FORSYS || !o) return 0;

    ntfs_rd_close(o->file);
    dos64k_free(o->path);
    dos64k_free(o);
    base_memset(psffsd->sfd_work, 0, sizeof(psffsd->sfd_work));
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
        {
            unsigned short number;

            if(lenParm < sizeof(number)) return ERROR_INVALID_PARAMETER;

            base_memcpy(&number, pParm, sizeof(number));
            codepage = nls_codepage_find(number);

            if(!codepage) codepage = nls_codepage_find(437);

            // The aliases are made again, in the new code page, as directories are listed again.
            for(volume *v = volumes; v; v = v->next) forget_listings(v);

            return 0;
        }
        case FSCTL_FUNC_RECODE:
        {
            unsigned short number;

            if(iArgType != FSCTL_ARG_CURNAME || lenParm < sizeof(number) || !pData || !lenData)
                return ERROR_INVALID_PARAMETER;

            base_memcpy(&number, pParm, sizeof(number));

            volume *v = volume_of(pArgDat->cd.pcdfsi->cdi_hVPB);

            if(!v) return ERROR_INVALID_DRIVE;

            // The path is walked with the aliases of the code page it was written in, and named again by its long
            // names, which no code page changes.
            const nls_codepage *now  = codepage;
            const nls_codepage *from = nls_codepage_find(number);
            char               *out  = dos64k_alloc(LONG_PATH);

            if(!out) return ERROR_NOT_ENOUGH_MEMORY;

            struct ntfs_rd_file *file;

            codepage  = from ? from : nls_codepage_find(437);
            int error = walk(v, on_volume(pData), &file, out, NULL, 0);

            codepage = now;

            if(!error)
            {
                ntfs_rd_close(file);

                if(base_strlen(out) >= lenData)
                    error = ERROR_BUFFER_OVERFLOW;
                else
                {
                    base_strlcpy(pData, out, lenData);

                    if(plenDataIO) *plenDataIO = (unsigned long)base_strlen(out) + 1;
                }
            }

            dos64k_free(out);
            return error;
        }
        default:
            return ERROR_NOT_SUPPORTED;
    }
}

DOS64_FSD_EXPORT int FS_IOCTL(struct sffsi *psffsi, struct sffsd *psffsd, unsigned short cat, unsigned short func,
                              char *pParm, unsigned long lenMaxParm, unsigned long *plenInOutParm, char *pData,
                              unsigned long lenMaxData, unsigned long *plenInOutData)
{
    (void)psffsi, (void)psffsd, (void)cat, (void)func, (void)pParm, (void)lenMaxParm, (void)plenInOutParm, (void)pData,
        (void)lenMaxData, (void)plenInOutData;

    return ERROR_NOT_SUPPORTED;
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

DOS64_FSD_EXPORT int FS_VERIFYUNCNAME(unsigned short flag, char *pName)
{
    (void)flag, (void)pName;

    return ERROR_NOT_SUPPORTED;
}