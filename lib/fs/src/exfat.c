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
 * @file exfat.c
 * @brief The exFAT filesystem.
 *
 * Mounting checks the main boot region and its checksum, or the backup region's when the main one is damaged, which
 * mounts the volume read only; then it finds the allocation bitmap, the up-case table and the label in the root
 * directory. Entry ids are first cluster numbers with bit 32 set when the data is contiguous (NoFatChain); the root
 * directory has its own cluster. An entry's position is the index of its file entry in the parent directory. Data past
 * the valid data length reads as zeros. Entry sets whose checksum does not match are skipped. exFAT keeps no 8.3 names,
 * so listings give aliases as on CDs.
 *
 * Built with FS_READ_ONLY_BUILD, as a mini driver is (D392), it only reads: what writes is left out, the driver's entry
 * points that change a volume are NULL, and the aliases a listing gives are not saved.
 */

#include <base/string.h>

#include <fs/fs.h>
#include <fs/names.h>

#include "aliases.h"

#define ENTRY_SIZE 32

#define TYPE_END       0x00
#define TYPE_IN_USE    0x80
#define TYPE_BITMAP    0x81
#define TYPE_UPCASE    0x82
#define TYPE_LABEL     0x83
#define TYPE_FILE      0x85
#define TYPE_STREAM    0xC0
#define TYPE_FILE_NAME 0xC1

#define FLAG_NO_FAT_CHAIN 0x02

#define CONTIGUOUS_ID  (1ull << 32)  ///< In entry ids: the clusters follow one another, without FAT chain.
#define CLUSTERS_SHIFT 33  ///< In the parent ids of entries: the clusters of a contiguous directory, which bound it.

#define END_OF_CHAIN 0xFFFFFFF8  ///< FAT values from here up end a chain; 0xFFFFFFF7 marks a bad cluster.

/** Where the data of a file or directory is. */
typedef struct
{
    uint32_t first;
    bool     contiguous;
    uint64_t size;  ///< 0 when the chain alone tells, as for the root directory.

    // The last cluster found, to walk on from it.
    uint32_t index;
    uint32_t cluster;
} chain;

typedef struct
{
    fs_volume common;

    uint32_t bytes_per_sector;
    uint32_t device_per_sector;
    uint32_t cluster_size;
    uint32_t sectors_per_cluster;
    uint64_t fat_start;  ///< In exFAT sectors.
    uint64_t heap_start;
    uint32_t clusters;  ///< Numbers run from 2 to clusters + 1.
    uint32_t root_cluster;
    uint32_t serial;
    char     label[64];  ///< UTF-8.

    uint32_t  bitmap_cluster;
    uint64_t  bitmap_length;
    uint16_t *upcase;  ///< 65536 entries.
    int64_t   free_count;

    uint8_t *fat_cache;
    uint64_t fat_cached;  ///< Sector held in fat_cache, or UINT64_MAX.
    bool     fat_dirty;   ///< fat_cache was changed and is not on the device yet (table_sync()).

    uint32_t fats;
    chain    bitmap;
    uint8_t *bitmap_cache;
    uint64_t bitmap_cached;  ///< Sector held in bitmap_cache, or UINT64_MAX.
    bool     bitmap_dirty;   ///< bitmap_cache was changed and is not on the device yet (table_sync()).
    uint32_t next_free;      ///< Where to look for a free cluster first.
    bool     dirty;          ///< VolumeDirty is set on disk; flush clears it.
    bool     saving_names;   ///< A short name file is being written.
} exfat_volume;

/** The short names of a directory, as its short name file keeps them. */
typedef struct
{
    uint8_t *data;  ///< Records: 11 bytes of short name, a length, then that many UTF-16 units.
    size_t   size;
    size_t   capacity;
    uint32_t count;
    uint8_t *seen;  ///< One byte a record: seen by the listing so far.
    uint32_t seen_capacity;
    bool     dirty;
} name_map;

struct fs_dir
{
    exfat_volume *volume;
    chain         data;
    uint32_t      index;  ///< Next entry to read.
    uint8_t      *sector;
    uint64_t      sector_number;  ///< Held in sector, or UINT64_MAX.
    fs_alias_list aliases;        ///< Internal listings: aliases for this listing only.
    name_map     *names;          ///< Listings of the driver interface: the short names kept on disk.
    fs_entry      directory;
};

struct fs_file
{
    exfat_volume *volume;
    chain         data;   ///< data.size is the data length.
    uint64_t      valid;  ///< Valid data length; the rest reads as zeros.
    uint64_t      parent;
    uint32_t      position;
    bool          changed;
    uint8_t      *sector;
    uint64_t      sector_number;
};

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p) { return (uint32_t)get16(p) | (uint32_t)get16(p + 2) << 16; }

static uint64_t get64(const uint8_t *p) { return (uint64_t)get32(p) | (uint64_t)get32(p + 4) << 32; }

static void put16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

#ifndef FS_READ_ONLY_BUILD
static void put32(uint8_t *p, uint32_t v)
{
    put16(p, v);
    put16(p + 2, v >> 16);
}

static void put64(uint8_t *p, uint64_t v)
{
    put32(p, (uint32_t)v);
    put32(p + 4, (uint32_t)(v >> 32));
}
#endif

static void *allocate(exfat_volume *v, size_t size) { return v->common.device.allocate(size); }

static void release(exfat_volume *v, void *p)
{
    if(p) v->common.device.free(p);
}

static bool read_sectors(exfat_volume *v, uint64_t sector, uint32_t count, void *buffer)
{
    const fs_device *d = &v->common.device;

    return d->read(d->context, sector * v->device_per_sector, count * v->device_per_sector, buffer);
}

#ifndef FS_READ_ONLY_BUILD
static bool write_sectors(exfat_volume *v, uint64_t sector, uint32_t count, const void *buffer)
{
    const fs_device *d = &v->common.device;

    return d->write(d->context, sector * v->device_per_sector, count * v->device_per_sector, buffer);
}
#endif

static bool valid_cluster(const exfat_volume *v, uint32_t cluster)
{ return cluster >= 2 && cluster <= v->clusters + 1; }

static uint64_t cluster_sector(const exfat_volume *v, uint32_t cluster)
{ return v->heap_start + (uint64_t)(cluster - 2) * v->sectors_per_cluster; }

#ifndef FS_READ_ONLY_BUILD
/**
 * Writes a sector of the FAT or of the allocation bitmap held in memory, when it was changed. A file that grows
 * changes many bits and entries of one sector, a cluster after the other: they reach the device once, when another
 * sector is wanted and when the operation ends (table_sync()), not once for each cluster.
 */
static bool cache_sync(exfat_volume *v, const uint8_t *cache, uint64_t sector, bool *dirty)
{
    if(!*dirty) return true;

    if(!write_sectors(v, sector, 1, cache)) return false;

    *dirty = false;

    return true;
}

/** Writes what was changed of the FAT and of the allocation bitmap, at the end of an operation. */
static bool table_sync(exfat_volume *v)
{
    bool fat    = cache_sync(v, v->fat_cache, v->fat_cached, &v->fat_dirty);
    bool bitmap = cache_sync(v, v->bitmap_cache, v->bitmap_cached, &v->bitmap_dirty);

    return fat && bitmap;
}
#endif

static fs_status fat_get(exfat_volume *v, uint32_t cluster, uint32_t *value)
{
    uint64_t offset = (uint64_t)cluster * 4;
    uint64_t sector = v->fat_start + offset / v->bytes_per_sector;

    if(sector != v->fat_cached)
    {
#ifndef FS_READ_ONLY_BUILD
        if(!cache_sync(v, v->fat_cache, v->fat_cached, &v->fat_dirty)) return FS_IO_ERROR;
#endif

        if(!read_sectors(v, sector, 1, v->fat_cache))
        {
            v->fat_cached = UINT64_MAX;
            return FS_IO_ERROR;
        }

        v->fat_cached = sector;
    }

    *value = get32(v->fat_cache + offset % v->bytes_per_sector);

    return FS_OK;
}

/** Finds the cluster holding cluster number @p index of a chain. FS_END when the chain is shorter. */
static fs_status chain_cluster(exfat_volume *v, chain *c, uint32_t index, uint32_t *cluster)
{
    if(c->contiguous)
    {
        if((uint64_t)c->first + index > (uint64_t)v->clusters + 1) return FS_END;

        *cluster = c->first + index;
        return FS_OK;
    }

    if(c->cluster == 0 || index < c->index)
    {
        c->index   = 0;
        c->cluster = c->first;
    }

    while(c->index < index)
    {
        uint32_t  next;
        fs_status status = fat_get(v, c->cluster, &next);

        if(status != FS_OK) return status;

        if(next >= END_OF_CHAIN) return FS_END;

        if(!valid_cluster(v, next)) return FS_CORRUPT;

        c->cluster = next;
        c->index++;
    }

    *cluster = c->cluster;

    return FS_OK;
}

#define RUN_BYTES (64u * 1024 * 1024)  ///< The most a chain's read or write gives the device at once.

/**
 * The bytes to move at once for @p length bytes from @p within bytes into @p cluster, the @p index th of a chain: to
 * the end of the cluster, and through the clusters that follow it on the disk, so that a read or a write of them is
 * one transfer, not one for each cluster. A chain that ends or breaks ends the run; the caller finds what is wrong
 * with it when it gets there.
 */
static uint64_t chain_run(exfat_volume *v, const chain *c, uint32_t cluster, uint32_t within, uint64_t length)
{
    uint64_t left = v->cluster_size - within;

    if(length > RUN_BYTES) length = RUN_BYTES;
    if(length <= left) return length;

    uint32_t most  = (uint32_t)((within + length + v->cluster_size - 1) / v->cluster_size);
    uint32_t count = 1, next;

    // A chain without a FAT is in a row to its end, which the caller's length stays within.
    if(c->contiguous)
        while(count < most && valid_cluster(v, cluster + count)) count++;
    else
        while(count < most && fat_get(v, cluster + count - 1, &next) == FS_OK && next == cluster + count) count++;

    left = (uint64_t)count * v->cluster_size - within;

    return length < left ? length : left;
}

/** Gives a run of the file's sectors to file_extents' caller, from its first th run on. */
static void extent_found(uint64_t sector, uint64_t count, size_t *index, size_t first, fs_extent *out, size_t max,
                         size_t *found)
{
    if(*index >= first && *found < max) out[(*found)++] = (fs_extent){sector, count};

    (*index)++;
}

static fs_status exfat_file_extents(fs_file *file, size_t first, fs_extent *out, size_t max, size_t *count)
{
    exfat_volume *v     = file->volume;
    chain        *c     = &file->data;
    uint64_t      scale = v->device_per_sector;
    size_t        index = 0;

    *count = 0;

    if(!c->first) return FS_OK;

    // A file without FAT chain is one run, as long as its clusters.
    if(c->contiguous)
    {
        uint64_t clusters = (c->size + v->cluster_size - 1) / v->cluster_size;

        if(clusters)
            extent_found(cluster_sector(v, c->first) * scale, clusters * v->sectors_per_cluster * scale, &index, first,
                         out, max, count);

        return FS_OK;
    }

    uint32_t cluster = c->first, guard = v->clusters + 1;
    uint64_t start = cluster_sector(v, cluster), length = v->sectors_per_cluster;

    while(*count < max)
    {
        uint32_t  next;
        fs_status status = fat_get(v, cluster, &next);

        if(status != FS_OK) return status;

        bool end = next >= END_OF_CHAIN;

        if(!end && !valid_cluster(v, next)) return FS_CORRUPT;

        if(!end && next == cluster + 1 && guard--)
        {
            length += v->sectors_per_cluster;
            cluster = next;
            continue;
        }

        extent_found(start * scale, length * scale, &index, first, out, max, count);

        if(end) break;

        if(!guard--) return FS_CORRUPT;

        cluster = next;
        start   = cluster_sector(v, cluster);
        length  = v->sectors_per_cluster;
    }

    return FS_OK;
}

