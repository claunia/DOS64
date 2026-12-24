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
 * @file reader.c
 * @brief DOS64's btrfs reader on GRUB's btrfs driver: mounting, lookups, listings and reads, and GRUB's disks.
 *
 * GRUB's btrfs.c, with DOS64's patches, is compiled as part of this file, so that the reader calls its functions,
 * which are static: grub_btrfs_mount(), find_path(), lower_bound(), next(), grub_btrfs_read_logical() and
 * grub_btrfs_extent_read(). GRUB lists directories through their DIR_ITEMs, by hash; the reader lists them through
 * their DIR_INDEX items instead, one entry each in the order they were made in, so that a listing resumes from a
 * number. It reads each entry's whole inode, for its attributes, size and four times, where GRUB keeps only the size
 * and the modification time.
 *
 * GRUB's disks are the reader's devices, read through a cache of 4 KiB blocks: GRUB reads the trees item by item.
 * Reads of 16 KiB or more, file data, go to the device directly. GRUB finds a volume's other devices by asking for all
 * the devices there are and reading their superblocks: grub_device_iterate() gives it the volume's own.
 */

#include "reader.h"
#include "grub_compat.h"

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include <grub-core/fs/btrfs.c>
#pragma clang diagnostic pop

enum
{
    BLOCK        = 4096,       // The cache's blocks.
    CACHE_BLOCKS = 64,         // 256 KiB of them for each volume.
    DIRECT       = 4 * BLOCK,  // Reads at least this long, aligned on a block, skip the cache.

    ITEM_INODE    = 0x01,
    ITEM_DIR      = 0x54,
    ITEM_DIRINDEX = 0x60,
    ITEM_ROOT     = 0x84,

    TOP_LEVEL = 5,    // The top level subvolume's ID.
    ROOT_DIR  = 256,  // The inode of a subvolume's root directory.

    INODE_SIZE = 160  // The on-disk inode item.
};

// Incompatible features the reader would read wrongly: the raid-stripe tree maps data elsewhere than its chunks, and
// extent tree v2 changes the trees themselves.
#define INCOMPAT_UNREADABLE ((1ull << 13) | (1ull << 14))

struct grub_disk
{
    btrfs_volume *volume;
    unsigned      index;
};

typedef struct
{
    struct grub_device device;  // What GRUB is given.
    struct grub_disk   disk;
    btrfs_device       io;
    char               name[2];  // Given to grub_device_iterate()'s hook: grub_device_open() finds the device by it.
} volume_device;

typedef struct
{
    uint64_t block;
    uint64_t used;  // The volume's clock when the block was last read: the oldest is replaced.
    unsigned device;
    int      valid;
    uint8_t *data;
} cache_entry;

struct btrfs_volume
{
    struct grub_btrfs_data *data;
    volume_device          *devices;
    unsigned                count;
    uint8_t                *cache_data;
    cache_entry             cache[CACHE_BLOCKS];
    uint64_t                clock;
    uint64_t                default_subvolume;
    uint64_t                subvolume;
};

static uint64_t le64(const void *pointer)
{
    uint64_t value;
    __builtin_memcpy(&value, pointer, sizeof(value));
    return value;
}

static uint32_t le32(const void *pointer)
{
    uint32_t value;
    __builtin_memcpy(&value, pointer, sizeof(value));
    return value;
}

static btrfs_status status_of(grub_err_t error)
{
    switch(error)
    {
        case GRUB_ERR_NONE:
            return BTRFS_OK;
        case GRUB_ERR_OUT_OF_MEMORY:
            return BTRFS_NO_MEMORY;
        case GRUB_ERR_BAD_FILE_TYPE:
            return BTRFS_NOT_DIRECTORY;
        case GRUB_ERR_FILE_NOT_FOUND:
        case GRUB_ERR_SYMLINK_LOOP:
            return BTRFS_NOT_FOUND;
        case GRUB_ERR_OUT_OF_RANGE:
        case GRUB_ERR_READ_ERROR:
            return BTRFS_IO_ERROR;
        case GRUB_ERR_NOT_IMPLEMENTED_YET:
            return BTRFS_UNSUPPORTED;
        default:
            return BTRFS_CORRUPT;
    }
}

// The status of a call GRUB's code failed in, when it may have failed without saying why.
static btrfs_status failed(grub_err_t error)
{
    if(error == GRUB_ERR_NONE) error = grub_errno;
    return error == GRUB_ERR_NONE ? BTRFS_CORRUPT : status_of(error);
}

/* GRUB's disks. */

static volume_device *device_of(grub_device_t device)
{ return (volume_device *)((char *)device - __builtin_offsetof(volume_device, device)); }

