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
 * @file btrfsfs.c
 * @brief btrfs as one of lib/fs's file systems, read only, on DOS64's btrfs reader.
 *
 * An entry is found again by its id, its tree and inode: the tree's logical address is kept in a table of the volume,
 * and the id holds its index above the inode's 48 bits. An entry's parent is its directory's id and its position its
 * DIR_INDEX number in that directory, which the adapter makes the file's id of.
 *
 * A directory's entries are read whole when it is first opened, each symbolic link resolved, and given their aliases
 * as Windows gives them: first the names that are 8.3 names already, then the others, in the order they were made in,
 * so that a directory's aliases stay the same. The last few directories are kept, with the code page their aliases
 * were made in; one a search still lists is not dropped.
 */

#include <base/string.h>
#include <fs/names.h>
#include <fs/path.h>

#include "btrfsfs.h"

#define TOP_LEVEL   5    ///< The top level subvolume's ID.
#define ROOT_DIR    256  ///< The inode of a subvolume's root directory.
#define INODE_BITS  48   ///< An id's bits that hold the inode; the tree's index is above them.
#define INODE_MASK  ((1ull << INODE_BITS) - 1)
#define KEPT        8  ///< The directories kept.
#define NO_POSITION 0  ///< The root's position: DIR_INDEX numbers start at 2.

/** An entry of a directory, as it is kept. */
typedef struct
{
    uint64_t   id;
    uint64_t   position;
    uint64_t   size;
    uint32_t   name;  ///< Where its name starts in the directory's names.
    uint8_t    attributes;
    bool       aliased;
    uint8_t    alias[FS_SHORT_NAME];
    btrfs_time created;
    btrfs_time modified;
    btrfs_time accessed;
} kept_entry;

/** A directory's entries. */
typedef struct
{
    uint64_t            id;  ///< 0 when the slot is free.
    uint64_t            used;
    unsigned            users;  ///< Listings reading it, which keep it.
    const nls_codepage *codepage;
    kept_entry         *entries;
    uint32_t            count;
    char               *names;
} kept_directory;

typedef struct
{
    fs_volume     base;
    btrfs_volume *volume;  ///< NULL while a mount put off has not been made.
    btrfs_info    info;
    int64_t (*local_time)(int64_t utc);
    btrfs_device  *devices;  ///< The devices, its own first, kept for a mount put off.
    unsigned       device_count;
    uint64_t       subvolume;  ///< What is shown, as btrfsfs_options says.
    char           subvolume_path[256];
    uint64_t      *trees;  ///< The trees' logical addresses, by index.
    uint32_t       tree_count;
    uint32_t       tree_capacity;
    uint64_t       root;  ///< The root directory's id.
    btrfs_time     root_times[3];
    uint64_t       clock;
    kept_directory kept[KEPT];
} btrfsfs_volume;

struct fs_dir
{
    btrfsfs_volume *volume;
    kept_directory *directory;
    bool            own;  ///< Not one of the volume's kept ones: freed with the listing.
    uint32_t        next;
};

struct fs_file
{
    btrfsfs_volume *volume;
    btrfs_node      node;
};

static void *allocate(btrfsfs_volume *v, size_t size) { return v->base.device.allocate(size); }

static void release(btrfsfs_volume *v, void *pointer)
{
    if(pointer) v->base.device.free(pointer);
}

static fs_status status_of(btrfs_status status)
{
    switch(status)
    {
        case BTRFS_OK:
            return FS_OK;
        case BTRFS_END:
            return FS_END;
        case BTRFS_NOT_BTRFS:
            return FS_NOT_FS;
        case BTRFS_NOT_FOUND:
            return FS_NOT_FOUND;
        case BTRFS_NOT_DIRECTORY:
            return FS_NOT_DIRECTORY;
        case BTRFS_NOT_FILE:
            return FS_IS_DIRECTORY;
        case BTRFS_IO_ERROR:
            return FS_IO_ERROR;
        case BTRFS_NO_MEMORY:
            return FS_NO_MEMORY;
        case BTRFS_UNSUPPORTED:
            return FS_UNSUPPORTED;
        default:
            return FS_CORRUPT;
    }
}