static void chain_start(chain *c, uint64_t id, uint64_t size)
{
    c->first      = (uint32_t)id;
    c->contiguous = (id & CONTIGUOUS_ID) != 0;
    c->size       = size;
    c->index      = 0;
    c->cluster    = 0;
}

/**
 * Reads @p length bytes of a chain from @p offset, through @p sector for the parts of sectors. Bytes from @p valid on
 * read as zeros.
 */
static fs_status chain_read(exfat_volume *v, chain *c, uint64_t valid, uint8_t *sector, uint64_t *sector_number,
                            uint64_t offset, void *buffer, size_t length)
{
    uint8_t *out = buffer;

    while(length)
    {
        if(offset >= valid)
        {
            base_memset(out, 0, length);
            return FS_OK;
        }

        uint32_t  cluster;
        fs_status status = chain_cluster(v, c, (uint32_t)(offset / v->cluster_size), &cluster);

        if(status != FS_OK) return status == FS_END ? FS_CORRUPT : status;

        uint32_t within = (uint32_t)(offset % v->cluster_size);
        uint64_t first  = cluster_sector(v, cluster) + within / v->bytes_per_sector;
        uint64_t wanted = length < valid - offset ? length : valid - offset;
        size_t   part   = (size_t)chain_run(v, c, cluster, within, wanted);

        uint32_t at = within % v->bytes_per_sector;

        // Whole sectors go straight to the caller.
        if(!at && part >= v->bytes_per_sector)
        {
            uint32_t count = (uint32_t)(part / v->bytes_per_sector);

            if(!read_sectors(v, first, count, out)) return FS_IO_ERROR;

            part = (size_t)count * v->bytes_per_sector;
        }
        else
        {
            if(*sector_number != first)
            {
                if(!read_sectors(v, first, 1, sector))
                {
                    *sector_number = UINT64_MAX;
                    return FS_IO_ERROR;
                }

                *sector_number = first;
            }

            if(part > v->bytes_per_sector - at) part = v->bytes_per_sector - at;

            base_memcpy(out, sector + at, part);
        }

        out += part;
        offset += part;
        length -= part;
    }

    return FS_OK;
}

/** Points @p entry at directory entry @p index, read into the directory's sector buffer. */
static fs_status dir_entry(fs_dir *d, uint32_t index, uint8_t **entry)
{
    exfat_volume *v      = d->volume;
    uint64_t      offset = (uint64_t)index * ENTRY_SIZE;

    if(d->data.size && offset >= d->data.size) return FS_END;

    uint32_t  cluster;
    fs_status status = chain_cluster(v, &d->data, (uint32_t)(offset / v->cluster_size), &cluster);

    if(status != FS_OK) return status;

    uint32_t within = (uint32_t)(offset % v->cluster_size);
    uint64_t sector = cluster_sector(v, cluster) + within / v->bytes_per_sector;

    if(sector != d->sector_number)
    {
        if(!read_sectors(v, sector, 1, d->sector))
        {
            d->sector_number = UINT64_MAX;
            return FS_IO_ERROR;
        }

        d->sector_number = sector;
    }

    *entry = d->sector + within % v->bytes_per_sector;

    return FS_OK;
}

/** The id entries give for the directory holding them: contiguous directories also carry their length. */
static uint64_t directory_id(const exfat_volume *v, uint32_t first, bool contiguous, uint64_t size)
{
    if(!contiguous) return first;

    return first | CONTIGUOUS_ID | (uint64_t)((size + v->cluster_size - 1) / v->cluster_size) << CLUSTERS_SHIFT;
}

static fs_status open_dir(exfat_volume *v, uint64_t id, uint64_t size, fs_dir **dir)
{
    fs_dir *d = allocate(v, sizeof(*d));

    // A contiguous directory known by its id ends where its id says.
    if(!size && (id & CONTIGUOUS_ID)) size = (id >> CLUSTERS_SHIFT) * (uint64_t)v->cluster_size;

    if(!d) return FS_NO_MEMORY;

    base_memset(d, 0, sizeof(*d));
    d->volume        = v;
    d->sector_number = UINT64_MAX;
    d->sector        = allocate(v, v->bytes_per_sector);
    chain_start(&d->data, id, size);

    if(!d->sector)
    {
        release(v, d);
        return FS_NO_MEMORY;
    }

    *dir = d;

    return FS_OK;
}

static void exfat_dir_close(fs_dir *d);

static fs_status names_open(fs_dir *d, const fs_entry *directory);
static void      names_close(fs_dir *d);
static fs_status names_give_listed(fs_dir *d, fs_entry *entry, bool *hidden);
static void      names_listed_all(fs_dir *d);

/** Where the data of an entry is now, from its stream extension entry: entries the caller kept may be out of date. */
typedef struct
{
    uint64_t id;
    uint64_t size;
    uint64_t valid;
} stream_info;

static fs_status load_stream(exfat_volume *v, const fs_entry *entry, stream_info *info)
{
    // The root directory has no entry; its FAT chain tells its size.
    if(!entry->parent)
    {
        info->id    = v->root_cluster;
        info->size  = 0;
        info->valid = 0;
        return FS_OK;
    }

    fs_dir   *parent;
    uint8_t  *e;
    fs_status status = open_dir(v, entry->parent, 0, &parent);

    if(status != FS_OK) return status;

    if((status = dir_entry(parent, (uint32_t)entry->position + 1, &e)) == FS_OK)
    {
        if(e[0] == TYPE_STREAM)
        {
            info->id    = get32(e + 20) | ((e[1] & FLAG_NO_FAT_CHAIN) ? CONTIGUOUS_ID : 0);
            info->size  = get64(e + 24);
            info->valid = get64(e + 8);
        }
        else
            status = FS_CORRUPT;
    }

    exfat_dir_close(parent);

    return status == FS_END ? FS_CORRUPT : status;
}

static fs_status exfat_dir_open(fs_volume *volume, const fs_entry *directory, fs_dir **dir)
{
    exfat_volume *v = (exfat_volume *)volume;
    stream_info   info;

    if(!(directory->attributes & FS_ATTR_DIRECTORY)) return FS_NOT_DIRECTORY;

    fs_status status = load_stream(v, directory, &info);

    if(status == FS_OK) status = open_dir(v, info.id, info.size, dir);

    if(status == FS_OK && (status = names_open(*dir, directory)) != FS_OK) exfat_dir_close(*dir);

    return status;
}

static void exfat_dir_close(fs_dir *d)
{
    names_close(d);
    fs_alias_list_free(&d->aliases, &d->volume->common.device);
    release(d->volume, d->sector);
    release(d->volume, d);
}

/** Timestamps are DOS dates and times; the 10 ms increment adds up to two seconds. */
static void decode_time(uint32_t stamp, uint8_t increment, fs_time *t)
{
    base_memset(t, 0, sizeof(*t));

    if(!stamp) return;

    if(increment > 199) increment = 0;

    t->year       = (uint16_t)(1980 + (stamp >> 25));
    t->month      = (uint8_t)(stamp >> 21 & 0x0F);
    t->day        = (uint8_t)(stamp >> 16 & 0x1F);
    t->hour       = (uint8_t)(stamp >> 11 & 0x1F);
    t->minute     = (uint8_t)(stamp >> 5 & 0x3F);
    t->second     = (uint8_t)((stamp & 0x1F) * 2 + increment / 100);
    t->hundredths = (uint8_t)(increment % 100);
}

static uint16_t entry_checksum(uint16_t checksum, const uint8_t *e, bool primary)
{
    for(uint32_t i = 0; i < ENTRY_SIZE; i++)
    {
        if(primary && (i == 2 || i == 3)) continue;

        checksum = (uint16_t)(((checksum & 1) ? 0x8000 : 0) + (checksum >> 1) + e[i]);
    }

    return checksum;
}

/**
 * Reads the entry set starting with the file entry at @p index into @p out. FS_CORRUPT when it is not a valid set,
 * which the caller skips.
 */
static fs_status read_set(fs_dir *d, uint32_t index, fs_entry *out, uint32_t *count)
{
    uint8_t *e;
    uint8_t  file[ENTRY_SIZE];

    fs_status status = dir_entry(d, index, &e);

    if(status != FS_OK) return status;

    base_memcpy(file, e, ENTRY_SIZE);

    uint32_t secondary = file[1];
    uint16_t checksum  = entry_checksum(0, file, true);
    uint16_t name[255];
    uint32_t name_length = 0, have = 0;
    bool     stream      = false;
    uint64_t data_length = 0;
    uint32_t first       = 0;
    uint8_t  flags       = 0;

    *count = 1;

    if(secondary < 2 || secondary > 18) return FS_CORRUPT;

    for(uint32_t i = 1; i <= secondary; i++)
    {
        if((status = dir_entry(d, index + i, &e)) != FS_OK) return status == FS_END ? FS_CORRUPT : status;

        if(!(e[0] & TYPE_IN_USE)) return FS_CORRUPT;

        checksum = entry_checksum(checksum, e, false);

        if(i == 1)
        {
            if(e[0] != TYPE_STREAM) return FS_CORRUPT;

            stream      = true;
            flags       = e[1];
            name_length = e[3];
            first       = get32(e + 20);
            data_length = get64(e + 24);
        }
        else if(e[0] == TYPE_FILE_NAME)
            for(uint32_t c = 0; c < 15 && have < name_length; c++) name[have++] = get16(e + 2 + 2 * c);
    }

    if(!stream || checksum != get16(file + 2) || !name_length || have < name_length) return FS_CORRUPT;

    base_memset(out, 0, sizeof(*out));

    if(nls_utf16_to_utf8(name, name_length, out->name, sizeof(out->name)) == (size_t)-1) return FS_CORRUPT;

    out->attributes = (uint8_t)(get16(file + 4) & 0x37);
    out->size       = data_length;
    out->id         = first | ((flags & FLAG_NO_FAT_CHAIN) ? CONTIGUOUS_ID : 0);
    out->position   = index;
    decode_time(get32(file + 8), file[20], &out->created);
    decode_time(get32(file + 12), file[21], &out->modified);
    decode_time(get32(file + 16), 0, &out->accessed);

    *count = secondary + 1;

    return FS_OK;
}

static fs_status exfat_dir_read(fs_dir *d, fs_entry *entry)
{
    for(;;)
    {
        uint8_t  *e;
        fs_status status = dir_entry(d, d->index, &e);

        if(status == FS_END) names_listed_all(d);

        if(status != FS_OK) return status;

        if(e[0] == TYPE_END)
        {
            names_listed_all(d);
            return FS_END;
        }

        if(e[0] != TYPE_FILE)
        {
            d->index++;
            continue;
        }

        uint32_t count;

        status = read_set(d, d->index, entry, &count);

        if(status == FS_CORRUPT)
        {
            d->index++;
            continue;
        }

        if(status != FS_OK) return status;

        d->index += count;
        entry->parent = directory_id(d->volume, d->data.first, d->data.contiguous, d->data.size);

        if(!d->names) return fs_alias_give(&d->aliases, &d->volume->common.device, entry, entry->name);

        bool hidden;

        if((status = names_give_listed(d, entry, &hidden)) != FS_OK || !hidden) return status;
    }
}

static fs_status exfat_root(fs_volume *volume, fs_entry *entry)
{
    exfat_volume *v = (exfat_volume *)volume;

    base_memset(entry, 0, sizeof(*entry));
    entry->attributes = FS_ATTR_DIRECTORY;
    entry->id         = v->root_cluster;

    return FS_OK;
}