grub_device_t grub_device_open(const char *name)
{
    volume_device *device = (volume_device *)(name - __builtin_offsetof(volume_device, name));
    return &device->device;
}

void grub_device_close(grub_device_t device) { (void)device; }

int grub_device_iterate(grub_device_iterate_hook_t hook, void *data)
{
    // btrfs.c's find_device() asks; the volume is the one of the device it was mounted from.
    struct find_device_ctx *context = data;
    btrfs_volume           *volume  = device_of(context->data->devices_attached[0].dev)->disk.volume;

    for(unsigned i = 0; i < volume->count; i++)
        if(hook(volume->devices[i].name, data)) return 1;

    return 0;
}

static uint8_t *cached_block(btrfs_volume *volume, unsigned index, uint64_t block)
{
    const btrfs_device *io     = &volume->devices[index].io;
    cache_entry        *oldest = &volume->cache[0];

    volume->clock++;

    for(unsigned i = 0; i < CACHE_BLOCKS; i++)
    {
        cache_entry *entry = &volume->cache[i];

        if(entry->valid && entry->device == index && entry->block == block)
        {
            entry->used = volume->clock;
            return entry->data;
        }

        if(!entry->valid || entry->used < oldest->used) oldest = entry;
    }

    // The device's last block may be short: what it lacks reads as zeros.
    uint32_t per_block = BLOCK / io->sector_size;
    uint64_t first     = block * per_block;
    uint32_t count     = io->sectors - first < per_block ? (uint32_t)(io->sectors - first) : per_block;

    oldest->valid = 0;
    if(io->read(io->context, first, count, oldest->data) != 0) return NULL;
    if(count < per_block)
        __builtin_memset(oldest->data + count * io->sector_size, 0, (per_block - count) * io->sector_size);

    oldest->valid  = 1;
    oldest->device = index;
    oldest->block  = block;
    oldest->used   = volume->clock;
    return oldest->data;
}

grub_err_t grub_disk_read(grub_disk_t disk, grub_disk_addr_t sector, grub_off_t offset, grub_size_t size, void *buffer)
{
    btrfs_volume       *volume = disk->volume;
    const btrfs_device *io     = &volume->devices[disk->index].io;
    uint64_t            end    = io->sectors * io->sector_size;
    uint64_t            at     = (sector << GRUB_DISK_SECTOR_BITS) + offset;
    uint8_t            *out    = buffer;

    if(at > end || size > end - at) return grub_error(GRUB_ERR_OUT_OF_RANGE, "attempt to read outside of disk");

    while(size)
    {
        uint64_t within = at % BLOCK;

        if(within == 0 && size >= DIRECT)
        {
            grub_size_t length = size - size % BLOCK;
            if(length > (grub_size_t)1 << 30) length = (grub_size_t)1 << 30;

            if(io->read(io->context, at / io->sector_size, (uint32_t)(length / io->sector_size), out) != 0)
                return grub_error(GRUB_ERR_READ_ERROR, "device read error");

            at += length;
            out += length;
            size -= length;
            continue;
        }

        uint8_t *data = cached_block(volume, disk->index, at / BLOCK);
        if(data == NULL) return grub_error(GRUB_ERR_READ_ERROR, "device read error");

        grub_size_t length = BLOCK - within < size ? BLOCK - within : size;
        __builtin_memcpy(out, data + within, length);
        at += length;
        out += length;
        size -= length;
    }

    return GRUB_ERR_NONE;
}

/* Trees. */

// Finds the item of @p tree with key (@p object, @p type, @p offset), or with the largest offset below it when
// @p below, and reads it into @p item, up to @p capacity bytes; it must have @p minimum. @p length, which may be NULL,
// gets how many were read.
static btrfs_status find_item(btrfs_volume *volume, uint64_t tree, uint64_t object, uint8_t type, uint64_t offset,
                              int below, void *item, grub_size_t minimum, grub_size_t capacity, grub_size_t *length)
{
    struct grub_btrfs_key key_in = {object, type, offset}, key_out;
    grub_disk_addr_t      address;
    grub_size_t           size;

    grub_errno       = GRUB_ERR_NONE;
    grub_err_t error = lower_bound(volume->data, &key_in, &key_out, tree, &address, &size, NULL, 0);
    if(error) return failed(error);

    if(key_out.object_id != object || key_out.type != type || (!below && key_out.offset != offset))
        return BTRFS_NOT_FOUND;

    if(size < minimum) return BTRFS_CORRUPT;
    if(size > capacity) size = capacity;
    if(length) *length = size;

    error = grub_btrfs_read_logical(volume->data, address, item, size, 0);
    return error ? failed(error) : BTRFS_OK;
}