/** The id of inode @p inode of tree @p tree, the tree added to the volume's table if it is new; 0 when none fits. */
static uint64_t id_of(btrfsfs_volume *v, uint64_t tree, uint64_t inode)
{
    uint32_t index = 0;

    while(index < v->tree_count && v->trees[index] != tree) index++;

    if(index == v->tree_count)
    {
        if(v->tree_count == v->tree_capacity)
        {
            uint32_t  capacity = v->tree_capacity ? v->tree_capacity * 2 : 16;
            uint64_t *trees    = capacity < (1u << (64 - INODE_BITS)) ? allocate(v, capacity * sizeof(*trees)) : NULL;

            if(!trees) return 0;

            if(v->trees) base_memcpy(trees, v->trees, v->tree_count * sizeof(*trees));

            release(v, v->trees);
            v->trees         = trees;
            v->tree_capacity = capacity;
        }

        v->trees[v->tree_count++] = tree;
    }

    return inode > INODE_MASK ? 0 : (uint64_t)index << INODE_BITS | inode;
}

/** The node of a directory or file by its id; its type and size the caller's. */
static btrfs_node node_of(const btrfsfs_volume *v, uint64_t id, btrfs_type type, uint64_t size)
{
    btrfs_node node;

    base_memset(&node, 0, sizeof(node));
    node.tree  = v->trees[id >> INODE_BITS];
    node.inode = id & INODE_MASK;
    node.type  = type;
    node.size  = size;
    return node;
}

/** A btrfs time as DOS shows it: in local time, to the hundredth of a second; zero for none. */
static fs_time time_of(const btrfsfs_volume *v, btrfs_time t)
{
    fs_time out;

    base_memset(&out, 0, sizeof(out));

    if(!t.seconds && !t.nanoseconds) return out;

    int64_t seconds = v->local_time ? v->local_time(t.seconds) : t.seconds;
    int64_t days = seconds / 86400, rest = seconds % 86400;

    if(rest < 0)
    {
        rest += 86400;
        days--;
    }

    // The civil date of a count of days since 1970-01-01, by eras of 400 years.
    int64_t  z   = days + 719468;
    int64_t  era = (z >= 0 ? z : z - 146096) / 146097;
    uint64_t doe = (uint64_t)(z - era * 146097);
    uint64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int64_t  y   = (int64_t)yoe + era * 400;
    uint64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    uint64_t mp  = (5 * doy + 2) / 153;
    uint64_t d   = doy - (153 * mp + 2) / 5 + 1;
    uint64_t m   = mp < 10 ? mp + 3 : mp - 9;

    if(m <= 2) y++;

    // Years DOS64's times cannot hold are no time.
    if(y < 1 || y > 65535) return out;

    out.year       = (uint16_t)y;
    out.month      = (uint8_t)m;
    out.day        = (uint8_t)d;
    out.hour       = (uint8_t)(rest / 3600);
    out.minute     = (uint8_t)(rest / 60 % 60);
    out.second     = (uint8_t)(rest % 60);
    out.hundredths = (uint8_t)(t.nanoseconds / 10000000u % 100);
    return out;
}

// The short names taken in a directory as its aliases are made: a table of the names' hashes, open addressing.

typedef struct
{
    const kept_entry **slots;
    uint32_t           size;  ///< A power of two, twice the entries at least.
} taken_names;

static uint32_t hash_short(const uint8_t name[FS_SHORT_NAME])
{
    uint32_t hash = 2166136261u;

    for(int i = 0; i < FS_SHORT_NAME; i++) hash = (hash ^ name[i]) * 16777619u;

    return hash;
}