static fs_status exfat_file_open(fs_volume *volume, const fs_entry *entry, fs_file **file)
{
    exfat_volume *v = (exfat_volume *)volume;

    if(entry->attributes & FS_ATTR_DIRECTORY) return FS_IS_DIRECTORY;

    stream_info info;
    fs_status   status = load_stream(v, entry, &info);

    if(status != FS_OK) return status;

    fs_file *f = allocate(v, sizeof(*f));

    if(!f) return FS_NO_MEMORY;

    base_memset(f, 0, sizeof(*f));
    f->volume        = v;
    f->valid         = info.valid < info.size ? info.valid : info.size;
    f->parent        = entry->parent;
    f->position      = (uint32_t)entry->position;
    f->sector_number = UINT64_MAX;
    f->sector        = allocate(v, v->bytes_per_sector);
    chain_start(&f->data, info.id, info.size);

    if(!f->sector)
    {
        release(v, f);
        return FS_NO_MEMORY;
    }

    *file = f;

    return FS_OK;
}

static fs_status exfat_file_read(fs_file *f, uint64_t offset, void *buffer, size_t length, size_t *done)
{
    *done = 0;

    if(offset >= f->data.size) return FS_OK;

    if(length > f->data.size - offset) length = (size_t)(f->data.size - offset);

    fs_status status = chain_read(f->volume, &f->data, f->valid, f->sector, &f->sector_number, offset, buffer, length);

    if(status == FS_OK) *done = length;

    return status;
}

#ifndef FS_READ_ONLY_BUILD
static fs_status update_file_entry(fs_file *f);

/**
 * Writes the entry set of a file that changed: its stream extension's sizes and clusters, its modification time and
 * archive mark, and the set's checksum.
 */
static fs_status exfat_file_commit(fs_file *f)
{
    if(!f->changed) return FS_OK;

    fs_status status = update_file_entry(f);

    // Until it changes again, closing it has nothing to write.
    if(status == FS_OK) f->changed = false;

    return status;
}
#endif

static void exfat_file_close(fs_file *f)
{
#ifndef FS_READ_ONLY_BUILD
    exfat_file_commit(f);
#endif

    release(f->volume, f->sector);
    release(f->volume, f);
}

/** Counts the clear bits of the allocation bitmap. */
static fs_status count_free(exfat_volume *v)
{
    if(v->free_count >= 0) return FS_OK;

    chain    bitmap;
    uint64_t number = UINT64_MAX, free = 0;
    uint8_t *sector = allocate(v, v->bytes_per_sector);
    uint8_t  bytes[64];

    if(!sector) return FS_NO_MEMORY;

    chain_start(&bitmap, v->bitmap_cluster, v->bitmap_length);

    fs_status status = FS_OK;

    for(uint32_t c = 0; c < v->clusters && status == FS_OK; c += 8 * sizeof(bytes))
    {
        uint32_t span = v->clusters - c < 8 * sizeof(bytes) ? v->clusters - c : 8 * sizeof(bytes);

        status = chain_read(v, &bitmap, v->bitmap_length, sector, &number, c / 8, bytes, (span + 7) / 8);

        for(uint32_t i = 0; i < span && status == FS_OK; i++)
            if(!(bytes[i / 8] & (1 << (i % 8)))) free++;
    }

    release(v, sector);

    if(status == FS_OK) v->free_count = (int64_t)free;

    return status;
}

static fs_status exfat_info(fs_volume *volume, fs_volume_info *info)
{
    exfat_volume *v = (exfat_volume *)volume;

    base_memset(info, 0, sizeof(*info));
    base_strlcpy(info->type, "exFAT", sizeof(info->type));
    base_strlcpy(info->label, v->label, sizeof(info->label));
    info->serial       = v->serial;
    info->cluster_size = v->cluster_size;
    info->clusters     = v->clusters;

    fs_status status = count_free(v);

    if(status == FS_OK) info->free_clusters = (uint64_t)v->free_count;

    return status;
}

/** Loads the up-case table, checking its checksum. Runs of 0xFFFF and a count stand for characters that map to
 * themselves. */
static fs_status load_upcase(exfat_volume *v, uint32_t first, uint64_t length, uint32_t expected)
{
    if(length < 2 || length > 0x20000 || length % 2) return FS_CORRUPT;

    uint8_t *table  = allocate(v, (size_t)length);
    uint8_t *sector = allocate(v, v->bytes_per_sector);
    chain    c;
    uint64_t number = UINT64_MAX;

    v->upcase = allocate(v, 0x10000 * sizeof(uint16_t));

    if(!table || !sector || !v->upcase)
    {
        release(v, table);
        release(v, sector);
        return FS_NO_MEMORY;
    }

    chain_start(&c, first, length);

    fs_status status = chain_read(v, &c, length, sector, &number, 0, table, (size_t)length);

    release(v, sector);

    uint32_t checksum = 0;

    for(uint64_t i = 0; i < length && status == FS_OK; i++)
        checksum = ((checksum & 1) ? 0x80000000u : 0) + (checksum >> 1) + table[i];

    if(status == FS_OK && checksum != expected) status = FS_CORRUPT;

    for(uint32_t i = 0; i < 0x10000; i++) v->upcase[i] = (uint16_t)i;

    for(uint64_t i = 0, character = 0; status == FS_OK && i < length && character < 0x10000; i += 2)
    {
        uint16_t value = get16(table + i);

        if(value == 0xFFFF && i + 2 < length)
        {
            i += 2;
            character += get16(table + i);
        }
        else
            v->upcase[character++] = value;
    }

    release(v, table);

    return status;
}

/** Finds the allocation bitmap, the up-case table and the label in the root directory. */
static fs_status read_root_entries(exfat_volume *v)
{
    fs_dir   *d;
    fs_status status         = open_dir(v, v->root_cluster, 0, &d);
    uint32_t  upcase_cluster = 0, upcase_checksum = 0;
    uint64_t  upcase_length = 0;

    if(status != FS_OK) return status;

    for(uint32_t i = 0;; i++)
    {
        uint8_t *e;

        if((status = dir_entry(d, i, &e)) != FS_OK || e[0] == TYPE_END) break;

        // With two FATs, bit 0 of the bitmap flags tells which FAT the bitmap belongs to; the first FAT is used.
        if(e[0] == TYPE_BITMAP && !(e[1] & 1) && !v->bitmap_cluster)
        {
            v->bitmap_cluster = get32(e + 20);
            v->bitmap_length  = get64(e + 24);
        }
        else if(e[0] == TYPE_UPCASE && !upcase_cluster)
        {
            upcase_checksum = get32(e + 4);
            upcase_cluster  = get32(e + 20);
            upcase_length   = get64(e + 24);
        }
        else if(e[0] == TYPE_LABEL && e[1] <= 11)
        {
            uint16_t units[11];

            for(uint32_t c = 0; c < e[1]; c++) units[c] = get16(e + 2 + 2 * c);

            if(nls_utf16_to_utf8(units, e[1], v->label, sizeof(v->label)) == (size_t)-1) v->label[0] = '\0';
        }
    }

    exfat_dir_close(d);

    if(status != FS_OK && status != FS_END) return status;

    if(!valid_cluster(v, v->bitmap_cluster) || v->bitmap_length < (v->clusters + 7) / 8 ||
       !valid_cluster(v, upcase_cluster))
        return FS_CORRUPT;

    return load_upcase(v, upcase_cluster, upcase_length, upcase_checksum);
}

/** Checks the boot checksum sector against the first eleven sectors of the main boot region. */
static bool boot_checksum_valid(const uint8_t *region, uint32_t bytes_per_sector)
{
    uint32_t checksum = 0;

    for(uint32_t i = 0; i < 11 * bytes_per_sector; i++)
    {
        if(i == 106 || i == 107 || i == 112) continue;

        checksum = ((checksum & 1) ? 0x80000000u : 0) + (checksum >> 1) + region[i];
    }

    for(uint32_t i = 0; i < bytes_per_sector; i += 4)
        if(get32(region + 11 * bytes_per_sector + i) != checksum) return false;

    return true;
}

static void exfat_unmount(fs_volume *volume)
{
    exfat_volume *v = (exfat_volume *)volume;

#ifndef FS_READ_ONLY_BUILD
    // Nothing is left to write after an operation; one that failed halfway may have left its last changes.
    if(v->fat_cache && v->bitmap_cache) table_sync(v);
#endif

    release(v, v->upcase);
    release(v, v->fat_cache);
    release(v, v->bitmap_cache);
    release(v, v);
}

/** Mounts from the boot region at sector @p base: 0 for the main one, 12 for its backup. */
static fs_status mount_at(const fs_device *device, fs_volume **volume, uint64_t base)
{
    uint8_t *boot = device->allocate(device->sector_size > 512 ? device->sector_size : 512);

    if(!boot) return FS_NO_MEMORY;

    if(!device->read(device->context, base, 1, boot))
    {
        device->free(boot);
        return FS_IO_ERROR;
    }

    bool zero = true;

    for(uint32_t i = 11; i < 64; i++) zero = zero && !boot[i];

    uint32_t bps_shift = boot[108], spc_shift = boot[109];

    bool plausible = !base_memcmp(boot + 3, "EXFAT   ", 8) && zero && boot[510] == 0x55 && boot[511] == 0xAA &&
                     bps_shift >= 9 && bps_shift <= 12 && spc_shift <= 25 - bps_shift &&
                     (boot[110] == 1 || boot[110] == 2) && (1u << bps_shift) >= device->sector_size &&
                     (1u << bps_shift) % device->sector_size == 0 &&
                     (!base || (1u << bps_shift) == device->sector_size);

    if(!plausible)
    {
        device->free(boot);
        return FS_NOT_FS;
    }

    exfat_volume *v = device->allocate(sizeof(*v));

    if(!v)
    {
        device->free(boot);
        return FS_NO_MEMORY;
    }

    base_memset(v, 0, sizeof(*v));
    v->common.driver = &fs_exfat_driver;
    v->common.device = *device;

    // Short names are read in code page 437 when the device gives none.
    if(!v->common.device.codepage) v->common.device.codepage = nls_codepage_find(437);

    // From the backup boot region, nothing is written until the main one is repaired.
    if(base) v->common.device.read_only = true;

    v->bytes_per_sector    = 1u << bps_shift;
    v->device_per_sector   = v->bytes_per_sector / device->sector_size;
    v->sectors_per_cluster = 1u << spc_shift;
    v->cluster_size        = v->bytes_per_sector << spc_shift;

    uint64_t length      = get64(boot + 72);
    uint32_t fat_offset  = get32(boot + 80);
    uint32_t fat_length  = get32(boot + 84);
    uint32_t heap_offset = get32(boot + 88);
    uint32_t fats        = boot[110];

    v->clusters      = get32(boot + 92);
    v->root_cluster  = get32(boot + 96);
    v->serial        = get32(boot + 100);
    v->fat_start     = fat_offset + ((boot[106] & 1) && fats == 2 ? fat_length : 0);
    v->heap_start    = heap_offset;
    v->free_count    = -1;
    v->fat_cached    = UINT64_MAX;
    v->bitmap_cached = UINT64_MAX;
    v->fats          = fats;
    v->next_free     = 2;
    v->dirty         = (boot[106] & 2) != 0;

    device->free(boot);

    bool layout = fat_offset >= 24 && heap_offset >= fat_offset + (uint64_t)fat_length * fats &&
                  (uint64_t)fat_length * v->bytes_per_sector >= ((uint64_t)v->clusters + 2) * 4 &&
                  v->clusters <= 0xFFFFFFF5 && heap_offset + (uint64_t)v->clusters * v->sectors_per_cluster <= length &&
                  length * v->device_per_sector <= device->sectors && valid_cluster(v, v->root_cluster);

    if(!layout)
    {
        release(v, v);
        return FS_NOT_FS;
    }

    // The boot region: twelve sectors, the last holding the checksum of the others.
    uint8_t  *region = allocate(v, 12 * v->bytes_per_sector);
    fs_status status = FS_OK;

    if(!region || !(v->fat_cache = allocate(v, v->bytes_per_sector)))
        status = FS_NO_MEMORY;
    else if(!read_sectors(v, base, 12, region))
        status = FS_IO_ERROR;
    else if(!boot_checksum_valid(region, v->bytes_per_sector))
        status = FS_CORRUPT;

    release(v, region);

    if(status == FS_OK) status = read_root_entries(v);

    if(status == FS_OK)
    {
        chain_start(&v->bitmap, v->bitmap_cluster, v->bitmap_length);

        if(!(v->bitmap_cache = allocate(v, v->bytes_per_sector))) status = FS_NO_MEMORY;
    }

    if(status != FS_OK)
    {
        exfat_unmount(&v->common);
        return status;
    }

    *volume = &v->common;

    return FS_OK;
}