// The tree of subvolume @p id, from its root item.
static btrfs_status subvolume_tree(btrfs_volume *volume, uint64_t id, uint64_t *tree)
{
    struct grub_btrfs_root_item root;

    btrfs_status status = find_item(volume, volume->data->sblock.root_tree, id, ITEM_ROOT, ~0ull, 1, &root,
                                    sizeof(root), sizeof(root), NULL);
    if(status == BTRFS_OK) *tree = root.tree;
    return status;
}

// The default subvolume: where the "default" entry of the root tree's directory leads, the top level without it.
static btrfs_status find_default(btrfs_volume *volume, uint64_t *id)
{
    static const char name[] = "default";
    uint8_t           item[1024];
    grub_size_t       size;
    uint64_t          hash = ~grub_getcrc32c(1, name, sizeof(name) - 1);

    *id = TOP_LEVEL;

    btrfs_status status = find_item(volume, volume->data->sblock.root_tree, volume->data->sblock.root_dir_objectid,
                                    ITEM_DIR, hash, 0, item, sizeof(struct grub_btrfs_dir_item), sizeof(item), &size);
    if(status == BTRFS_NOT_FOUND) return BTRFS_OK;
    if(status != BTRFS_OK) return status;

    // Names with the same hash share the item.
    for(grub_size_t at = 0; at + sizeof(struct grub_btrfs_dir_item) <= size;)
    {
        const struct grub_btrfs_dir_item *entry  = (const void *)(item + at);
        grub_size_t                       length = grub_le_to_cpu16(entry->n), data = grub_le_to_cpu16(entry->m);

        if(length == sizeof(name) - 1 && at + sizeof(*entry) + length <= size &&
           __builtin_memcmp(entry->name, name, length) == 0)
        {
            *id = entry->key.object_id;
            return BTRFS_OK;
        }

        at += sizeof(*entry) + length + data;
    }

    return BTRFS_OK;
}

// Fills @p node from inode @p inode of @p tree; @p name, which may be NULL, is the node's name.
static btrfs_status fill_node(btrfs_volume *volume, uint64_t tree, uint64_t inode, const char *name, size_t length,
                              btrfs_node *node)
{
    uint8_t item[INODE_SIZE];

    btrfs_status status = find_item(volume, tree, inode, ITEM_INODE, 0, 0, item, sizeof(item), sizeof(item), NULL);
    if(status != BTRFS_OK) return status == BTRFS_NOT_FOUND ? BTRFS_CORRUPT : status;

    __builtin_memset(node, 0, sizeof(*node));
    node->tree  = tree;
    node->inode = inode;
    node->size  = le64(item + 16);
    node->bytes = le64(item + 24);
    node->links = le32(item + 40);
    node->uid   = le32(item + 44);
    node->gid   = le32(item + 48);
    node->mode  = le32(item + 52);

    btrfs_time *times[] = {&node->accessed, &node->changed, &node->modified, &node->created};
    for(unsigned i = 0; i < 4; i++)
    {
        times[i]->seconds     = (int64_t)le64(item + 112 + 12 * i);
        times[i]->nanoseconds = le32(item + 120 + 12 * i);
    }

    switch(node->mode & 0170000)
    {
        case 0100000:
            node->type = BTRFS_TYPE_FILE;
            break;
        case 0040000:
            node->type = BTRFS_TYPE_DIRECTORY;
            break;
        case 0120000:
            node->type = BTRFS_TYPE_SYMLINK;
            break;
        default:
            node->type = BTRFS_TYPE_OTHER;
            break;
    }

    if(node->type == BTRFS_TYPE_DIRECTORY) node->attributes |= BTRFS_ATTR_DIRECTORY;
    if((node->mode & 0222) == 0) node->attributes |= BTRFS_ATTR_READ_ONLY;
    if(name != NULL && length > 0 && name[0] == '.') node->attributes |= BTRFS_ATTR_HIDDEN;
    return BTRFS_OK;
}

/* The reader. */