/** A free name of the candidate in @p name: the slot it would take, or NULL when an entry has it. */
static const kept_entry **find_slot(const taken_names *t, const uint8_t name[FS_SHORT_NAME])
{
    for(uint32_t i = hash_short(name) & (t->size - 1);; i = (i + 1) & (t->size - 1))
    {
        if(!t->slots[i]) return &t->slots[i];

        if(!base_memcmp(t->slots[i]->alias, name, FS_SHORT_NAME)) return NULL;
    }
}

static bool name_taken(void *context, const uint8_t name[FS_SHORT_NAME]) { return !find_slot(context, name); }

/** Gives the entries without a short name of their own an alias each, as programs that know only 8.3 names need. */
static fs_status make_aliases(btrfsfs_volume *v, kept_directory *d)
{
    const nls_codepage *codepage = v->base.device.codepage;
    taken_names         taken    = {NULL, 16};

    while(taken.size < 2 * d->count + 2) taken.size *= 2;

    if(!(taken.slots = allocate(v, taken.size * sizeof(*taken.slots)))) return FS_NO_MEMORY;

    base_memset(taken.slots, 0, taken.size * sizeof(*taken.slots));

    // The names that are 8.3 names already come first: an alias must not take them.
    for(uint32_t i = 0; i < d->count; i++)
    {
        kept_entry        *e    = &d->entries[i];
        const char        *name = d->names + e->name;
        const kept_entry **slot;

        e->aliased = false;

        if(fs_name_needs_long(name, codepage) || !fs_short_name_parse(name, codepage, e->alias)) continue;

        if((slot = find_slot(&taken, e->alias)))
        {
            *slot      = e;
            e->aliased = true;
        }
    }

    for(uint32_t i = 0; i < d->count; i++)
    {
        kept_entry        *e    = &d->entries[i];
        const char        *name = d->names + e->name;
        const kept_entry **slot;

        if(e->aliased) continue;

        // A name that is 8.3 but for its case is its own alias, in upper case, when no other entry has it.
        bool own = fs_short_name_parse(name, codepage, e->alias) && find_slot(&taken, e->alias);

        if(!own && !fs_alias_make(name, codepage, name_taken, &taken, e->alias)) continue;

        if((slot = find_slot(&taken, e->alias)))
        {
            *slot      = e;
            e->aliased = true;
        }
    }

    release(v, taken.slots);
    d->codepage = codepage;
    return FS_OK;
}

static void drop(btrfsfs_volume *v, kept_directory *d)
{
    release(v, d->entries);
    release(v, d->names);
    base_memset(d, 0, sizeof(*d));
}