static fs_status exfat_mount(const fs_device *device, fs_volume **volume)
{
    fs_status status = mount_at(device, volume, 0);

    // A main boot region that is damaged, or was cut short as it was written: the backup one, twelve sectors on.
    if((status == FS_NOT_FS || status == FS_CORRUPT) && mount_at(device, volume, 12) == FS_OK) return FS_OK;

    return status;
}

// Writing.

#ifndef FS_READ_ONLY_BUILD
/** Only volumes with one FAT are written; TexFAT volumes with two are read only. */
static bool writable(const exfat_volume *v) { return !v->common.device.read_only && v->fats == 1; }

/** Sets VolumeDirty before the first change; flush clears it. The flags are outside the boot checksum. */
static fs_status begin_change(exfat_volume *v)
{
    if(!writable(v)) return FS_READ_ONLY;

    if(v->dirty) return FS_OK;

    uint8_t *boot = allocate(v, v->bytes_per_sector);

    if(!boot) return FS_NO_MEMORY;

    fs_status status = FS_IO_ERROR;

    if(read_sectors(v, 0, 1, boot))
    {
        boot[106] |= 0x02;

        if(write_sectors(v, 0, 1, boot)) status = FS_OK;
    }

    release(v, boot);

    if(status == FS_OK) v->dirty = true;

    return status;
}

static fs_status fat_set(exfat_volume *v, uint32_t cluster, uint32_t value)
{
    uint32_t  old;
    fs_status status = fat_get(v, cluster, &old);

    if(status != FS_OK) return status;

    put32(v->fat_cache + (uint64_t)cluster * 4 % v->bytes_per_sector, value);
    v->fat_dirty = true;

    return FS_OK;
}

/** Points @p byte at the byte of the allocation bitmap that holds @p cluster's bit, loaded in the bitmap cache. */
static fs_status bitmap_byte(exfat_volume *v, uint32_t cluster, uint8_t **byte, uint8_t *bit)
{
    uint64_t  offset = (uint64_t)(cluster - 2) / 8;
    uint32_t  holder;
    fs_status status = chain_cluster(v, &v->bitmap, (uint32_t)(offset / v->cluster_size), &holder);

    if(status != FS_OK) return status == FS_END ? FS_CORRUPT : status;

    uint64_t sector = cluster_sector(v, holder) + offset % v->cluster_size / v->bytes_per_sector;

    if(sector != v->bitmap_cached)
    {
        if(!cache_sync(v, v->bitmap_cache, v->bitmap_cached, &v->bitmap_dirty)) return FS_IO_ERROR;

        if(!read_sectors(v, sector, 1, v->bitmap_cache))
        {
            v->bitmap_cached = UINT64_MAX;
            return FS_IO_ERROR;
        }

        v->bitmap_cached = sector;
    }

    *byte = v->bitmap_cache + offset % v->bytes_per_sector;
    *bit  = (uint8_t)(1 << ((cluster - 2) % 8));

    return FS_OK;
}

static fs_status bitmap_get(exfat_volume *v, uint32_t cluster, bool *used)
{
    uint8_t  *byte, bit;
    fs_status status = bitmap_byte(v, cluster, &byte, &bit);

    if(status == FS_OK) *used = (*byte & bit) != 0;

    return status;
}

static fs_status bitmap_set(exfat_volume *v, uint32_t cluster, bool used)
{
    uint8_t  *byte, bit;
    fs_status status = bitmap_byte(v, cluster, &byte, &bit);

    if(status != FS_OK) return status;

    if(((*byte & bit) != 0) == used) return FS_OK;

    *byte           = used ? (uint8_t)(*byte | bit) : (uint8_t)(*byte & ~bit);
    v->bitmap_dirty = true;

    if(v->free_count >= 0) v->free_count += used ? -1 : 1;

    return FS_OK;
}

/** Finds a free cluster, looking from @p from on and wrapping around. */
static fs_status find_free(exfat_volume *v, uint32_t from, uint32_t *cluster)
{
    if(!valid_cluster(v, from)) from = 2;

    for(uint32_t tried = 0, c = from; tried < v->clusters; tried++, c = c == v->clusters + 1 ? 2 : c + 1)
    {
        uint8_t  *byte, bit;
        fs_status status = bitmap_byte(v, c, &byte, &bit);

        if(status != FS_OK) return status;

        if(!(*byte & bit))
        {
            *cluster = c;
            return FS_OK;
        }

        // A full byte skips its other clusters.
        if(bit == 1 && *byte == 0xFF && c + 7 <= v->clusters + 1)
        {
            c += 7;
            tried += 7;
        }
    }

    return FS_NO_SPACE;
}

static uint32_t clusters_for(const exfat_volume *v, uint64_t size)
{ return (uint32_t)((size + v->cluster_size - 1) / v->cluster_size); }

/**
 * Grows a chain of @p *have clusters to @p want. The chain stays contiguous while the clusters after it are free;
 * when it cannot, its clusters so far go into the FAT. @p *have follows the clusters added, also on failure.
 */
static fs_status chain_grow(exfat_volume *v, chain *c, uint32_t *have, uint32_t want)
{
    uint32_t  last   = 0;
    fs_status status = FS_OK;

    if(*have && (status = chain_cluster(v, c, *have - 1, &last)) != FS_OK)
        return status == FS_END ? FS_CORRUPT : status;

    while(*have < want)
    {
        uint32_t next = 0;
        bool     used = true;

        if(last && valid_cluster(v, last + 1) && (status = bitmap_get(v, last + 1, &used)) != FS_OK) break;

        if(last && !used)
            next = last + 1;
        else if((status = find_free(v, last ? last + 1 : v->next_free, &next)) != FS_OK)
            break;

        if((status = bitmap_set(v, next, true)) != FS_OK) break;

        if(!*have)
        {
            c->first      = next;
            c->contiguous = true;
        }
        else if(c->contiguous && next != last + 1)
        {
            for(uint32_t i = 0; i + 1 < *have && status == FS_OK; i++)
                status = fat_set(v, c->first + i, c->first + i + 1);

            c->contiguous = false;
        }

        if(status == FS_OK && !c->contiguous)
        {
            if(*have) status = fat_set(v, last, next);
            if(status == FS_OK) status = fat_set(v, next, 0xFFFFFFFF);
        }

        if(status != FS_OK)
        {
            bitmap_set(v, next, false);
            break;
        }

        last         = next;
        v->next_free = next + 1;
        (*have)++;
    }

    c->index   = 0;
    c->cluster = 0;

    return status;
}

/** Frees the clusters of a chain of @p have clusters from cluster number @p keep on. */
static fs_status chain_shrink(exfat_volume *v, chain *c, uint32_t have, uint32_t keep)
{
    fs_status status = FS_OK;

    if(keep >= have) return FS_OK;

    if(c->contiguous)
        for(uint32_t i = keep; i < have && status == FS_OK; i++) status = bitmap_set(v, c->first + i, false);
    else
    {
        uint32_t cluster;

        if(keep)
        {
            uint32_t previous;

            if((status = chain_cluster(v, c, keep - 1, &previous)) != FS_OK) return status;
            if((status = fat_get(v, previous, &cluster)) != FS_OK) return status;
            if((status = fat_set(v, previous, 0xFFFFFFFF)) != FS_OK) return status;
        }
        else
            cluster = c->first;

        for(uint32_t i = keep; i < have && valid_cluster(v, cluster) && status == FS_OK; i++)
        {
            uint32_t next;

            if((status = fat_get(v, cluster, &next)) != FS_OK) break;
            if((status = bitmap_set(v, cluster, false)) != FS_OK) break;

            status  = fat_set(v, cluster, 0);
            cluster = next;
        }
    }

    if(!keep)
    {
        c->first      = 0;
        c->contiguous = false;
    }

    c->index   = 0;
    c->cluster = 0;

    return status;
}

/** Writes @p length bytes, or zeros when @p data is NULL, into a chain that has the clusters for them. */
static fs_status chain_write(exfat_volume *v, chain *c, uint8_t *sector, uint64_t *sector_number, uint64_t offset,
                             const uint8_t *data, uint64_t length)
{
    while(length)
    {
        uint32_t  cluster;
        fs_status status = chain_cluster(v, c, (uint32_t)(offset / v->cluster_size), &cluster);

        if(status != FS_OK) return status == FS_END ? FS_CORRUPT : status;

        uint32_t within = (uint32_t)(offset % v->cluster_size);
        uint64_t first  = cluster_sector(v, cluster) + within / v->bytes_per_sector;
        uint32_t at     = within % v->bytes_per_sector;
        uint64_t part   = data ? chain_run(v, c, cluster, within, length) : v->cluster_size - within;

        if(part > length) part = length;

        if(!at && part >= v->bytes_per_sector && data)
        {
            uint32_t count = (uint32_t)(part / v->bytes_per_sector);

            if(!write_sectors(v, first, count, data)) return FS_IO_ERROR;

            if(*sector_number >= first && *sector_number < first + count) *sector_number = UINT64_MAX;

            part = (uint64_t)count * v->bytes_per_sector;
        }
        else
        {
            if(part > v->bytes_per_sector - at) part = v->bytes_per_sector - at;

            // Whole sectors of zeros need no reading.
            if(*sector_number != first && (data || part < v->bytes_per_sector) && !read_sectors(v, first, 1, sector))
            {
                *sector_number = UINT64_MAX;
                return FS_IO_ERROR;
            }

            if(data)
                base_memcpy(sector + at, data, (size_t)part);
            else
                base_memset(sector + at, 0, (size_t)part);

            if(!write_sectors(v, first, 1, sector))
            {
                *sector_number = UINT64_MAX;
                return FS_IO_ERROR;
            }

            *sector_number = first;
        }

        if(data) data += part;

        offset += part;
        length -= part;
    }

    return FS_OK;
}

static fs_status zero_cluster(exfat_volume *v, uint32_t cluster)
{
    chain    c      = {cluster, true, 0, 0, 0};
    uint64_t number = UINT64_MAX;
    uint8_t *sector = allocate(v, v->bytes_per_sector);

    if(!sector) return FS_NO_MEMORY;

    fs_status status = chain_write(v, &c, sector, &number, 0, NULL, v->cluster_size);

    release(v, sector);

    return status;
}

static fs_status dir_store(fs_dir *d)
{ return write_sectors(d->volume, d->sector_number, 1, d->sector) ? FS_OK : FS_IO_ERROR; }

/** The entries of a set: the file entry, the stream extension and up to 17 name entries. */
typedef struct
{
    uint8_t  e[19][ENTRY_SIZE];
    uint32_t count;
} entry_set;