btrfs_status btrfs_mount(const btrfs_device *devices, unsigned count, const btrfs_options *options,
                         btrfs_volume **volume)
{
    static int initialized;

    *volume = NULL;
    if(devices == NULL || count == 0) return BTRFS_INVALID;

    for(unsigned i = 0; i < count; i++)
    {
        uint32_t size = devices[i].sector_size;
        if(devices[i].read == NULL) return BTRFS_INVALID;
        if(size != 512 && size != 1024 && size != 2048 && size != 4096) return BTRFS_UNSUPPORTED;
    }

    if(!initialized)
    {
        grub_mod_init_raid6rec(NULL);
        initialized = 1;
    }

    btrfs_volume *v = btrfs_allocate(sizeof(*v));
    if(v == NULL) return BTRFS_NO_MEMORY;
    __builtin_memset(v, 0, sizeof(*v));

    v->devices    = btrfs_allocate(count * sizeof(volume_device));
    v->cache_data = btrfs_allocate(CACHE_BLOCKS * BLOCK);

    if(v->devices == NULL || v->cache_data == NULL)
    {
        btrfs_free(v->devices);
        btrfs_free(v->cache_data);
        btrfs_free(v);
        return BTRFS_NO_MEMORY;
    }

    v->count = count;
    for(unsigned i = 0; i < count; i++)
    {
        volume_device *device = &v->devices[i];
        __builtin_memset(device, 0, sizeof(*device));
        device->device.disk = &device->disk;
        device->disk.volume = v;
        device->disk.index  = i;
        device->io          = devices[i];
    }

    for(unsigned i = 0; i < CACHE_BLOCKS; i++) v->cache[i].data = v->cache_data + i * BLOCK;

    grub_errno = GRUB_ERR_NONE;
    v->data    = grub_btrfs_mount(&v->devices[0].device);

    btrfs_status status = BTRFS_OK;

    if(v->data == NULL)
        status = grub_errno == GRUB_ERR_BAD_FS ? BTRFS_NOT_BTRFS : failed(GRUB_ERR_NONE);
    else if(le64((const uint8_t *)&v->data->sblock + 0xBC) & INCOMPAT_UNREADABLE)
        status = BTRFS_UNSUPPORTED;
    else
        status = find_default(v, &v->default_subvolume);

    if(status == BTRFS_OK)
    {
        v->subvolume = options != NULL && options->subvolume ? options->subvolume : v->default_subvolume;
        status       = subvolume_tree(v, v->subvolume, &v->data->root_tree);
    }

    if(status != BTRFS_OK)
    {
        btrfs_unmount(v);
        return status;
    }

    *volume = v;
    return BTRFS_OK;
}

void btrfs_unmount(btrfs_volume *volume)
{
    if(volume == NULL) return;
    if(volume->data != NULL) grub_btrfs_unmount(volume->data);
    btrfs_free(volume->cache_data);
    btrfs_free(volume->devices);
    btrfs_free(volume);
}

void btrfs_get_info(const btrfs_volume *volume, btrfs_info *info)
{
    const struct grub_btrfs_superblock *super = &volume->data->sblock;
    const uint8_t                      *raw   = (const uint8_t *)super;

    __builtin_memset(info, 0, sizeof(*info));

    unsigned length = 0;
    while(length < sizeof(info->label) - 1 && length < sizeof(super->label) && super->label[length]) length++;
    __builtin_memcpy(info->label, super->label, length);

    __builtin_memcpy(info->uuid, super->uuid, sizeof(info->uuid));
    info->generation        = super->generation;
    info->total_bytes       = le64(raw + 0x70);
    info->used_bytes        = le64(raw + 0x78);
    info->devices           = le64(raw + 0x88);
    info->sector_size       = le32(raw + 0x90);
    info->node_size         = le32(raw + 0x94);
    info->default_subvolume = volume->default_subvolume;
    info->subvolume         = volume->subvolume;
}

// Finds @p path from the directory @p inode of @p from_tree, or from the root when @p inode is 0.
static btrfs_status lookup(btrfs_volume *volume, uint64_t from_tree, uint64_t inode, const char *path, btrfs_node *node)
{
    struct grub_btrfs_key key;
    grub_uint64_t         tree;
    grub_uint8_t          type;

    if(volume == NULL || path == NULL || node == NULL) return BTRFS_INVALID;

    // GRUB's get_root() gives the directory to find_path() once, as it starts.
    volume->data->start_tree  = from_tree;
    volume->data->start_inode = inode;

    grub_errno                = GRUB_ERR_NONE;
    grub_err_t error          = find_path(volume->data, path, &key, &tree, &type);
    volume->data->start_inode = 0;
    if(error) return failed(error);

    // The name the path ends with, for the hidden attribute.
    const char *name = path, *end = path + grub_strlen(path);
    while(end > path && end[-1] == '/') end--;
    for(const char *p = path; p < end; p++)
        if(*p == '/') name = p + 1;

    return fill_node(volume, tree, key.object_id, name, (size_t)(end - name), node);
}

btrfs_status btrfs_lookup(btrfs_volume *volume, const char *path, btrfs_node *node)
{ return lookup(volume, 0, 0, path, node); }