/** Reads directory @p id whole into @p d, its symbolic links resolved and its aliases made. */
static fs_status read_directory(btrfsfs_volume *v, uint64_t id, kept_directory *d)
{
    btrfs_node   directory = node_of(v, id, BTRFS_TYPE_DIRECTORY, 0);
    btrfs_entry *entry     = allocate(v, sizeof(*entry));
    uint32_t     capacity = 0, names_capacity = 0, names_used = 0;
    uint64_t     cursor = 0;
    btrfs_status status;

    base_memset(d, 0, sizeof(*d));
    d->id = id;

    if(!entry) return FS_NO_MEMORY;

    while((status = btrfs_list(v->volume, &directory, &cursor, entry)) == BTRFS_OK)
    {
        btrfs_node node = entry->node;

        // A symbolic link is what it names, a file or a directory, found from where the link is; a link that names
        // nothing, a device, a FIFO and a socket are not shown, as DOS cannot use them.
        if(node.type == BTRFS_TYPE_SYMLINK && btrfs_lookup_from(v->volume, &directory, entry->name, &node) != BTRFS_OK)
            continue;

        if(node.type != BTRFS_TYPE_FILE && node.type != BTRFS_TYPE_DIRECTORY) continue;

        if(d->count == capacity)
        {
            uint32_t    more    = capacity ? capacity * 2 : 32;
            kept_entry *entries = allocate(v, more * sizeof(*entries));

            if(!entries)
            {
                status = BTRFS_NO_MEMORY;
                break;
            }

            if(d->entries) base_memcpy(entries, d->entries, d->count * sizeof(*entries));

            release(v, d->entries);
            d->entries = entries;
            capacity   = more;
        }

        if(names_used + entry->length + 1u > names_capacity)
        {
            uint32_t more  = names_capacity ? names_capacity * 2 : 4096;
            char    *names = allocate(v, more);

            if(!names)
            {
                status = BTRFS_NO_MEMORY;
                break;
            }

            if(d->names) base_memcpy(names, d->names, names_used);

            release(v, d->names);
            d->names       = names;
            names_capacity = more;
        }

        kept_entry *e = &d->entries[d->count];

        base_memset(e, 0, sizeof(*e));

        if(!(e->id = id_of(v, node.tree, node.inode)))
        {
            status = BTRFS_NO_MEMORY;
            break;
        }

        e->position   = cursor - 1;
        e->size       = node.type == BTRFS_TYPE_FILE ? node.size : 0;
        e->name       = names_used;
        e->attributes = (uint8_t)((node.attributes & (BTRFS_ATTR_READ_ONLY | BTRFS_ATTR_DIRECTORY)) |
                                  (entry->name[0] == '.' ? BTRFS_ATTR_HIDDEN : 0));
        e->created    = node.created.seconds || node.created.nanoseconds ? node.created : node.modified;
        e->modified   = node.modified;
        e->accessed   = node.accessed;
        base_memcpy(d->names + names_used, entry->name, entry->length + 1u);
        names_used += entry->length + 1u;
        d->count++;
    }

    release(v, entry);

    fs_status result = status == BTRFS_END ? make_aliases(v, d) : status_of(status);

    if(result != FS_OK) drop(v, d);

    return result;
}

/** The entries of directory @p id: kept, or read and kept in place of the one used longest ago that no one lists. */
static fs_status directory_of(btrfsfs_volume *v, uint64_t id, kept_directory **out, bool *own)
{
    kept_directory *oldest = NULL;

    *own = false;

    for(int i = 0; i < KEPT; i++)
    {
        kept_directory *d = &v->kept[i];

        if(d->id == id)
        {
            // Aliases made in another code page are made again: the bytes of short names read as other characters.
            if(d->codepage != v->base.device.codepage)
            {
                fs_status status = make_aliases(v, d);

                if(status != FS_OK) return status;
            }

            d->used = ++v->clock;
            *out    = d;
            return FS_OK;
        }

        if(!d->users && (!oldest || !d->id || (oldest->id && d->used < oldest->used))) oldest = d;
    }

    // Every kept directory is being listed: this one is read for this listing alone.
    if(!oldest)
    {
        kept_directory *d = allocate(v, sizeof(*d));

        if(!d) return FS_NO_MEMORY;

        fs_status status = read_directory(v, id, d);

        if(status != FS_OK)
        {
            release(v, d);
            return status;
        }

        *out = d;
        *own = true;
        return FS_OK;
    }

    drop(v, oldest);

    fs_status status = read_directory(v, id, oldest);

    if(status != FS_OK) return status;

    oldest->used = ++v->clock;
    *out         = oldest;
    return FS_OK;
}

static void entry_of(const btrfsfs_volume *v, const kept_directory *d, const kept_entry *e, fs_entry *entry)
{
    base_memset(entry, 0, sizeof(*entry));
    base_strlcpy(entry->name, d->names + e->name, sizeof(entry->name));

    if(e->aliased) fs_short_name_format(e->alias, d->codepage, entry->short_name, sizeof(entry->short_name));

    entry->attributes = e->attributes;
    entry->size       = e->size;
    entry->created    = time_of(v, e->created);
    entry->modified   = time_of(v, e->modified);
    entry->accessed   = time_of(v, e->accessed);
    entry->id         = e->id;
    entry->parent     = d->id;
    entry->position   = e->position;
}

static fs_status mount_now(btrfsfs_volume *v);