static fs_status load_set(exfat_volume *v, uint64_t directory, uint32_t index, entry_set *set)
{
    fs_dir   *d;
    uint8_t  *e;
    fs_status status = open_dir(v, directory, 0, &d);

    if(status != FS_OK) return status;

    set->count = 0;

    for(uint32_t i = 0; status == FS_OK && (i == 0 || i < set->count); i++)
    {
        if((status = dir_entry(d, index + i, &e)) != FS_OK) break;

        if(i == 0)
        {
            if(e[0] != TYPE_FILE || e[1] < 2 || e[1] > 18)
            {
                status = FS_CORRUPT;
                break;
            }

            set->count = e[1] + 1u;
        }

        base_memcpy(set->e[i], e, ENTRY_SIZE);
    }

    exfat_dir_close(d);

    return status == FS_END ? FS_CORRUPT : status;
}

/** Writes a set at @p index of a directory, with its checksum. */
static fs_status write_set(exfat_volume *v, uint64_t directory, uint32_t index, entry_set *set)
{
    uint16_t checksum = entry_checksum(0, set->e[0], true);

    for(uint32_t i = 1; i < set->count; i++) checksum = entry_checksum(checksum, set->e[i], false);

    put16(set->e[0] + 2, checksum);

    fs_dir   *d;
    uint8_t  *e;
    fs_status status = open_dir(v, directory, 0, &d);

    if(status != FS_OK) return status;

    for(uint32_t i = 0; status == FS_OK && i < set->count; i++)
        if((status = dir_entry(d, index + i, &e)) == FS_OK)
        {
            base_memcpy(e, set->e[i], ENTRY_SIZE);
            status = dir_store(d);
        }
    exfat_dir_close(d);

    return status == FS_END ? FS_CORRUPT : status;
}

/** Marks the entries of a set unused. */
static fs_status delete_set(exfat_volume *v, uint64_t directory, uint32_t index, uint32_t count)
{
    fs_dir   *d;
    uint8_t  *e;
    fs_status status = open_dir(v, directory, 0, &d);

    if(status != FS_OK) return status;

    for(uint32_t i = 0; status == FS_OK && i < count; i++)
        if((status = dir_entry(d, index + i, &e)) == FS_OK)
        {
            e[0] &= (uint8_t)~TYPE_IN_USE;
            status = dir_store(d);
        }

    exfat_dir_close(d);

    return status;
}

static void encode_time(const fs_time *t, uint8_t *stamp, uint8_t *increment)
{
    uint32_t value = 0;

    if(t->year >= 1980)
        value = (uint32_t)(t->year - 1980) << 25 | (uint32_t)t->month << 21 | (uint32_t)t->day << 16 |
                (uint32_t)t->hour << 11 | (uint32_t)t->minute << 5 | t->second / 2u;

    put32(stamp, value);

    if(increment) *increment = (uint8_t)(value ? (t->second & 1) * 100 + t->hundredths : 0);
}

static void now(exfat_volume *v, fs_time *t)
{
    base_memset(t, 0, sizeof(*t));

    if(v->common.device.now) v->common.device.now(t);
}

/**
 * Checks a new name and converts it to UTF-16: trailing dots and spaces go, control characters and "*\/:<>?\| are
 * refused, and so are empty names, "." and "..".
 */
static fs_status name_units(const char *name, char *clean, size_t size, uint16_t *units, uint32_t *count)
{
    size_t length = base_strlen(name);

    while(length && (name[length - 1] == '.' || name[length - 1] == ' ')) length--;

    if(!length || length >= size) return FS_NAME_INVALID;

    for(size_t i = 0; i < length; i++)
        if((uint8_t)name[i] < 0x20 || base_strchr("\"*/:<>?\\|", name[i])) return FS_NAME_INVALID;

    base_memcpy(clean, name, length);
    clean[length] = '\0';

    size_t n = nls_utf8_to_utf16(clean, units, 255);

    if(n == (size_t)-1 || n == 0) return FS_NAME_INVALID;

    *count = (uint32_t)n;

    return FS_OK;
}

/** The name hash of the stream extension entry, over the up-cased name. */
static uint16_t name_hash(const exfat_volume *v, const uint16_t *units, uint32_t count)
{
    uint16_t hash = 0;

    for(uint32_t i = 0; i < count; i++)
    {
        uint16_t c = v->upcase[units[i]];

        hash = (uint16_t)(((hash & 1) ? 0x8000 : 0) + (hash >> 1) + (c & 0xFF));
        hash = (uint16_t)(((hash & 1) ? 0x8000 : 0) + (hash >> 1) + (c >> 8));
    }

    return hash;
}

/** Puts a name into a set whose file and stream extension entries are filled, and sets the entry count. */
static void set_name(const exfat_volume *v, entry_set *set, const uint16_t *units, uint32_t count)
{
    uint32_t names = (count + 14) / 15;

    set->count   = 2 + names;
    set->e[0][1] = (uint8_t)(1 + names);
    set->e[1][3] = (uint8_t)count;
    put16(set->e[1] + 4, name_hash(v, units, count));

    for(uint32_t n = 0; n < names; n++)
    {
        uint8_t *e = set->e[2 + n];

        base_memset(e, 0, ENTRY_SIZE);
        e[0] = TYPE_FILE_NAME;

        for(uint32_t c = 0; c < 15 && n * 15 + c < count; c++) put16(e + 2 + 2 * c, units[n * 15 + c]);
    }
}

/** Fills the stream extension entry of a set from a chain. */
static void set_stream(uint8_t *e, const chain *c, uint64_t valid)
{
    e[1] = 0x01 | (c->first && c->contiguous ? FLAG_NO_FAT_CHAIN : 0);
    put64(e + 8, valid);
    put32(e + 20, c->first);
    put64(e + 24, c->size);
}

/** Grows a directory by a cluster of unused entries, and records its new size in its own entry. */
static fs_status grow_directory(exfat_volume *v, const fs_entry *directory, stream_info *info)
{
    chain    c;
    uint32_t have = 0;

    chain_start(&c, info->id, info->size);

    if(info->size)
        have = clusters_for(v, info->size);
    else
    {
        // The root directory: as long as its chain.
        uint32_t cluster;

        while(chain_cluster(v, &c, have, &cluster) == FS_OK)
            if(++have > v->clusters) return FS_CORRUPT;
    }

    uint32_t  before = have;
    fs_status status = chain_grow(v, &c, &have, have + 1);
    uint32_t  added;

    if(status == FS_OK && (status = chain_cluster(v, &c, before, &added)) == FS_OK) status = zero_cluster(v, added);

    if(status != FS_OK)
    {
        chain_shrink(v, &c, have, before);
        return status;
    }

    info->id = c.first | (c.contiguous ? CONTIGUOUS_ID : 0);

    if(!directory->parent) return FS_OK;

    entry_set set;

    c.size     = (uint64_t)have * v->cluster_size;
    info->size = info->valid = c.size;

    if((status = load_set(v, directory->parent, (uint32_t)directory->position, &set)) != FS_OK) return status;

    set_stream(set.e[1], &c, c.size);

    return write_set(v, directory->parent, (uint32_t)directory->position, &set);
}

/** Finds @p count unused entries in a row in a directory, growing it when it is full. */
static fs_status find_free_run(exfat_volume *v, const fs_entry *directory, stream_info *info, uint32_t count,
                               uint32_t *index)
{
    fs_dir   *d;
    fs_status status = open_dir(v, info->id, info->size, &d);
    uint32_t  run    = 0;

    if(status != FS_OK) return status;

    for(uint32_t i = 0;; i++)
    {
        uint8_t *e;

        status = dir_entry(d, i, &e);

        if(status == FS_END)
        {
            // Without the directory's own entry its size cannot be recorded, so it does not grow.
            if(!directory)
            {
                status = FS_NO_SPACE;
                break;
            }

            if((status = grow_directory(v, directory, info)) != FS_OK) break;

            chain_start(&d->data, info->id, info->size);
            d->sector_number = UINT64_MAX;
            status           = dir_entry(d, i, &e);
        }

        if(status != FS_OK) break;

        if(e[0] == TYPE_END || !(e[0] & TYPE_IN_USE))
        {
            if(++run == count)
            {
                *index = i + 1 - count;
                break;
            }
        }
        else
            run = 0;
    }

    exfat_dir_close(d);

    return status;
}

/** Fills an entry the caller gets back from a set just written. */
static void entry_from_set(const entry_set *set, const char *name, uint64_t directory, uint32_t index, fs_entry *out)
{
    base_memset(out, 0, sizeof(*out));
    base_strlcpy(out->name, name, sizeof(out->name));
    out->attributes = (uint8_t)(get16(set->e[0] + 4) & 0x37);
    out->size       = get64(set->e[1] + 24);
    out->id         = get32(set->e[1] + 20) | ((set->e[1][1] & FLAG_NO_FAT_CHAIN) ? CONTIGUOUS_ID : 0);
    out->parent     = directory;
    out->position   = index;
    decode_time(get32(set->e[0] + 8), set->e[0][20], &out->created);
    decode_time(get32(set->e[0] + 12), set->e[0][21], &out->modified);
    decode_time(get32(set->e[0] + 16), 0, &out->accessed);
}
#endif

static bool is_names_file(const char *name);

#ifndef FS_READ_ONLY_BUILD
static fs_status create_entry(exfat_volume *v, const fs_entry *directory, stream_info *info, const uint16_t *units,
                              uint32_t count, const char *clean, uint8_t attributes, fs_entry *created);
static fs_status names_added(exfat_volume *v, const fs_entry *directory, stream_info *info, const uint16_t *units,
                             uint32_t count, const char *clean, fs_entry *created);

static fs_status exfat_create(fs_volume *volume, const fs_entry *directory, const char *name, uint8_t attributes,
                              fs_entry *created)
{
    exfat_volume *v = (exfat_volume *)volume;
    char          clean[FS_NAME_MAX];
    uint16_t      units[255];
    uint32_t      count;
    stream_info   info;
    fs_entry      existing;

    if(!(directory->attributes & FS_ATTR_DIRECTORY)) return FS_NOT_DIRECTORY;

    fs_status status = name_units(name, clean, sizeof(clean), units, &count);

    if(status != FS_OK) return status;

    if((status = begin_change(v)) != FS_OK) return status;

    if(is_names_file(clean)) return FS_EXISTS;

    // Aliases count as names too, as on FAT.
    if((status = fs_lookup(volume, directory, clean, &existing)) != FS_NOT_FOUND)
        return status == FS_OK ? FS_EXISTS : status;

    if((status = load_stream(v, directory, &info)) != FS_OK) return status;

    if((status = create_entry(v, directory, &info, units, count, clean, attributes, created)) != FS_OK) return status;

    return names_added(v, directory, &info, units, count, clean, created);
}

/**
 * Writes the entry set of a new file or directory, whose name is known to be free, in a directory. @p directory may be
 * NULL when the caller does not have it; the directory then cannot grow.
 */
static fs_status create_entry(exfat_volume *v, const fs_entry *directory, stream_info *info, const uint16_t *units,
                              uint32_t count, const char *clean, uint8_t attributes, fs_entry *created)
{
    fs_status status;
    bool      folder = (attributes & FS_ATTR_DIRECTORY) != 0;
    chain     data   = {0, false, 0, 0, 0};
    uint32_t  have   = 0;
    entry_set set;
    fs_time   t;

    // A directory starts with one cluster of unused entries.
    if(folder)
    {
        if((status = chain_grow(v, &data, &have, 1)) == FS_OK) status = zero_cluster(v, data.first);

        if(status != FS_OK)
        {
            chain_shrink(v, &data, have, 0);
            return status;
        }

        data.size = v->cluster_size;
    }

    base_memset(&set, 0, sizeof(set));
    now(v, &t);
    set.e[0][0] = TYPE_FILE;
    put16(set.e[0] + 4, (attributes & 0x27) | (folder ? FS_ATTR_DIRECTORY : FS_ATTR_ARCHIVE));
    encode_time(&t, set.e[0] + 8, &set.e[0][20]);
    encode_time(&t, set.e[0] + 12, &set.e[0][21]);
    encode_time(&t, set.e[0] + 16, NULL);
    set.e[1][0] = TYPE_STREAM;
    set_stream(set.e[1], &data, data.size);
    set_name(v, &set, units, count);

    uint32_t index;

    if((status = find_free_run(v, directory, info, set.count, &index)) == FS_OK)
        status = write_set(v, info->id, index, &set);

    if(status != FS_OK)
    {
        chain_shrink(v, &data, have, 0);
        return status;
    }

    if(created)
        entry_from_set(&set, clean, directory_id(v, (uint32_t)info->id, info->id & CONTIGUOUS_ID, info->size), index,
                       created);

    return FS_OK;
}