btrfs_status btrfs_lookup_from(btrfs_volume *volume, const btrfs_node *directory, const char *path, btrfs_node *node)
{
    if(directory == NULL) return BTRFS_INVALID;
    if(directory->type != BTRFS_TYPE_DIRECTORY) return BTRFS_NOT_DIRECTORY;

    // GRUB starts a path beginning with '/' where it starts any other: from the root, it must be told.
    if(path != NULL && path[0] == '/') return lookup(volume, 0, 0, path, node);

    return lookup(volume, directory->tree, directory->inode, path, node);
}

btrfs_status btrfs_list(btrfs_volume *volume, const btrfs_node *directory, uint64_t *cursor, btrfs_entry *entry)
{
    if(volume == NULL || directory == NULL || cursor == NULL || entry == NULL) return BTRFS_INVALID;
    if(directory->type != BTRFS_TYPE_DIRECTORY) return BTRFS_NOT_DIRECTORY;

    for(;;)
    {
        struct grub_btrfs_key             key_in = {directory->inode, ITEM_DIRINDEX, *cursor}, key_out;
        struct grub_btrfs_leaf_descriptor descriptor;
        grub_disk_addr_t                  address;
        grub_size_t                       size;

        // The first DIR_INDEX of the directory at the cursor or after it.
        grub_errno = GRUB_ERR_NONE;
        grub_err_t error =
            lower_bound(volume->data, &key_in, &key_out, directory->tree, &address, &size, &descriptor, 0);
        if(error)
        {
            grub_free(descriptor.data);
            return failed(error);
        }

        int found = 1;
        if(key_cmp(&key_out, &key_in) < 0) found = next(volume->data, &descriptor, &address, &size, &key_out);
        free_iterator(&descriptor);

        if(found < 0) return failed(GRUB_ERR_NONE);
        if(found == 0 || key_out.object_id != directory->inode || key_out.type != ITEM_DIRINDEX) return BTRFS_END;

        uint8_t item[sizeof(struct grub_btrfs_dir_item) + 255];
        if(size < sizeof(struct grub_btrfs_dir_item)) return BTRFS_CORRUPT;
        if(size > sizeof(item)) size = sizeof(item);

        error = grub_btrfs_read_logical(volume->data, address, item, size, 0);
        if(error) return failed(error);

        const struct grub_btrfs_dir_item *item_entry = (const void *)item;
        uint16_t                          length     = grub_le_to_cpu16(item_entry->n);
        if(length == 0 || length > 255 || sizeof(struct grub_btrfs_dir_item) + length > size) return BTRFS_CORRUPT;

        *cursor = key_out.offset + 1;

        // A subvolume's entry leads to the root directory of its tree; one whose subvolume is gone is left out.
        uint64_t tree      = directory->tree;
        uint64_t inode     = item_entry->key.object_id;
        uint64_t subvolume = 0;

        if(item_entry->key.type == ITEM_ROOT)
        {
            btrfs_status status = subvolume_tree(volume, item_entry->key.object_id, &tree);
            if(status == BTRFS_NOT_FOUND) continue;
            if(status != BTRFS_OK) return status;
            inode     = ROOT_DIR;
            subvolume = item_entry->key.object_id;
        }
        else if(item_entry->key.type != ITEM_INODE)
            return BTRFS_CORRUPT;

        __builtin_memcpy(entry->name, item_entry->name, length);
        entry->name[length] = 0;
        entry->length       = length;
        entry->subvolume    = subvolume;
        return fill_node(volume, tree, inode, entry->name, length, &entry->node);
    }
}

btrfs_status btrfs_read(btrfs_volume *volume, const btrfs_node *file, uint64_t offset, void *buffer, size_t length,
                        size_t *done)
{
    if(done != NULL) *done = 0;
    if(volume == NULL || file == NULL || done == NULL || (buffer == NULL && length)) return BTRFS_INVALID;
    if(file->type != BTRFS_TYPE_FILE) return BTRFS_NOT_FILE;
    if(offset >= file->size || length == 0) return BTRFS_OK;
    if(length > file->size - offset) length = (size_t)(file->size - offset);

    grub_errno          = GRUB_ERR_NONE;
    grub_ssize_t result = grub_btrfs_extent_read(volume->data, file->inode, file->tree, offset, buffer, length);
    if(result < 0 || grub_errno != GRUB_ERR_NONE) return failed(GRUB_ERR_NONE);

    // The file's end may be a hole that no extent describes.
    if((size_t)result < length) __builtin_memset((uint8_t *)buffer + result, 0, length - (size_t)result);

    *done = length;
    return BTRFS_OK;
}