/** The volume's mount, made now if it was put off: FS_IO_ERROR while its devices cannot all be read. */
static fs_status mounted(btrfsfs_volume *v)
{
    if(v->volume) return FS_OK;

    fs_status status = mount_now(v);

    return status == FS_OK ? FS_OK : FS_IO_ERROR;
}

static fs_status bfs_root(fs_volume *volume, fs_entry *entry)
{
    btrfsfs_volume *v      = (btrfsfs_volume *)volume;
    fs_status       status = mounted(v);

    if(status != FS_OK) return status;

    base_memset(entry, 0, sizeof(*entry));
    entry->attributes = FS_ATTR_DIRECTORY;
    entry->id         = v->root;
    entry->position   = NO_POSITION;
    entry->created    = time_of(v, v->root_times[0]);
    entry->modified   = time_of(v, v->root_times[1]);
    entry->accessed   = time_of(v, v->root_times[2]);
    return FS_OK;
}

static fs_status bfs_dir_open(fs_volume *volume, const fs_entry *directory, fs_dir **dir)
{
    btrfsfs_volume *v = (btrfsfs_volume *)volume;

    if(!(directory->attributes & FS_ATTR_DIRECTORY)) return FS_NOT_DIRECTORY;

    if(!v->volume || (directory->id >> INODE_BITS) >= v->tree_count) return FS_NOT_FOUND;

    fs_dir *d = allocate(v, sizeof(*d));

    if(!d) return FS_NO_MEMORY;

    base_memset(d, 0, sizeof(*d));
    d->volume = v;

    fs_status status = directory_of(v, directory->id, &d->directory, &d->own);

    if(status != FS_OK)
    {
        release(v, d);
        return status;
    }

    if(!d->own) d->directory->users++;

    *dir = d;
    return FS_OK;
}

static fs_status bfs_dir_read(fs_dir *dir, fs_entry *entry)
{
    if(dir->next >= dir->directory->count) return FS_END;

    entry_of(dir->volume, dir->directory, &dir->directory->entries[dir->next++], entry);
    return FS_OK;
}

static void bfs_dir_close(fs_dir *dir)
{
    btrfsfs_volume *v = dir->volume;

    if(dir->own)
    {
        drop(v, dir->directory);
        release(v, dir->directory);
    }
    else
        dir->directory->users--;

    release(v, dir);
}

static fs_status bfs_file_open(fs_volume *volume, const fs_entry *entry, fs_file **file)
{
    btrfsfs_volume *v = (btrfsfs_volume *)volume;

    if(entry->attributes & FS_ATTR_DIRECTORY) return FS_IS_DIRECTORY;

    if(!v->volume || (entry->id >> INODE_BITS) >= v->tree_count) return FS_NOT_FOUND;

    fs_file *f = allocate(v, sizeof(*f));

    if(!f) return FS_NO_MEMORY;

    f->volume = v;
    f->node   = node_of(v, entry->id, BTRFS_TYPE_FILE, entry->size);
    *file     = f;
    return FS_OK;
}

static fs_status bfs_file_read(fs_file *file, uint64_t offset, void *buffer, size_t length, size_t *done)
{ return status_of(btrfs_read(file->volume->volume, &file->node, offset, buffer, length, done)); }

static void bfs_file_close(fs_file *file) { release(file->volume, file); }

static fs_status bfs_info(fs_volume *volume, fs_volume_info *info)
{
    btrfsfs_volume *v = (btrfsfs_volume *)volume;

    // A mount put off is tried again: the free space is known only once it is made.
    mounted(v);

    uint32_t unit = v->info.sector_size ? v->info.sector_size : 4096;

    base_memset(info, 0, sizeof(*info));
    base_strlcpy(info->type, "btrfs", sizeof(info->type));
    base_strlcpy(info->label, v->info.label, sizeof(info->label));

    // The serial number: the volume's UUID folded into 32 bits.
    for(int i = 0; i < 16; i += 4)
        info->serial ^= (uint32_t)v->info.uuid[i] << 24 | (uint32_t)v->info.uuid[i + 1] << 16 |
                        (uint32_t)v->info.uuid[i + 2] << 8 | v->info.uuid[i + 3];

    info->cluster_size = unit;
    info->clusters     = v->info.total_bytes / unit;
    info->free_clusters =
        v->info.total_bytes > v->info.used_bytes ? (v->info.total_bytes - v->info.used_bytes) / unit : 0;
    return FS_OK;
}