/** True when a directory holds no files or directories. */
static fs_status directory_empty(exfat_volume *v, const fs_entry *entry, bool *empty)
{
    fs_dir   *d;
    fs_status status = exfat_dir_open(&v->common, entry, &d);

    if(status != FS_OK) return status;

    *empty = true;

    for(uint32_t i = 0;; i++)
    {
        uint8_t *e;

        if((status = dir_entry(d, i, &e)) != FS_OK || e[0] == TYPE_END) break;

        if(e[0] == TYPE_FILE)
        {
            fs_entry entry;
            uint32_t count;

            // The short name file does not count.
            if(read_set(d, i, &entry, &count) == FS_OK && is_names_file(entry.name)) continue;

            *empty = false;
            break;
        }
    }

    exfat_dir_close(d);

    return status == FS_END ? FS_OK : status;
}

static fs_status names_drop_file(exfat_volume *v, const stream_info *directory);
static void      names_removed(exfat_volume *v, uint64_t directory, const entry_set *set);
static void names_renamed(exfat_volume *v, uint64_t from, const entry_set *old, const fs_entry *to, stream_info *info,
                          const entry_set *set, fs_entry *renamed);

static fs_status exfat_remove(fs_volume *volume, const fs_entry *entry)
{
    exfat_volume *v = (exfat_volume *)volume;
    entry_set     set;
    stream_info   info;
    bool          empty = true;

    if(!entry->parent) return FS_READ_ONLY;

    fs_status status = begin_change(v);

    if(status == FS_OK && (entry->attributes & FS_ATTR_DIRECTORY)) status = directory_empty(v, entry, &empty);

    if(status == FS_OK && !empty) status = FS_NOT_EMPTY;
    if(status == FS_OK) status = load_stream(v, entry, &info);
    if(status == FS_OK && (entry->attributes & FS_ATTR_DIRECTORY)) status = names_drop_file(v, &info);
    if(status == FS_OK) status = load_set(v, entry->parent, (uint32_t)entry->position, &set);
    if(status == FS_OK) status = delete_set(v, entry->parent, (uint32_t)entry->position, set.count);
    if(status == FS_OK) names_removed(v, entry->parent, &set);

    if(status == FS_OK)
    {
        chain data;

        chain_start(&data, info.id, info.size);
        status = chain_shrink(v, &data, clusters_for(v, info.size), 0);
    }

    return status;
}

/** True when the directory whose data starts at @p target is @p directory or inside it. */
static fs_status inside(exfat_volume *v, const fs_entry *directory, uint32_t target, uint32_t depth, bool *found)
{
    stream_info info;
    fs_dir     *d;
    fs_entry    entry;
    fs_status   status = load_stream(v, directory, &info);

    if(status != FS_OK) return status;

    if((uint32_t)info.id == target || depth > 64)
    {
        *found = true;
        return FS_OK;
    }

    if((status = open_dir(v, info.id, info.size, &d)) != FS_OK) return status;
    while(!*found && (status = exfat_dir_read(d, &entry)) == FS_OK)
        if(entry.attributes & FS_ATTR_DIRECTORY) status = inside(v, &entry, target, depth + 1, found);

    exfat_dir_close(d);

    return status == FS_END ? FS_OK : status;
}

static fs_status exfat_rename(fs_volume *volume, const fs_entry *entry, const fs_entry *directory, const char *name,
                              fs_entry *renamed)
{
    exfat_volume *v = (exfat_volume *)volume;
    char          clean[FS_NAME_MAX];
    uint16_t      units[255];
    uint32_t      count;
    stream_info   info;
    fs_entry      existing;
    entry_set     old, set;

    if(!entry->parent) return FS_READ_ONLY;

    if(!(directory->attributes & FS_ATTR_DIRECTORY)) return FS_NOT_DIRECTORY;

    fs_status status = name_units(name, clean, sizeof(clean), units, &count);

    if(status == FS_OK && is_names_file(clean)) status = FS_EXISTS;
    if(status == FS_OK) status = begin_change(v);
    if(status == FS_OK) status = load_stream(v, directory, &info);

    if(status != FS_OK) return status;

    // Another entry may have the name; the entry itself may, when only the case changes.
    if((status = fs_lookup(volume, directory, clean, &existing)) == FS_OK &&
       ((uint32_t)existing.parent != (uint32_t)entry->parent || existing.position != entry->position))
        return FS_EXISTS;

    if(status != FS_OK && status != FS_NOT_FOUND) return status;

    // A directory cannot go inside itself.
    if(entry->attributes & FS_ATTR_DIRECTORY)
    {
        bool found = false;

        if((status = inside(v, entry, (uint32_t)info.id, 0, &found)) != FS_OK) return status;

        if(found) return FS_NAME_INVALID;
    }

    if((status = load_set(v, entry->parent, (uint32_t)entry->position, &old)) != FS_OK) return status;

    set = old;
    set_name(v, &set, units, count);

    if((status = delete_set(v, entry->parent, (uint32_t)entry->position, old.count)) != FS_OK) return status;

    uint32_t index;

    if((status = find_free_run(v, directory, &info, set.count, &index)) == FS_OK)
        status = write_set(v, info.id, index, &set);

    // Put the old entries back when the new ones could not be written.
    if(status != FS_OK)
    {
        write_set(v, entry->parent, (uint32_t)entry->position, &old);
        return status;
    }

    fs_entry made;

    entry_from_set(&set, clean, directory_id(v, (uint32_t)info.id, info.id & CONTIGUOUS_ID, info.size), index, &made);
    names_renamed(v, entry->parent, &old, directory, &info, &set, &made);

    if(renamed) *renamed = made;

    return FS_OK;
}

static fs_status exfat_set_attributes(fs_volume *volume, const fs_entry *entry, uint8_t attributes)
{
    exfat_volume *v = (exfat_volume *)volume;
    entry_set     set;

    if(!entry->parent) return FS_UNSUPPORTED;

    fs_status status = begin_change(v);

    if(status == FS_OK) status = load_set(v, entry->parent, (uint32_t)entry->position, &set);

    if(status != FS_OK) return status;

    uint16_t old = get16(set.e[0] + 4);

    put16(set.e[0] + 4, (old & ~0x27u) | (attributes & 0x27));

    return write_set(v, entry->parent, (uint32_t)entry->position, &set);
}

static fs_status exfat_set_times(fs_volume *volume, const fs_entry *entry, const fs_time *created,
                                 const fs_time *modified, const fs_time *accessed)
{
    exfat_volume *v = (exfat_volume *)volume;
    entry_set     set;

    if(!entry->parent) return FS_UNSUPPORTED;

    fs_status status = begin_change(v);

    if(status == FS_OK) status = load_set(v, entry->parent, (uint32_t)entry->position, &set);

    if(status != FS_OK) return status;

    // The UTC offsets go: these times are local.
    if(created)
    {
        encode_time(created, set.e[0] + 8, &set.e[0][20]);
        set.e[0][22] = 0;
    }

    if(modified)
    {
        encode_time(modified, set.e[0] + 12, &set.e[0][21]);
        set.e[0][23] = 0;
    }

    if(accessed)
    {
        encode_time(accessed, set.e[0] + 16, NULL);
        set.e[0][24] = 0;
    }

    return write_set(v, entry->parent, (uint32_t)entry->position, &set);
}

static fs_status exfat_file_write(fs_file *f, uint64_t offset, const void *buffer, size_t length, size_t *done)
{
    exfat_volume *v = f->volume;

    *done = 0;

    fs_status status = begin_change(v);

    if(status != FS_OK || !length) return status;

    if(offset + length < offset) return FS_NO_SPACE;

    uint64_t end         = offset + length;
    uint32_t have        = clusters_for(v, f->data.size);
    bool     short_write = false;

    // As many clusters as can be had; a full volume makes a short write.
    if(clusters_for(v, end) > have)
    {
        status     = chain_grow(v, &f->data, &have, clusters_for(v, end));
        f->changed = true;

        if(status != FS_OK && status != FS_NO_SPACE) return status;

        uint64_t room = (uint64_t)have * v->cluster_size;

        if(room <= offset) return FS_NO_SPACE;

        if(end > room)
        {
            end         = room;
            length      = (size_t)(room - offset);
            short_write = true;
        }
    }

    // What lies between the valid data and the write becomes zeros on disk.
    if(offset > f->valid &&
       (status = chain_write(v, &f->data, f->sector, &f->sector_number, f->valid, NULL, offset - f->valid)) != FS_OK)
        return status;

    if((status = chain_write(v, &f->data, f->sector, &f->sector_number, offset, buffer, length)) != FS_OK)
        return status;

    if(end > f->valid) f->valid = end;
    if(end > f->data.size) f->data.size = end;

    f->changed = true;
    *done      = length;
    return short_write ? FS_NO_SPACE : FS_OK;
}

static fs_status exfat_file_truncate(fs_file *f, uint64_t size)
{
    exfat_volume *v = f->volume;

    fs_status status = begin_change(v);

    if(status != FS_OK) return status;

    uint32_t have = clusters_for(v, f->data.size), want = clusters_for(v, size);

    // Growing keeps the valid data length: the new part reads as zeros.
    if(want > have)
    {
        uint32_t before = have;

        if((status = chain_grow(v, &f->data, &have, want)) != FS_OK)
        {
            chain_shrink(v, &f->data, have, before);
            return status;
        }
    }
    else if((status = chain_shrink(v, &f->data, have, want)) != FS_OK)
        return status;

    f->changed = true;

    f->data.size = size;

    if(f->valid > size) f->valid = size;

    return FS_OK;
}

/** Writes back the size, the clusters and the modification time of a file that changed. */
static fs_status update_file_entry(fs_file *f)
{
    entry_set set;
    fs_time   t;
    fs_status status = load_set(f->volume, f->parent, f->position, &set);

    if(status != FS_OK) return status;

    now(f->volume, &t);
    set_stream(set.e[1], &f->data, f->valid);
    encode_time(&t, set.e[0] + 12, &set.e[0][21]);
    encode_time(&t, set.e[0] + 16, NULL);
    set.e[0][23] = set.e[0][24] = 0;
    put16(set.e[0] + 4, get16(set.e[0] + 4) | FS_ATTR_ARCHIVE);

    return write_set(f->volume, f->parent, f->position, &set);
}