static void forget_trees(btrfsfs_volume *v)
{
    for(int i = 0; i < KEPT; i++) drop(v, &v->kept[i]);

    v->tree_count = 0;
}

static void bfs_unmount(fs_volume *volume)
{
    btrfsfs_volume *v = (btrfsfs_volume *)volume;

    forget_trees(v);
    btrfs_unmount(v->volume);
    release(v, v->trees);
    release(v, v->devices);
    release(v, v);
}

static fs_status bfs_mount(const fs_device *device, fs_volume **volume) { return btrfsfs_mount(device, NULL, volume); }

const fs_driver btrfsfs_driver = {
    .name       = "BTRFS",
    .mount      = bfs_mount,
    .unmount    = bfs_unmount,
    .info       = bfs_info,
    .root       = bfs_root,
    .dir_open   = bfs_dir_open,
    .dir_read   = bfs_dir_read,
    .dir_close  = bfs_dir_close,
    .file_open  = bfs_file_open,
    .file_read  = bfs_file_read,
    .file_close = bfs_file_close,
};

/** The device a volume is mounted from, as the reader reads it. */
static int device_read(void *context, uint64_t sector, uint32_t count, void *buffer)
{
    const fs_device *device = context;

    return device->read(device->context, sector, count, buffer) ? 0 : 1;
}

/** Mounts @p subvolume on the volume's devices. */
static fs_status mount_subvolume(btrfsfs_volume *v, uint64_t subvolume)
{
    btrfs_options options = {subvolume};
    btrfs_node    root;
    btrfs_status  status = btrfs_mount(v->devices, v->device_count, &options, &v->volume);

    if(status == BTRFS_OK) status = btrfs_lookup(v->volume, "", &root);

    if(status != BTRFS_OK) return status_of(status);

    btrfs_get_info(v->volume, &v->info);

    if(!(v->root = id_of(v, root.tree, root.inode))) return FS_NO_MEMORY;

    v->root_times[0] = root.created.seconds || root.created.nanoseconds ? root.created : root.modified;
    v->root_times[1] = root.modified;
    v->root_times[2] = root.accessed;
    return FS_OK;
}

/** The ID of the subvolume @p path names from the top level, which @p v shows. */
static fs_status find_subvolume(btrfsfs_volume *v, const char *path, uint64_t *id)
{
    char     walked[FS_PATH_MAX];
    size_t   used = 0;
    fs_entry entry;

    // fs_walk()'s form: "\" and the names separated by backslashes.
    walked[used++] = '\\';

    for(const char *p = path; *p && used + 1 < sizeof(walked); p++)
        if(*p != '/' && *p != '\\')
            walked[used++] = *p;
        else if(walked[used - 1] != '\\')
            walked[used++] = '\\';

    while(used > 1 && walked[used - 1] == '\\') used--;

    walked[used] = '\0';

    if(used == 1)
    {
        *id = TOP_LEVEL;
        return FS_OK;
    }

    fs_status status = fs_walk(&v->base, walked, &entry);

    if(status != FS_OK) return status;

    if(!(entry.attributes & FS_ATTR_DIRECTORY)) return FS_NOT_FOUND;

    // The entry's subvolume is known to its directory's listing alone.
    btrfs_node   directory = node_of(v, entry.parent, BTRFS_TYPE_DIRECTORY, 0);
    btrfs_entry *listed    = allocate(v, sizeof(*listed));
    uint64_t     cursor    = entry.position;
    btrfs_status found;

    if(!listed) return FS_NO_MEMORY;

    found = btrfs_list(v->volume, &directory, &cursor, listed);
    *id   = found == BTRFS_OK && cursor == entry.position + 1 ? listed->subvolume : 0;
    release(v, listed);

    if(found != BTRFS_OK && found != BTRFS_END) return status_of(found);

    return *id ? FS_OK : FS_NOT_FOUND;
}