static fs_status exfat_set_label(fs_volume *volume, const char *label)
{
    exfat_volume *v = (exfat_volume *)volume;
    uint16_t      units[12];
    size_t        count = nls_utf8_to_utf16(label, units, 12);

    if(count == (size_t)-1 || count > 11) return FS_NAME_INVALID;

    for(size_t i = 0; i < count; i++)
        if(units[i] < 0x20) return FS_NAME_INVALID;

    fs_status status = begin_change(v);

    if(status != FS_OK) return status;

    // The label entry of the root directory, or a new one.
    fs_entry    root;
    stream_info info = {v->root_cluster, 0, 0};
    fs_dir     *d;
    uint8_t    *e;
    uint32_t    index = 0;
    bool        found = false;

    exfat_root(volume, &root);

    if((status = open_dir(v, v->root_cluster, 0, &d)) != FS_OK) return status;

    for(;; index++)
    {
        if((status = dir_entry(d, index, &e)) != FS_OK || e[0] == TYPE_END) break;

        if(e[0] == TYPE_LABEL)
        {
            found = true;
            break;
        }
    }

    exfat_dir_close(d);

    if(status != FS_OK && status != FS_END) return status;

    if(!found && !count) return FS_OK;

    if(!found && (status = find_free_run(v, &root, &info, 1, &index)) != FS_OK) return status;

    if((status = open_dir(v, v->root_cluster, 0, &d)) != FS_OK) return status;

    if((status = dir_entry(d, index, &e)) == FS_OK)
    {
        base_memset(e, 0, ENTRY_SIZE);
        e[0] = TYPE_LABEL;
        e[1] = (uint8_t)count;

        for(size_t i = 0; i < count; i++) put16(e + 2 + 2 * i, units[i]);

        status = dir_store(d);
    }

    exfat_dir_close(d);

    if(status == FS_OK && nls_utf16_to_utf8(units, count, v->label, sizeof(v->label)) == (size_t)-1) v->label[0] = '\0';

    return status;
}

/** Rewrites the serial number in the main and backup boot regions, with their checksums. */
static fs_status exfat_set_serial(fs_volume *volume, uint32_t serial)
{
    exfat_volume *v = (exfat_volume *)volume;

    fs_status status = begin_change(v);

    if(status != FS_OK) return status;

    uint8_t *region = allocate(v, 12 * v->bytes_per_sector);

    if(!region) return FS_NO_MEMORY;

    for(uint32_t start = 0; start <= 12 && status == FS_OK; start += 12)
    {
        if(!read_sectors(v, start, 12, region))
        {
            status = FS_IO_ERROR;
            break;
        }

        put32(region + 100, serial);

        uint32_t checksum = 0;

        for(uint32_t i = 0; i < 11 * v->bytes_per_sector; i++)
            if(i != 106 && i != 107 && i != 112)
                checksum = ((checksum & 1) ? 0x80000000u : 0) + (checksum >> 1) + region[i];

        for(uint32_t i = 0; i < v->bytes_per_sector; i += 4) put32(region + 11 * v->bytes_per_sector + i, checksum);

        if(!write_sectors(v, start, 1, region) || !write_sectors(v, start + 11, 1, region + 11 * v->bytes_per_sector))
            status = FS_IO_ERROR;
    }

    release(v, region);

    if(status == FS_OK) v->serial = serial;

    return status;
}

/** Clears VolumeDirty and updates PercentInUse, both outside the boot checksum. */
static fs_status exfat_flush(fs_volume *volume)
{
    exfat_volume *v = (exfat_volume *)volume;

    if(!v->dirty || !writable(v)) return FS_OK;

    fs_status status = count_free(v);

    if(status != FS_OK) return status;

    uint8_t *boot = allocate(v, v->bytes_per_sector);

    if(!boot) return FS_NO_MEMORY;

    if(read_sectors(v, 0, 1, boot))
    {
        boot[106] &= (uint8_t)~0x02;
        boot[112] = (uint8_t)((v->clusters - (uint64_t)v->free_count) * 100 / v->clusters);

        if(!write_sectors(v, 0, 1, boot)) status = FS_IO_ERROR;
    }
    else
        status = FS_IO_ERROR;

    release(v, boot);

    if(status == FS_OK) v->dirty = false;

    return status;
}
#endif

// Short names kept on disk.
//
// exFAT has no 8.3 names, so DOS64 gives each entry one and keeps them in a hidden file of each directory, the short
// name file, so that they stay the same from one listing to the next. Listings give names to the entries the file does
// not know yet, such as those another system added, and drop the records of entries that are gone; creating,
// removing and renaming entries keep the file up to date.

static const char names_file[] = ".dos64-shortnames";

#define NAMES_MAGIC   "DOS64SFN"
#define NAMES_VERSION 1
#define NAMES_HEADER  16  ///< Magic, version, reserved, record count.

static bool is_names_file(const char *name) { return !nls_utf8_casecmp(name, names_file); }

static void map_free(exfat_volume *v, name_map *map)
{
    release(v, map->data);
    release(v, map->seen);
    base_memset(map, 0, sizeof(*map));
}

/** Finds the record of a long name, compared through the up-case table. */
static bool map_find(const exfat_volume *v, const name_map *map, const uint16_t *units, uint32_t count, size_t *at,
                     uint32_t *index)
{
    size_t offset = 0;

    for(uint32_t i = 0; i < map->count; i++)
    {
        const uint8_t *r      = map->data + offset;
        uint32_t       length = r[11];
        bool           same   = length == count;

        for(uint32_t c = 0; same && c < count; c++) same = v->upcase[get16(r + 12 + 2 * c)] == v->upcase[units[c]];

        if(same)
        {
            *at    = offset;
            *index = i;
            return true;
        }

        offset += 12 + 2 * length;
    }

    return false;
}

static bool map_short_taken(void *context, const uint8_t name[FS_SHORT_NAME])
{
    const name_map *map    = context;
    size_t          offset = 0;

    for(uint32_t i = 0; i < map->count; i++)
    {
        if(!base_memcmp(map->data + offset, name, FS_SHORT_NAME)) return true;

        offset += 12 + 2 * (size_t)map->data[offset + 11];
    }

    return false;
}

static fs_status map_add(exfat_volume *v, name_map *map, const uint8_t short_name[FS_SHORT_NAME], const uint16_t *units,
                         uint32_t count)
{
    size_t length = 12 + 2 * (size_t)count;

    if(map->size + length > map->capacity)
    {
        size_t   capacity = map->capacity ? map->capacity * 2 : 1024;
        uint8_t *data;

        while(capacity < map->size + length) capacity *= 2;

        if(!(data = allocate(v, capacity))) return FS_NO_MEMORY;

        if(map->data) base_memcpy(data, map->data, map->size);

        release(v, map->data);
        map->data     = data;
        map->capacity = capacity;
    }

    if(map->count == map->seen_capacity)
    {
        uint32_t capacity = map->seen_capacity ? map->seen_capacity * 2 : 64;
        uint8_t *seen     = allocate(v, capacity);

        if(!seen) return FS_NO_MEMORY;

        base_memset(seen, 0, capacity);

        if(map->seen) base_memcpy(seen, map->seen, map->count);

        release(v, map->seen);
        map->seen          = seen;
        map->seen_capacity = capacity;
    }

    uint8_t *r = map->data + map->size;

    base_memcpy(r, short_name, FS_SHORT_NAME);
    r[11] = (uint8_t)count;

    for(uint32_t c = 0; c < count; c++) put16(r + 12 + 2 * c, units[c]);

    map->seen[map->count++] = 1;
    map->size += length;
    map->dirty = true;

    return FS_OK;
}

static void map_remove(name_map *map, size_t at, uint32_t index)
{
    size_t length = 12 + 2 * (size_t)map->data[at + 11];

    base_memmove(map->data + at, map->data + at + length, map->size - at - length);
    base_memmove(map->seen + index, map->seen + index + 1, map->count - index - 1);
    map->size -= length;
    map->count--;
    map->dirty = true;
}

/**
 * Gives a long name its short name: the name itself in upper case when it is a valid 8.3 name no other entry has,
 * otherwise an alias with a numeric tail, and records it.
 */
static fs_status map_give(exfat_volume *v, name_map *map, const uint16_t *units, uint32_t count, const char *name,
                          uint8_t out[FS_SHORT_NAME])
{
    const nls_codepage *codepage = v->common.device.codepage;

    if((!fs_short_name_parse(name, codepage, out) || map_short_taken(map, out)) &&
       !fs_alias_make(name, codepage, map_short_taken, map, out))
        return FS_NO_SPACE;

    return map_add(v, map, out, units, count);
}

/** Reads the records of a short name file; a damaged file gives what can be read of it, and is written again. */
static void map_parse(exfat_volume *v, name_map *map, const uint8_t *bytes, size_t size)
{
    if(size < NAMES_HEADER || base_memcmp(bytes, NAMES_MAGIC, 8) || get16(bytes + 8) != NAMES_VERSION)
    {
        map->dirty = true;
        return;
    }

    uint32_t count   = get32(bytes + 12);
    size_t   offset  = NAMES_HEADER;
    bool     damaged = false;

    for(uint32_t i = 0; i < count; i++)
    {
        if(offset + 12 > size || offset + 12 + 2 * (size_t)bytes[offset + 11] > size || !bytes[offset + 11])
        {
            damaged = true;
            break;
        }

        uint16_t units[255];
        uint32_t length = bytes[offset + 11];

        for(uint32_t c = 0; c < length; c++) units[c] = get16(bytes + offset + 12 + 2 * c);

        if(map_add(v, map, bytes + offset, units, length) != FS_OK) break;

        offset += 12 + 2 * (size_t)length;
    }

    // Nothing is seen yet, and what was read is what the file holds.
    if(map->seen) base_memset(map->seen, 0, map->count);

    map->dirty = damaged || offset != size;
}

/** Finds the short name file of a directory. */
static fs_status find_names_file(exfat_volume *v, uint64_t directory, uint64_t size, fs_entry *file)
{
    fs_dir   *d;
    fs_status status = open_dir(v, directory, size, &d);

    if(status != FS_OK) return status;

    status = FS_NOT_FOUND;

    for(uint32_t i = 0;; i++)
    {
        uint8_t *e;
        uint32_t count;

        fs_status read = dir_entry(d, i, &e);

        if(read != FS_OK || e[0] == TYPE_END)
        {
            if(read != FS_OK && read != FS_END) status = read;

            break;
        }

        if(e[0] == TYPE_FILE && read_set(d, i, file, &count) == FS_OK && is_names_file(file->name))
        {
            file->parent = size ? directory_id(v, (uint32_t)directory, directory & CONTIGUOUS_ID, size) : directory;
            status       = FS_OK;
            break;
        }
    }

    exfat_dir_close(d);

    return status;
}

static fs_status map_load(exfat_volume *v, uint64_t directory, uint64_t size, name_map *map)
{
    fs_entry  file;
    fs_file  *f;
    size_t    done;
    fs_status status = find_names_file(v, directory, size, &file);

    if(status == FS_NOT_FOUND) return FS_OK;

    if(status != FS_OK) return status;

    if(file.size > 16u << 20) return FS_CORRUPT;

    uint8_t *bytes = allocate(v, (size_t)file.size);

    if(!bytes) return FS_NO_MEMORY;

    if((status = exfat_file_open(&v->common, &file, &f)) == FS_OK)
    {
        status = exfat_file_read(f, 0, bytes, (size_t)file.size, &done);
        exfat_file_close(f);
    }

    if(status == FS_OK) map_parse(v, map, bytes, done);

    release(v, bytes);

    return status;
}

#ifndef FS_READ_ONLY_BUILD
/**
 * Writes a directory's short name file, creating it when it does not exist and removing it when it has nothing to
 * keep. @p directory may be NULL when the caller does not have the directory's entry; the directory then cannot grow
 * to make room for a new file.
 */