/** Mounts the subvolume the volume shows: one named by its path is found from the top level, then mounted by its ID. */
static fs_status mount_now(btrfsfs_volume *v)
{
    bool      by_path = v->subvolume_path[0] != '\0';
    fs_status status  = mount_subvolume(v, by_path ? TOP_LEVEL : v->subvolume);

    if(status == FS_OK && by_path)
    {
        uint64_t id = 0;

        status = find_subvolume(v, v->subvolume_path, &id);
        forget_trees(v);
        btrfs_unmount(v->volume);
        v->volume = NULL;

        if(status == FS_OK) status = mount_subvolume(v, id);
    }

    if(status != FS_OK)
    {
        forget_trees(v);
        btrfs_unmount(v->volume);
        v->volume = NULL;
    }

    return status;
}

/** What a volume not mounted yet tells of itself: its label and UUID, from its own device's superblock. */
static fs_status superblock_info(btrfsfs_volume *v)
{
    const fs_device *device = &v->base.device;
    uint32_t         count  = 4096 / device->sector_size;
    uint8_t         *block  = allocate(v, 4096);

    if(!block) return FS_NO_MEMORY;

    fs_status status = FS_NOT_FS;

    if(device->sectors >= (65536 + 4096) / device->sector_size &&
       device->read(device->context, 65536 / device->sector_size, count, block) &&
       !base_memcmp(block + 0x40, "_BHRfS_M", 8))
    {
        base_memset(&v->info, 0, sizeof(v->info));
        base_memcpy(v->info.uuid, block + 0x20, 16);
        base_memcpy(v->info.label, block + 0x12B, 255);
        v->info.label[255] = '\0';
        status             = FS_OK;
    }

    release(v, block);
    return status;
}

fs_status btrfsfs_mount(const fs_device *device, const btrfsfs_options *options, fs_volume **volume)
{
    btrfsfs_options none;

    if(!options)
    {
        base_memset(&none, 0, sizeof(none));
        options = &none;
    }

    unsigned        count   = 1 + (options->others ? options->other_count : 0);
    btrfsfs_volume *v       = device->allocate(sizeof(*v));
    btrfs_device   *devices = device->allocate(count * sizeof(*devices));

    if(!v || !devices)
    {
        if(v) device->free(v);
        if(devices) device->free(devices);
        return FS_NO_MEMORY;
    }

    base_memset(v, 0, sizeof(*v));
    v->base.driver  = &btrfsfs_driver;
    v->base.device  = *device;
    v->local_time   = options->local_time;
    v->devices      = devices;
    v->device_count = count;
    v->subvolume    = options->subvolume;
    devices[0]      = (btrfs_device){device_read, &v->base.device, device->sectors, device->sector_size};

    for(unsigned i = 1; i < count; i++) devices[i] = options->others[i - 1];

    if(options->subvolume_path &&
       base_strlcpy(v->subvolume_path, options->subvolume_path, sizeof(v->subvolume_path)) >= sizeof(v->subvolume_path))
    {
        bfs_unmount(&v->base);
        return FS_NOT_FOUND;
    }

    fs_status status = mount_now(v);

    // A volume whose other devices are not all there yet is mounted when it is first used, once they may be.
    if(status != FS_OK && status != FS_NOT_FS && status != FS_NO_MEMORY && options->put_off)
        status = superblock_info(v);

    if(status != FS_OK)
    {
        bfs_unmount(&v->base);
        return status;
    }

    *volume = &v->base;
    return FS_OK;
}

void btrfsfs_info(fs_volume *volume, btrfs_info *info) { *info = ((btrfsfs_volume *)volume)->info; }

bool btrfsfs_is_mounted(fs_volume *volume) { return ((btrfsfs_volume *)volume)->volume != NULL; }