static fs_status map_save(exfat_volume *v, const fs_entry *directory, stream_info *info, name_map *map)
{
    if(!writable(v) || v->saving_names) return FS_OK;

    fs_entry  file;
    fs_status status = find_names_file(v, info->id, info->size, &file);

    if(status != FS_OK && status != FS_NOT_FOUND) return status;

    bool exists = status == FS_OK;

    v->saving_names = true;

    if(!map->count)
    {
        status          = exists ? exfat_remove(&v->common, &file) : FS_OK;
        v->saving_names = false;
        map->dirty      = status != FS_OK;

        return status;
    }

    uint16_t units[sizeof(names_file)];
    uint32_t count = (uint32_t)nls_utf8_to_utf16(names_file, units, sizeof(names_file));
    uint8_t *bytes = allocate(v, NAMES_HEADER + map->size);
    fs_file *f;
    size_t   done;

    status = bytes ? FS_OK : FS_NO_MEMORY;

    if(status == FS_OK && !exists)
        status = create_entry(v, directory, info, units, count, names_file, FS_ATTR_HIDDEN | FS_ATTR_SYSTEM, &file);

    if(status == FS_OK && (status = exfat_file_open(&v->common, &file, &f)) == FS_OK)
    {
        base_memcpy(bytes, NAMES_MAGIC, 8);
        put16(bytes + 8, NAMES_VERSION);
        put16(bytes + 10, 0);
        put32(bytes + 12, map->count);
        base_memcpy(bytes + NAMES_HEADER, map->data, map->size);

        status = exfat_file_write(f, 0, bytes, NAMES_HEADER + map->size, &done);

        if(status == FS_OK) status = exfat_file_truncate(f, NAMES_HEADER + map->size);

        exfat_file_close(f);
    }

    release(v, bytes);
    v->saving_names = false;

    if(status == FS_OK) map->dirty = false;

    return status;
}

/** The entry of a directory known only by its id: only the root directory's is known without looking further. */
static const fs_entry *known_directory(exfat_volume *v, uint64_t id, fs_entry *root)
{
    if((uint32_t)id != v->root_cluster) return NULL;

    exfat_root(&v->common, root);

    return root;
}

/** The long name of an entry set, in UTF-16. */
static uint32_t set_units(const entry_set *set, uint16_t *units)
{
    uint32_t count = set->e[1][3], have = 0;

    for(uint32_t n = 2; n < set->count && have < count; n++)
        for(uint32_t c = 0; c < 15 && have < count; c++) units[have++] = get16(set->e[n] + 2 + 2 * c);

    return have;
}
#endif

static fs_status names_open(fs_dir *d, const fs_entry *directory)
{
    exfat_volume *v = d->volume;

    d->directory = *directory;
    d->names     = allocate(v, sizeof(name_map));

    if(!d->names) return FS_NO_MEMORY;

    base_memset(d->names, 0, sizeof(name_map));

    // A file that cannot be read leaves the names to the listing, which writes them again.
    if(map_load(v, d->data.first | (d->data.contiguous ? CONTIGUOUS_ID : 0), d->data.size, d->names) != FS_OK)
    {
        map_free(v, d->names);
        d->names->dirty = true;
    }

    return FS_OK;
}

static void names_close(fs_dir *d)
{
    if(!d->names) return;

    map_free(d->volume, d->names);
    release(d->volume, d->names);
    d->names = NULL;
}

static fs_status names_give_listed(fs_dir *d, fs_entry *entry, bool *hidden)
{
    exfat_volume *v = d->volume;
    uint16_t      units[255];
    uint8_t       short_name[FS_SHORT_NAME];
    size_t        at;
    uint32_t      index;

    *hidden = is_names_file(entry->name);

    if(*hidden) return FS_OK;

    size_t count = nls_utf8_to_utf16(entry->name, units, 255);

    if(count == (size_t)-1) return FS_OK;

    if(map_find(v, d->names, units, (uint32_t)count, &at, &index))
    {
        base_memcpy(short_name, d->names->data + at, FS_SHORT_NAME);
        d->names->seen[index] = 1;
    }
    else if(map_give(v, d->names, units, (uint32_t)count, entry->name, short_name) != FS_OK)
        return FS_OK;

    fs_short_name_format(short_name, v->common.device.codepage, entry->short_name, sizeof(entry->short_name));

    return FS_OK;
}

/** At the end of a listing: drops the records of entries that are gone, and writes what changed. */
static void names_listed_all(fs_dir *d)
{
    name_map *map = d->names;

    if(!map) return;

    size_t at = 0;

    for(uint32_t i = 0; i < map->count;)
        if(!map->seen[i])
            map_remove(map, at, i);
        else
        {
            at += 12 + 2 * (size_t)map->data[at + 11];
            i++;
        }

#ifndef FS_READ_ONLY_BUILD
    if(!map->dirty || !writable(d->volume) || d->volume->saving_names || begin_change(d->volume) != FS_OK) return;

    stream_info info = {d->data.first | (d->data.contiguous ? CONTIGUOUS_ID : 0), d->data.size, d->data.size};

    map_save(d->volume, &d->directory, &info, map);

    // Every entry was seen; a second end of the listing must not drop them.
    base_memset(map->seen, 1, map->count);
#endif
}

#ifndef FS_READ_ONLY_BUILD
/** Gives a new entry its short name and records it; a failure leaves the name to the next listing. */
static fs_status names_added(exfat_volume *v, const fs_entry *directory, stream_info *info, const uint16_t *units,
                             uint32_t count, const char *clean, fs_entry *created)
{
    name_map map;
    uint8_t  short_name[FS_SHORT_NAME];
    size_t   at;
    uint32_t index;

    base_memset(&map, 0, sizeof(map));

    if(map_load(v, info->id, info->size, &map) == FS_OK)
    {
        if(map_find(v, &map, units, count, &at, &index)) map_remove(&map, at, index);

        if(map_give(v, &map, units, count, clean, short_name) == FS_OK && map_save(v, directory, info, &map) == FS_OK &&
           created)
            fs_short_name_format(short_name, v->common.device.codepage, created->short_name,
                                 sizeof(created->short_name));
    }

    map_free(v, &map);

    return FS_OK;
}

/** Frees the short name file of a directory about to be removed. */
static fs_status names_drop_file(exfat_volume *v, const stream_info *directory)
{
    fs_entry    file;
    stream_info info;
    entry_set   set;
    fs_status   status = find_names_file(v, directory->id, directory->size, &file);

    if(status == FS_NOT_FOUND) return FS_OK;

    if(status == FS_OK) status = load_stream(v, &file, &info);
    if(status == FS_OK) status = load_set(v, file.parent, (uint32_t)file.position, &set);
    if(status == FS_OK) status = delete_set(v, file.parent, (uint32_t)file.position, set.count);

    if(status == FS_OK)
    {
        chain data;

        chain_start(&data, info.id, info.size);
        status = chain_shrink(v, &data, clusters_for(v, info.size), 0);
    }

    return status;
}

/** Forgets the short name of a removed entry. */
static void names_removed(exfat_volume *v, uint64_t directory, const entry_set *set)
{
    name_map    map;
    uint16_t    units[255];
    uint32_t    count = set_units(set, units);
    size_t      at;
    uint32_t    index;
    stream_info info = {directory, 0, 0};
    fs_entry    root;

    base_memset(&map, 0, sizeof(map));

    // A directory known by its id only cannot grow, and keeps its file only if it has one already.
    const fs_entry *known = known_directory(v, directory, &root);

    if(known && load_stream(v, known, &info) != FS_OK) return;

    if(map_load(v, info.id, info.size, &map) == FS_OK && map_find(v, &map, units, count, &at, &index))
    {
        map_remove(&map, at, index);
        map_save(v, known, &info, &map);
    }

    map_free(v, &map);
}

/**
 * Moves the short name of a renamed entry: it stays when only the case changed in the same directory; otherwise the
 * new name gets one as a new entry would.
 */
static void names_renamed(exfat_volume *v, uint64_t from, const entry_set *old, const fs_entry *to, stream_info *info,
                          const entry_set *set, fs_entry *renamed)
{
    uint16_t old_units[255], new_units[255];
    uint32_t old_count = set_units(old, old_units), new_count = set_units(set, new_units);
    name_map map;
    size_t   at;
    uint32_t index;
    uint8_t  short_name[FS_SHORT_NAME];
    bool     same_directory = (uint32_t)from == (uint32_t)info->id;
    bool     same_name      = old_count == new_count;

    for(uint32_t c = 0; same_name && c < old_count; c++) same_name = v->upcase[old_units[c]] == v->upcase[new_units[c]];

    if(!same_directory)
    {
        names_removed(v, from, old);
        names_added(v, to, info, new_units, new_count, renamed->name, renamed);
        return;
    }

    base_memset(&map, 0, sizeof(map));

    if(map_load(v, info->id, info->size, &map) == FS_OK)
    {
        bool had = map_find(v, &map, old_units, old_count, &at, &index);

        if(had) base_memcpy(short_name, map.data + at, FS_SHORT_NAME);

        if(had) map_remove(&map, at, index);

        fs_status status = had && same_name ? map_add(v, &map, short_name, new_units, new_count)
                                            : map_give(v, &map, new_units, new_count, renamed->name, short_name);

        if(status == FS_OK && map_save(v, to, info, &map) == FS_OK)
            fs_short_name_format(short_name, v->common.device.codepage, renamed->short_name,
                                 sizeof(renamed->short_name));
    }

    map_free(v, &map);
}

// The operations that change the FAT or the allocation bitmap end with their sectors in memory written.

static fs_status synced(exfat_volume *v, fs_status status)
{ return !table_sync(v) && status == FS_OK ? FS_IO_ERROR : status; }

static fs_status exfat_file_write_synced(fs_file *f, uint64_t offset, const void *buffer, size_t length, size_t *done)
{ return synced(f->volume, exfat_file_write(f, offset, buffer, length, done)); }

static fs_status exfat_file_truncate_synced(fs_file *f, uint64_t size)
{ return synced(f->volume, exfat_file_truncate(f, size)); }

static fs_status exfat_file_commit_synced(fs_file *f) { return synced(f->volume, exfat_file_commit(f)); }

static void exfat_file_close_synced(fs_file *f)
{
    exfat_volume *v = f->volume;

    exfat_file_close(f);
    table_sync(v);
}

static fs_status exfat_create_synced(fs_volume *volume, const fs_entry *directory, const char *name, uint8_t attributes,
                                     fs_entry *created)
{ return synced((exfat_volume *)volume, exfat_create(volume, directory, name, attributes, created)); }

static fs_status exfat_remove_synced(fs_volume *volume, const fs_entry *entry)
{ return synced((exfat_volume *)volume, exfat_remove(volume, entry)); }

static fs_status exfat_rename_synced(fs_volume *volume, const fs_entry *entry, const fs_entry *directory,
                                     const char *name, fs_entry *renamed)
{ return synced((exfat_volume *)volume, exfat_rename(volume, entry, directory, name, renamed)); }

static fs_status exfat_set_label_synced(fs_volume *volume, const char *label)
{ return synced((exfat_volume *)volume, exfat_set_label(volume, label)); }

static fs_status exfat_flush_synced(fs_volume *volume)
{ return table_sync((exfat_volume *)volume) ? exfat_flush(volume) : FS_IO_ERROR; }
#endif

const fs_driver fs_exfat_driver = {
    .name      = "exFAT",
    .mount     = exfat_mount,
    .unmount   = exfat_unmount,
    .info      = exfat_info,
    .root      = exfat_root,
    .dir_open  = exfat_dir_open,
    .dir_read  = exfat_dir_read,
    .dir_close = exfat_dir_close,
    .file_open = exfat_file_open,
    .file_read = exfat_file_read,
#ifdef FS_READ_ONLY_BUILD
    .file_close = exfat_file_close,
#else
    .file_close = exfat_file_close_synced,

    .file_write     = exfat_file_write_synced,
    .file_truncate  = exfat_file_truncate_synced,
    .create         = exfat_create_synced,
    .remove         = exfat_remove_synced,
    .rename         = exfat_rename_synced,
    .set_attributes = exfat_set_attributes,
    .set_times      = exfat_set_times,
    .set_label      = exfat_set_label_synced,
    .set_serial     = exfat_set_serial,
    .flush          = exfat_flush_synced,
    .file_commit    = exfat_file_commit_synced,
#endif
    .file_extents = exfat_file_extents,
};