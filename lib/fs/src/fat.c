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
 * @file fat.c
 * @brief The FAT filesystem: FAT12, FAT16 and FAT32, with VFAT long names.
 *
 * Entry ids are first cluster numbers, with 0 standing for the root directory on every FAT type (a ".." entry
 * pointing to the root also holds 0). An entry's position is the index of its short entry in the parent directory.
 * The FAT is read through a one-sector cache; the device below usually caches more.
 *
 * Built with FS_READ_ONLY_BUILD, as a mini driver is (D392), it only reads: what writes is left out, and the driver's
 * entry points that change a volume are NULL.
 */

#include <base/string.h>

#include <fs/fs.h>

#define ENTRY_SIZE 32

#define ATTR_LONG_NAME 0x0F

#define LFN_LAST      0x40
#define LFN_MAX_PARTS 20  ///< 20 parts of 13 characters cover 255.

typedef struct
{
    fs_volume common;
    int       type;  ///< 12, 16 or 32.
    uint32_t  bytes_per_sector;
    uint32_t  device_per_sector;  ///< Device sectors in one FAT sector.
    uint32_t  sectors_per_cluster;
    uint32_t  cluster_size;
    uint32_t  fats;
    uint32_t  fat_sectors;
    uint32_t  root_entries;  ///< FAT12/16 fixed root directory.
    uint64_t  fat_start;     ///< In FAT sectors.
    uint64_t  root_start;
    uint64_t  data_start;
    uint32_t  clusters;      ///< Data clusters; numbers run from 2 to clusters + 1.
    uint32_t  root_cluster;  ///< FAT32.
    uint32_t  fsinfo_sector;
    uint32_t  serial;
    uint8_t   label[11];     ///< In the OEM code page, as on disk, shown in the active one (D052).
    uint8_t   label_length;  ///< Bytes of the label without its padding; 0 when there is none.
    uint32_t  extended;      ///< Offset of the extended boot record in the boot sector, 0 when absent.
    uint32_t  backup_boot;   ///< FAT32 backup boot sector, 0 when absent.

    uint8_t *fat_cache;
    uint64_t fat_cached;  ///< FAT sector held in fat_cache, or UINT64_MAX.
    bool     fat_dirty;   ///< fat_cache was changed and is not on the device yet (fat_sync()).

    uint32_t next_free;     ///< Where to look for a free cluster first.
    int64_t  free_count;    ///< Free clusters, or -1 when not known.
    bool     fsinfo_dirty;  ///< The FAT changed since FSInfo was last written; on disk its count is unknown.
} fat_volume;

struct fs_dir
{
    fat_volume *volume;
    uint32_t    start;    ///< First cluster of the directory, 0 for the root.
    uint32_t    index;    ///< Next entry to read.
    uint32_t    cluster;  ///< Cluster holding entry cluster_index * per-cluster.
    uint32_t    cluster_index;
    uint8_t    *sector;
    uint64_t    sector_number;  ///< FAT sector held in sector, or UINT64_MAX.
};

struct fs_file
{
    fat_volume *volume;
    uint32_t    first;
    uint64_t    size;
    bool        directory;
    uint32_t    cluster;  ///< Cluster number of the cluster_index-th cluster, for sequential access.
    uint32_t    cluster_index;
    uint8_t    *sector;
    uint32_t    parent;    ///< Directory holding the file's entry.
    uint64_t    position;  ///< Index of the entry there.
    uint8_t     attributes;
    bool        changed;  ///< Size or clusters changed: the entry must be written on close.
};

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p) { return (uint32_t)get16(p) | (uint32_t)get16(p + 2) << 16; }

static void *allocate(fat_volume *v, size_t size) { return v->common.device.allocate(size); }

static void release(fat_volume *v, void *p) { v->common.device.free(p); }

/** Reads FAT sectors, converting to device sectors. */
static bool read_sectors(fat_volume *v, uint64_t sector, uint32_t count, void *buffer)
{
    return v->common.device.read(v->common.device.context, sector * v->device_per_sector, count * v->device_per_sector,
                                 buffer);
}

#ifndef FS_READ_ONLY_BUILD
static bool write_sectors(fat_volume *v, uint64_t sector, uint32_t count, const void *buffer)
{
    return v->common.device.write(v->common.device.context, sector * v->device_per_sector, count * v->device_per_sector,
                                  buffer);
}

static void put16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, v);
    put16(p + 2, v >> 16);
}
#endif

static uint64_t cluster_sector(const fat_volume *v, uint32_t cluster)
{ return v->data_start + (uint64_t)(cluster - 2) * v->sectors_per_cluster; }

static bool valid_cluster(const fat_volume *v, uint32_t cluster) { return cluster >= 2 && cluster <= v->clusters + 1; }

static bool end_of_chain(const fat_volume *v, uint32_t value)
{
    switch(v->type)
    {
        case 12:
            return value >= 0xFF8;
        case 16:
            return value >= 0xFFF8;
        default:
            return value >= 0x0FFFFFF8;
    }
}

#ifndef FS_READ_ONLY_BUILD
/**
 * Writes the FAT sector held in memory to every copy of the FAT, when it was changed. An operation changes many
 * entries of one sector, a cluster after the other as a file grows: they reach the device once, when another sector
 * is wanted and when the operation ends, not as two writes for each byte of each entry.
 */
static bool fat_sync(fat_volume *v)
{
    if(!v->fat_dirty) return true;

    uint64_t relative = v->fat_cached - v->fat_start;

    for(uint32_t copy = 0; copy < v->fats; copy++)
        if(!write_sectors(v, v->fat_start + (uint64_t)copy * v->fat_sectors + relative, 1, v->fat_cache)) return false;

    v->fat_dirty = false;

    return true;
}
#endif

/** Reads one byte of the first FAT. */
static bool fat_byte(fat_volume *v, uint64_t offset, uint8_t *byte)
{
    uint64_t sector = v->fat_start + offset / v->bytes_per_sector;

    if(sector != v->fat_cached)
    {
#ifndef FS_READ_ONLY_BUILD
        if(!fat_sync(v)) return false;
#endif

        if(!read_sectors(v, sector, 1, v->fat_cache))
        {
            v->fat_cached = UINT64_MAX;
            return false;
        }

        v->fat_cached = sector;
    }

    *byte = v->fat_cache[offset % v->bytes_per_sector];

    return true;
}

/** Reads the FAT entry of a cluster. */
static fs_status fat_get(fat_volume *v, uint32_t cluster, uint32_t *value)
{
    uint8_t b[4];

    if(v->type == 12)
    {
        uint64_t offset = cluster + cluster / 2;

        if(!fat_byte(v, offset, &b[0]) || !fat_byte(v, offset + 1, &b[1])) return FS_IO_ERROR;

        uint32_t pair = (uint32_t)b[0] | (uint32_t)b[1] << 8;

        *value = cluster & 1 ? pair >> 4 : pair & 0xFFF;

        return FS_OK;
    }

    uint32_t width = v->type == 16 ? 2 : 4;

    for(uint32_t i = 0; i < width; i++)
        if(!fat_byte(v, (uint64_t)cluster * width + i, &b[i])) return FS_IO_ERROR;

    *value = width == 2 ? get16(b) : get32(b) & 0x0FFFFFFF;

    return FS_OK;
}

#ifndef FS_READ_ONLY_BUILD
/** Changes one byte of the FAT, in memory: fat_sync() puts its sector in every copy of the FAT. */
static bool fat_set_byte(fat_volume *v, uint64_t offset, uint8_t value)
{
    uint8_t ignored;

    if(!fat_byte(v, offset, &ignored)) return false;

    v->fat_cache[offset % v->bytes_per_sector] = value;
    v->fat_dirty                               = true;

    return true;
}

/**
 * Marks the FAT32 FSInfo free cluster count as unknown before the first change to the FAT since the last flush, so
 * that a volume left without a flush never claims a wrong count.
 */
static void fsinfo_mark_stale(fat_volume *v)
{
    if(v->type != 32 || v->fsinfo_dirty) return;

    v->fsinfo_dirty = true;

    if(v->fsinfo_sector == 0 || v->fsinfo_sector == 0xFFFF) return;

    uint8_t *sector = allocate(v, v->bytes_per_sector);

    if(!sector) return;

    if(read_sectors(v, v->fsinfo_sector, 1, sector) && get32(sector) == 0x41615252 &&
       get32(sector + 484) == 0x61417272 && get32(sector + 488) != 0xFFFFFFFF)
    {
        put32(sector + 488, 0xFFFFFFFF);
        write_sectors(v, v->fsinfo_sector, 1, sector);
    }

    release(v, sector);
}

/** Sets the FAT entry of a cluster. */
static fs_status fat_set(fat_volume *v, uint32_t cluster, uint32_t value)
{
    uint8_t b[4];

    fsinfo_mark_stale(v);

    if(v->type == 12)
    {
        uint64_t offset = cluster + cluster / 2;

        if(!fat_byte(v, offset, &b[0]) || !fat_byte(v, offset + 1, &b[1])) return FS_IO_ERROR;

        uint32_t pair = (uint32_t)b[0] | (uint32_t)b[1] << 8;

        pair = cluster & 1 ? (pair & 0x000F) | (value & 0xFFF) << 4 : (pair & 0xF000) | (value & 0xFFF);

        return fat_set_byte(v, offset, (uint8_t)pair) && fat_set_byte(v, offset + 1, (uint8_t)(pair >> 8))
                   ? FS_OK
                   : FS_IO_ERROR;
    }

    uint32_t width = v->type == 16 ? 2 : 4;

    // FAT32 entries keep their top four bits.
    if(width == 4)
    {
        uint32_t  old;
        fs_status status = fat_get(v, cluster, &old);

        if(status != FS_OK) return status;

        if(!fat_byte(v, (uint64_t)cluster * 4 + 3, &b[3])) return FS_IO_ERROR;

        value = (value & 0x0FFFFFFF) | (uint32_t)(b[3] & 0xF0) << 24;
    }

    for(uint32_t i = 0; i < width; i++)
        if(!fat_set_byte(v, (uint64_t)cluster * width + i, (uint8_t)(value >> (8 * i)))) return FS_IO_ERROR;

    return FS_OK;
}

static uint32_t end_of_chain_value(const fat_volume *v)
{ return v->type == 12 ? 0xFFF : v->type == 16 ? 0xFFFF : 0x0FFFFFFF; }

/** Writes zeros over a whole cluster. */
static fs_status zero_cluster(fat_volume *v, uint32_t cluster)
{
    uint8_t *zeros = allocate(v, v->bytes_per_sector * v->device_per_sector);

    if(!zeros) return FS_NO_MEMORY;

    base_memset(zeros, 0, v->bytes_per_sector * v->device_per_sector);

    bool ok = true;

    for(uint32_t i = 0; i < v->sectors_per_cluster && ok; i++)
        ok = write_sectors(v, cluster_sector(v, cluster) + i, 1, zeros);

    release(v, zeros);

    return ok ? FS_OK : FS_IO_ERROR;
}

/** Takes a free cluster, marks it as the end of a chain and links it after @p previous when that is not 0. */
static fs_status allocate_cluster(fat_volume *v, uint32_t previous, uint32_t *cluster)
{
    if(!valid_cluster(v, v->next_free)) v->next_free = 2;

    for(uint32_t tried = 0, c = v->next_free; tried < v->clusters; tried++, c = c == v->clusters + 1 ? 2 : c + 1)
    {
        uint32_t  value;
        fs_status status = fat_get(v, c, &value);

        if(status != FS_OK) return status;

        if(value) continue;

        if((status = fat_set(v, c, end_of_chain_value(v))) != FS_OK) return status;

        if(previous && (status = fat_set(v, previous, c)) != FS_OK) return status;

        v->next_free = c == v->clusters + 1 ? 2 : c + 1;

        if(v->free_count > 0) v->free_count--;

        *cluster = c;

        return FS_OK;
    }

    return FS_NO_SPACE;
}

/** Frees every cluster of a chain. */
static fs_status free_chain(fat_volume *v, uint32_t cluster)
{
    for(uint32_t guard = 0; valid_cluster(v, cluster) && guard <= v->clusters; guard++)
    {
        uint32_t  next;
        fs_status status = fat_get(v, cluster, &next);

        if(status != FS_OK) return status;

        if((status = fat_set(v, cluster, 0)) != FS_OK) return status;

        if(v->free_count >= 0) v->free_count++;

        if(end_of_chain(v, next)) break;

        cluster = next;
    }

    return FS_OK;
}
#endif

/** Follows a chain one step. FS_END marks the end of the chain; anything not a valid cluster is corruption. */
static fs_status next_cluster(fat_volume *v, uint32_t cluster, uint32_t *next)
{
    fs_status status = fat_get(v, cluster, next);

    if(status != FS_OK) return status;

    if(end_of_chain(v, *next)) return FS_END;

    return valid_cluster(v, *next) ? FS_OK : FS_CORRUPT;
}

#define RUN_BYTES (64u * 1024 * 1024)  ///< The most a file's read or write gives the device at once.

/**
 * The clusters of a chain that follow each other on the disk from @p cluster on, itself counted, @p most at most: a
 * read or a write of them is one transfer, not one for each cluster. A chain that ends or breaks ends the run; the
 * caller finds what is wrong with it when it gets there.
 */
static uint32_t cluster_run(fat_volume *v, uint32_t cluster, uint32_t most)
{
    uint32_t count = 1, next;

    while(count < most && next_cluster(v, cluster + count - 1, &next) == FS_OK && next == cluster + count) count++;

    return count;
}

/**
 * The whole sectors to move at once for @p length bytes from the sector @p within bytes into @p cluster: to the end
 * of the cluster, and through the clusters that follow it on the disk.
 */
static uint32_t sector_run(fat_volume *v, uint32_t cluster, uint32_t within, size_t length)
{
    if(length > RUN_BYTES) length = RUN_BYTES;

    uint32_t sectors = (uint32_t)(length / v->bytes_per_sector);
    uint32_t before  = within / v->bytes_per_sector;
    uint32_t left    = v->sectors_per_cluster - before;

    if(sectors <= left) return sectors;

    uint32_t clusters = (before + sectors + v->sectors_per_cluster - 1) / v->sectors_per_cluster;

    left = cluster_run(v, cluster, clusters) * v->sectors_per_cluster - before;

    return sectors < left ? sectors : left;
}

/** Gives a run of the file's sectors to file_extents' caller, from its first th run on. */
static void extent_found(uint64_t sector, uint64_t count, size_t *index, size_t first, fs_extent *out, size_t max,
                         size_t *found)
{
    if(*index >= first && *found < max) out[(*found)++] = (fs_extent){sector, count};

    (*index)++;
}

static fs_status fat_file_extents(fs_file *file, size_t first, fs_extent *out, size_t max, size_t *count)
{
    fat_volume *v       = file->volume;
    uint64_t    scale   = v->device_per_sector;
    size_t      index   = 0;
    uint32_t    guard   = v->clusters + 1;  // A chain longer than the volume loops.
    uint32_t    cluster = file->first;

    *count = 0;

    // FAT12 and FAT16's root directory has an area of its own.
    if(!cluster)
    {
        if(file->directory && v->type != 32)
            extent_found(v->root_start * scale, (v->data_start - v->root_start) * scale, &index, first, out, max,
                         count);

        return FS_OK;
    }

    uint64_t start = cluster_sector(v, cluster), length = v->sectors_per_cluster;

    while(*count < max)
    {
        uint32_t  next;
        fs_status status = next_cluster(v, cluster, &next);

        if(status != FS_OK && status != FS_END) return status;

        if(status == FS_OK && next == cluster + 1 && guard--)
        {
            length += v->sectors_per_cluster;
            cluster = next;
            continue;
        }

        extent_found(start * scale, length * scale, &index, first, out, max, count);

        if(status == FS_END) break;

        if(!guard--) return FS_CORRUPT;

        cluster = next;
        start   = cluster_sector(v, cluster);
        length  = v->sectors_per_cluster;
    }

    return FS_OK;
}

/** Finds the @p index th cluster of a chain, continuing from (@p cluster, @p at) when that is not past it. */
static fs_status seek_cluster(fat_volume *v, uint32_t first, uint32_t index, uint32_t *cluster, uint32_t *at)
{
    if(index < *at || !*cluster)
    {
        *cluster = first;
        *at      = 0;
    }

    // Guard against loops: a chain cannot be longer than the volume.
    while(*at < index)
    {
        if(*at > v->clusters) return FS_CORRUPT;

        fs_status status = next_cluster(v, *cluster, cluster);

        if(status != FS_OK) return status;

        (*at)++;
    }

    return FS_OK;
}

static void decode_time(uint16_t date, uint16_t time, uint8_t tenths, fs_time *out)
{
    base_memset(out, 0, sizeof(*out));

    if(!date) return;

    out->year       = (uint16_t)(1980 + (date >> 9));
    out->month      = (date >> 5) & 0x0F;
    out->day        = date & 0x1F;
    out->hour       = time >> 11;
    out->minute     = (time >> 5) & 0x3F;
    out->second     = (uint8_t)((time & 0x1F) * 2 + tenths / 100);
    out->hundredths = tenths % 100;
}

static uint8_t short_checksum(const uint8_t *name)
{
    uint8_t sum = 0;

    for(int i = 0; i < 11; i++) sum = (uint8_t)(((sum & 1) << 7) + (sum >> 1) + name[i]);

    return sum;
}

/** Gives a pointer to entry @p index of a directory, or FS_END past its end. */
static fs_status dir_entry(fs_dir *d, uint32_t index, uint8_t **entry)
{
    fat_volume *v = d->volume;
    uint64_t    sector;

    if(d->start == 0 && v->type != 32)
    {
        if(index >= v->root_entries) return FS_END;

        sector = v->root_start + (uint64_t)index * ENTRY_SIZE / v->bytes_per_sector;
    }
    else
    {
        uint32_t  per_cluster = v->cluster_size / ENTRY_SIZE;
        uint32_t  first       = d->start ? d->start : v->root_cluster;
        fs_status status      = seek_cluster(v, first, index / per_cluster, &d->cluster, &d->cluster_index);

        if(status != FS_OK) return status;

        sector = cluster_sector(v, d->cluster) + (uint64_t)(index % per_cluster) * ENTRY_SIZE / v->bytes_per_sector;
    }

    if(sector != d->sector_number)
    {
        if(!read_sectors(v, sector, 1, d->sector))
        {
            d->sector_number = UINT64_MAX;
            return FS_IO_ERROR;
        }

        d->sector_number = sector;
    }

    *entry = d->sector + (uint64_t)index * ENTRY_SIZE % v->bytes_per_sector;

    return FS_OK;
}

/** Formats a short name, applying the Windows NT flags that ask for a lower case name or extension. */
static void short_name_text(const fat_volume *v, const uint8_t *e, char *out, size_t size)
{
    fs_short_name_format(e, v->common.device.codepage, out, size);

    bool lower_base = e[12] & 0x08, lower_extension = e[12] & 0x10;
    bool extension = false;

    for(char *p = out; *p; p++)
    {
        if(*p == '.') extension = true;

        if((extension ? lower_extension : lower_base) && *p >= 'A' && *p <= 'Z') *p = (char)(*p - 'A' + 'a');
    }
}

static fs_status fat_dir_read(fs_dir *d, fs_entry *out)
{
    fat_volume *v = d->volume;
    uint16_t    lfn[LFN_MAX_PARTS * 13 + 1];
    int         lfn_parts    = 0;  // Parts expected in total, 0 when none are being collected.
    int         lfn_next     = 0;  // Sequence number expected next.
    uint8_t     lfn_checksum = 0;

    for(;; d->index++)
    {
        uint8_t  *e;
        fs_status status = dir_entry(d, d->index, &e);

        if(status != FS_OK) return status;

        if(e[0] == 0x00) return FS_END;

        if(e[0] == 0xE5)
        {
            lfn_parts = 0;
            continue;
        }

        if((e[11] & 0x3F) == ATTR_LONG_NAME)
        {
            int sequence = e[0] & 0x1F;

            if(e[0] & LFN_LAST)
            {
                if(sequence < 1 || sequence > LFN_MAX_PARTS)
                {
                    lfn_parts = 0;
                    continue;
                }

                lfn_parts    = sequence;
                lfn_checksum = e[13];
                base_memset(lfn, 0, sizeof(lfn));
            }
            else if(!lfn_parts || sequence != lfn_next || e[13] != lfn_checksum)
            {
                lfn_parts = 0;
                continue;
            }

            static const uint8_t offsets[13] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};

            for(int i = 0; i < 13; i++) lfn[(sequence - 1) * 13 + i] = get16(e + offsets[i]);

            lfn_next = sequence - 1;
            continue;
        }

        // A short entry. Volume labels are not files.
        bool long_name_valid = lfn_parts && lfn_next == 0 && short_checksum(e) == lfn_checksum;

        lfn_parts = 0;

        if(e[11] & FS_ATTR_VOLUME) continue;

        // The short name is upper case, as DOS sees it; the NT flags only shape the name shown without a long one.
        base_memset(out, 0, sizeof(*out));
        fs_short_name_format(e, v->common.device.codepage, out->short_name, sizeof(out->short_name));

        // "." and ".." keep their names; their short form is not a valid 8.3 name to format.
        if(e[0] == '.') { base_strlcpy(out->short_name, e[1] == '.' ? ".." : ".", sizeof(out->short_name)); }

        if(long_name_valid)
        {
            // Long names end at a 0 unit or 0xFFFF padding.
            for(int i = 0; i < LFN_MAX_PARTS * 13; i++)
                if(lfn[i] == 0xFFFF) lfn[i] = 0;

            nls_utf16_to_utf8(lfn, LFN_MAX_PARTS * 13, out->name, sizeof(out->name));
        }
        else if(e[0] == '.')
            base_strlcpy(out->name, out->short_name, sizeof(out->name));
        else
            short_name_text(v, e, out->name, sizeof(out->name));

        out->attributes = e[11];

        // DR-DOS's password: the hidden attribute marks it, the rights are in the FAT32 high cluster word and the hash
        // in the creation time (D238).
        if(v->type != 32 && (e[11] & FS_ATTR_HIDDEN) && get16(e + 20))
        {
            out->drdos_rights = get16(e + 20);
            out->drdos_hash   = get16(e + 14);
            out->attributes   = (uint8_t)(out->attributes & ~FS_ATTR_HIDDEN);
        }

        out->size     = out->attributes & FS_ATTR_DIRECTORY ? 0 : get32(e + 28);
        out->id       = (v->type == 32 ? (uint32_t)get16(e + 20) << 16 : 0) | get16(e + 26);
        out->parent   = d->start;
        out->position = d->index;

        // A ".." entry naming the FAT32 root by number is the root, 0, like everywhere else.
        if(v->type == 32 && out->id == v->root_cluster && (out->attributes & FS_ATTR_DIRECTORY)) out->id = 0;

        decode_time(get16(e + 16), out->drdos_rights ? 0 : get16(e + 14), out->drdos_rights ? 0 : e[13], &out->created);
        decode_time(get16(e + 24), get16(e + 22), 0, &out->modified);
        decode_time(get16(e + 18), 0, 0, &out->accessed);

        d->index++;

        return FS_OK;
    }
}

static fs_status fat_dir_open(fs_volume *volume, const fs_entry *directory, fs_dir **dir)
{
    fat_volume *v = (fat_volume *)volume;

    if(!(directory->attributes & FS_ATTR_DIRECTORY)) return FS_NOT_DIRECTORY;

    fs_dir *d = allocate(v, sizeof(*d));

    if(!d) return FS_NO_MEMORY;

    base_memset(d, 0, sizeof(*d));
    d->volume        = v;
    d->start         = (uint32_t)directory->id;
    d->sector_number = UINT64_MAX;
    d->sector        = allocate(v, v->bytes_per_sector * v->device_per_sector);

    if(!d->sector)
    {
        release(v, d);
        return FS_NO_MEMORY;
    }

    if(d->start && !valid_cluster(v, d->start))
    {
        release(v, d->sector);
        release(v, d);
        return FS_CORRUPT;
    }

    *dir = d;

    return FS_OK;
}

static void fat_dir_close(fs_dir *d)
{
    release(d->volume, d->sector);
    release(d->volume, d);
}

#ifndef FS_READ_ONLY_BUILD
/** Writes back the sector holding the entry dir_entry() last returned. */
static fs_status dir_store(fs_dir *d)
{ return write_sectors(d->volume, d->sector_number, 1, d->sector) ? FS_OK : FS_IO_ERROR; }

/** Opens a directory by its first cluster, 0 for the root. */
static fs_status dir_open_cluster(fat_volume *v, uint32_t start, fs_dir **dir)
{
    fs_entry directory;

    base_memset(&directory, 0, sizeof(directory));
    directory.attributes = FS_ATTR_DIRECTORY;
    directory.id         = start;

    return fat_dir_open(&v->common, &directory, dir);
}

static void encode_time(const fs_time *t, uint16_t *date, uint16_t *time, uint8_t *tenths)
{
    if(!t->year || t->year < 1980)
    {
        *date = *time = 0;

        if(tenths) *tenths = 0;

        return;
    }

    *date = (uint16_t)((t->year - 1980) << 9 | t->month << 5 | t->day);
    *time = (uint16_t)(t->hour << 11 | t->minute << 5 | t->second / 2);

    if(tenths) *tenths = (uint8_t)((t->second & 1) * 100 + t->hundredths);
}

static void now(fat_volume *v, fs_time *time)
{
    base_memset(time, 0, sizeof(*time));

    if(v->common.device.now) v->common.device.now(time);
}

/** Finds @p count free consecutive entries, growing the directory when it is full. */
static fs_status find_free_run(fs_dir *d, uint32_t count, uint32_t *start)
{
    fat_volume *v   = d->volume;
    uint32_t    run = 0;

    for(uint32_t index = 0;; index++)
    {
        uint8_t  *e;
        fs_status status = dir_entry(d, index, &e);

        if(status == FS_END)
        {
            // The fixed root of FAT12/16 cannot grow; other directories get another cluster.
            if(d->start == 0 && v->type != 32) return FS_NO_SPACE;

            uint32_t last = d->start ? d->start : v->root_cluster, cluster = 0, at = 0;

            for(uint32_t next; next_cluster(v, last, &next) == FS_OK; last = next)
                if(++at > v->clusters) return FS_CORRUPT;

            if((status = allocate_cluster(v, last, &cluster)) != FS_OK) return status;
            if((status = zero_cluster(v, cluster)) != FS_OK) return status;

            d->cluster = 0;
            status     = dir_entry(d, index, &e);
        }

        if(status != FS_OK) return status;

        if(e[0] == 0x00 || e[0] == 0xE5)
        {
            if(++run == count)
            {
                *start = index + 1 - count;
                return FS_OK;
            }
        }
        else
            run = 0;
    }
}

typedef struct
{
    fat_volume *volume;
    uint32_t    directory;
} short_search;

/** Tells whether a short name is already used by a file or directory of a directory, for making aliases. */
static bool short_taken(void *context, const uint8_t name[FS_SHORT_NAME])
{
    short_search *search = context;
    fs_dir       *d;
    bool          taken = false;

    if(dir_open_cluster(search->volume, search->directory, &d) != FS_OK) return true;

    for(uint32_t i = 0;; i++)
    {
        uint8_t *e;

        if(dir_entry(d, i, &e) != FS_OK || e[0] == 0x00) break;

        // The volume label is not a name files can meet.
        if(e[0] != 0xE5 && (e[11] & 0x3F) != ATTR_LONG_NAME && !(e[11] & FS_ATTR_VOLUME) &&
           !base_memcmp(e, name, FS_SHORT_NAME))
        {
            taken = true;
            break;
        }
    }

    fat_dir_close(d);

    return taken;
}

/** Checks a long name: no control or reserved characters, not "." or "..", at most 255 UTF-16 units. */
static fs_status clean_name(const char *name, char *out, size_t size, uint16_t *utf16, size_t *units)
{
    size_t length = base_strlen(name);

    // Windows drops trailing dots and spaces.
    while(length && (name[length - 1] == '.' || name[length - 1] == ' ')) length--;

    if(!length || length >= size) return FS_NAME_INVALID;

    for(size_t i = 0; i < length; i++)
    {
        unsigned char c = (unsigned char)name[i];

        if(c < 0x20 || base_strchr("\\/:*?\"<>|", c)) return FS_NAME_INVALID;
    }

    base_memcpy(out, name, length);
    out[length] = '\0';

    *units = nls_utf8_to_utf16(out, utf16, 255);

    return *units == (size_t)-1 ? FS_NAME_INVALID : FS_OK;
}

/** What a new short entry holds. */
typedef struct
{
    uint8_t  attributes;
    uint32_t first;
    uint32_t size;
    fs_time  created;
    fs_time  modified;
    fs_time  accessed;
    uint8_t  case_flags;    ///< The Windows NT flags for a lower case name (0x08) or extension (0x10).
    uint16_t drdos_rights;  ///< DR-DOS's password, on FAT12 and FAT16 (D238).
    uint16_t drdos_hash;
} entry_data;

static void fill_short(fat_volume *v, uint8_t *e, const uint8_t name[FS_SHORT_NAME], const entry_data *data)
{
    uint16_t date, time;
    uint8_t  tenths;

    base_memset(e, 0, ENTRY_SIZE);
    base_memcpy(e, name, FS_SHORT_NAME);
    e[11] = data->attributes;
    encode_time(&data->created, &date, &time, &tenths);
    e[13] = tenths;
    put16(e + 14, time);
    put16(e + 16, date);
    encode_time(&data->accessed, &date, &time, NULL);
    put16(e + 18, date);

    if(v->type == 32) put16(e + 20, data->first >> 16);

    encode_time(&data->modified, &date, &time, NULL);
    put16(e + 22, time);
    put16(e + 24, date);
    put16(e + 26, data->first);
    e[12] = data->case_flags;
    put32(e + 28, data->size);

    if(v->type != 32 && data->drdos_rights)
    {
        e[11] |= FS_ATTR_HIDDEN;
        e[13] = 0;
        put16(e + 14, data->drdos_hash);
        put16(e + 20, data->drdos_rights);
    }
}

typedef enum
{
    SHORT_NONE,        ///< Not an 8.3 name: it needs an alias.
    SHORT_EXACT,       ///< An 8.3 name, its name and extension each in one case.
    SHORT_MIXED_CASE,  ///< An 8.3 name with both cases in its name or its extension.
} short_kind;

/**
 * Tells whether a name is an 8.3 name once its ASCII letters are in upper case, and gives that short name and the NT
 * flags that bring the lower case back.
 */
static short_kind short_form(const fat_volume *v, const char *name, uint8_t short_name[FS_SHORT_NAME], uint8_t *flags)
{
    char   upper[FS_SHORT_UTF8];
    bool   lower[2] = {false, false}, upper_seen[2] = {false, false};
    int    part   = 0;
    size_t length = base_strlen(name);

    if(length >= sizeof(upper)) return SHORT_NONE;

    for(size_t i = 0; i <= length; i++)
    {
        char c = name[i];

        if(c == '.') part = 1;

        if(c >= 'a' && c <= 'z')
        {
            lower[part] = true;
            c           = (char)(c - 'a' + 'A');
        }
        else if(c >= 'A' && c <= 'Z')
            upper_seen[part] = true;

        upper[i] = c;
    }

    if(fs_name_needs_long(upper, v->common.device.codepage) ||
       !fs_short_name_parse(upper, v->common.device.codepage, short_name))
        return SHORT_NONE;

    if((lower[0] && upper_seen[0]) || (lower[1] && upper_seen[1])) return SHORT_MIXED_CASE;

    *flags = (uint8_t)((lower[0] ? 0x08 : 0) | (lower[1] ? 0x10 : 0));

    return SHORT_EXACT;
}

/**
 * Writes the entries of a new name in a directory: long name entries when it needs them, then the short entry.
 * Fills @p made with the new entry.
 */
static fs_status add_entry(fat_volume *v, uint32_t directory, const char *name, const entry_data *data, fs_entry *made)
{
    char     clean[FS_NAME_MAX];
    uint16_t utf16[256];
    size_t   units;
    uint8_t  short_name[FS_SHORT_NAME];

    fs_status status = clean_name(name, clean, sizeof(clean), utf16, &units);

    if(status != FS_OK) return status;

    short_search search  = {v, directory};
    entry_data   written = *data;
    bool         needs_long;

    written.case_flags = 0;
    data               = &written;

    switch(short_form(v, clean, short_name, &written.case_flags))
    {
        case SHORT_EXACT:
            // An 8.3 name whose parts are each in one case needs no long name, as Windows writes them.
            if(short_taken(&search, short_name)) return FS_EXISTS;

            needs_long = false;
            break;
        case SHORT_MIXED_CASE:
            // The long name keeps the case; the short name is the name itself, without a numeric tail, if free.
            needs_long = true;

            if(!short_taken(&search, short_name)) break;

            __attribute__((fallthrough));
        default:
            needs_long = true;

            if(!fs_alias_make(clean, v->common.device.codepage, short_taken, &search, short_name)) return FS_EXISTS;

            break;
    }

    uint32_t parts = needs_long ? (uint32_t)((units + 12) / 13) : 0;
    fs_dir  *d;
    uint32_t start;

    if((status = dir_open_cluster(v, directory, &d)) != FS_OK) return status;

    status = find_free_run(d, parts + 1, &start);

    uint8_t checksum = short_checksum(short_name);

    for(uint32_t i = 0; i < parts && status == FS_OK; i++)
    {
        static const uint8_t offsets[13] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};
        uint32_t             sequence    = parts - i;  // Stored last part first.
        uint8_t             *e;

        if((status = dir_entry(d, start + i, &e)) != FS_OK) break;

        base_memset(e, 0, ENTRY_SIZE);
        e[0]  = (uint8_t)(sequence | (i == 0 ? LFN_LAST : 0));
        e[11] = ATTR_LONG_NAME;
        e[13] = checksum;

        // After the name: one 0 unit, then 0xFFFF padding.
        for(uint32_t c = 0; c < 13; c++)
        {
            size_t   at    = (sequence - 1) * 13 + c;
            uint16_t value = at < units ? utf16[at] : at == units ? 0x0000 : 0xFFFF;

            put16(e + offsets[c], value);
        }

        status = dir_store(d);
    }

    if(status == FS_OK)
    {
        uint8_t *e;

        if((status = dir_entry(d, start + parts, &e)) == FS_OK)
        {
            fill_short(v, e, short_name, data);
            status = dir_store(d);
        }
    }

    fat_dir_close(d);

    if(status != FS_OK) return status;

    base_memset(made, 0, sizeof(*made));
    base_strlcpy(made->name, clean, sizeof(made->name));
    fs_short_name_format(short_name, v->common.device.codepage, made->short_name, sizeof(made->short_name));
    made->attributes = data->attributes;
    made->size       = data->attributes & FS_ATTR_DIRECTORY ? 0 : data->size;
    made->id         = data->first;
    made->parent     = directory;
    made->position   = start + parts;
    made->created    = data->created;
    made->modified   = data->modified;
    made->accessed   = data->accessed;

    if(v->type != 32 && data->drdos_rights)
    {
        made->drdos_rights = data->drdos_rights;
        made->drdos_hash   = data->drdos_hash;
    }

    return FS_OK;
}

/** Marks an entry, and the long name entries that belong to it, deleted. */
static fs_status delete_entries(fat_volume *v, uint32_t directory, uint64_t position)
{
    fs_dir  *d;
    uint8_t *e;

    fs_status status = dir_open_cluster(v, directory, &d);

    if(status != FS_OK) return status;

    if((status = dir_entry(d, (uint32_t)position, &e)) == FS_OK)
    {
        uint8_t checksum = short_checksum(e);

        e[0]   = 0xE5;
        status = dir_store(d);

        for(uint32_t i = (uint32_t)position; i-- > 0 && status == FS_OK;)
        {
            if((status = dir_entry(d, i, &e)) != FS_OK) break;

            if(e[0] == 0xE5 || (e[11] & 0x3F) != ATTR_LONG_NAME || e[13] != checksum) break;

            bool last = e[0] & LFN_LAST;

            e[0]   = 0xE5;
            status = dir_store(d);

            if(last) break;
        }
    }

    fat_dir_close(d);

    return status;
}

/** Rewrites fields of an existing short entry through @p change. */
static fs_status update_entry(fat_volume *v, uint32_t directory, uint64_t position,
                              void (*change)(fat_volume *v, uint8_t *e, const void *context), const void *context)
{
    fs_dir  *d;
    uint8_t *e;

    fs_status status = dir_open_cluster(v, directory, &d);

    if(status != FS_OK) return status;

    if((status = dir_entry(d, (uint32_t)position, &e)) == FS_OK)
    {
        change(v, e, context);
        status = dir_store(d);
    }

    fat_dir_close(d);

    return status;
}

static bool writable(const fat_volume *v) { return !v->common.device.read_only; }

static fs_status fat_create(fs_volume *volume, const fs_entry *directory, const char *name, uint8_t attributes,
                            fs_entry *created)
{
    fat_volume *v = (fat_volume *)volume;
    fs_entry    existing;

    if(!writable(v)) return FS_READ_ONLY;
    if(!(directory->attributes & FS_ATTR_DIRECTORY)) return FS_NOT_DIRECTORY;

    fs_status status = fs_lookup(volume, directory, name, &existing);

    if(status == FS_OK) return FS_EXISTS;
    if(status != FS_NOT_FOUND) return status;

    entry_data data = {.attributes = attributes & (FS_ATTR_READ_ONLY | FS_ATTR_HIDDEN | FS_ATTR_SYSTEM |
                                                   FS_ATTR_DIRECTORY | FS_ATTR_ARCHIVE)};

    now(v, &data.created);
    data.modified = data.accessed = data.created;

    if(!(attributes & FS_ATTR_DIRECTORY)) data.attributes |= FS_ATTR_ARCHIVE;

    // A directory starts with one cluster holding "." and "..".
    if(attributes & FS_ATTR_DIRECTORY)
    {
        if((status = allocate_cluster(v, 0, &data.first)) != FS_OK) return status;

        if((status = zero_cluster(v, data.first)) != FS_OK)
        {
            free_chain(v, data.first);
            return status;
        }

        fs_dir    *d;
        uint8_t   *e;
        entry_data dot = data, dotdot = data;

        dotdot.first = (uint32_t)directory->id;

        if((status = dir_open_cluster(v, data.first, &d)) == FS_OK)
        {
            if((status = dir_entry(d, 0, &e)) == FS_OK)
            {
                fill_short(v, e, (const uint8_t *)".          ", &dot);
                fill_short(v, e + ENTRY_SIZE, (const uint8_t *)"..         ", &dotdot);
                status = dir_store(d);
            }

            fat_dir_close(d);
        }

        if(status != FS_OK)
        {
            free_chain(v, data.first);
            return status;
        }
    }

    status = add_entry(v, (uint32_t)directory->id, name, &data, created);

    if(status != FS_OK && data.first) free_chain(v, data.first);

    return status;
}

/** True when a directory holds nothing but "." and "..". */
static fs_status directory_empty(fat_volume *v, const fs_entry *entry, bool *empty)
{
    fs_dir  *d;
    fs_entry child;

    fs_status status = fat_dir_open(&v->common, entry, &d);

    if(status != FS_OK) return status;

    *empty = true;

    while((status = fat_dir_read(d, &child)) == FS_OK)
        if(base_strcmp(child.short_name, ".") && base_strcmp(child.short_name, ".."))
        {
            *empty = false;
            break;
        }

    fat_dir_close(d);

    return status == FS_END || status == FS_OK ? FS_OK : status;
}

static fs_status fat_remove(fs_volume *volume, const fs_entry *entry)
{
    fat_volume *v = (fat_volume *)volume;

    if(!writable(v)) return FS_READ_ONLY;
    if(entry->name[0] == '\\' && !entry->name[1]) return FS_READ_ONLY;  // The root

    if(entry->attributes & FS_ATTR_DIRECTORY)
    {
        bool      empty;
        fs_status status = directory_empty(v, entry, &empty);

        if(status != FS_OK) return status;
        if(!empty) return FS_NOT_EMPTY;
    }

    fs_status status = delete_entries(v, (uint32_t)entry->parent, entry->position);

    if(status == FS_OK && entry->id) status = free_chain(v, (uint32_t)entry->id);

    return status;
}

static void set_dotdot(fat_volume *v, uint8_t *e, const void *context)
{
    uint32_t parent = *(const uint32_t *)context;

    if(v->type == 32) put16(e + 20, parent >> 16);

    put16(e + 26, parent);
}

static fs_status fat_rename(fs_volume *volume, const fs_entry *entry, const fs_entry *directory, const char *name,
                            fs_entry *renamed)
{
    fat_volume *v = (fat_volume *)volume;
    fs_entry    existing;

    if(!writable(v)) return FS_READ_ONLY;
    if(!(directory->attributes & FS_ATTR_DIRECTORY)) return FS_NOT_DIRECTORY;

    // A directory cannot move into itself or below itself: walk up from the target through "..".
    if(entry->attributes & FS_ATTR_DIRECTORY)
        for(uint32_t up = (uint32_t)directory->id, guard = 0; up && guard <= v->clusters; guard++)
        {
            if(up == entry->id) return FS_NAME_INVALID;

            fs_dir  *d;
            uint8_t *e;

            if(dir_open_cluster(v, up, &d) != FS_OK) break;

            bool ok = dir_entry(d, 1, &e) == FS_OK;

            up = ok ? (v->type == 32 ? (uint32_t)get16(e + 20) << 16 : 0) | get16(e + 26) : 0;

            if(v->type == 32 && up == v->root_cluster) up = 0;

            fat_dir_close(d);
        }

    // Another entry may not have the name; the same one may, to change its case.
    fs_status status = fs_lookup(volume, directory, name, &existing);

    if(status == FS_OK && !(existing.parent == entry->parent && existing.position == entry->position)) return FS_EXISTS;
    if(status != FS_OK && status != FS_NOT_FOUND) return status;

    entry_data data = {entry->attributes,
                       (uint32_t)entry->id,
                       (uint32_t)entry->size,
                       entry->created,
                       entry->modified,
                       entry->accessed,
                       0,
                       entry->drdos_rights,
                       entry->drdos_hash};

    // The old entries go first, so a case-only rename can reuse its own short name.
    if((status = delete_entries(v, (uint32_t)entry->parent, entry->position)) != FS_OK) return status;

    status = add_entry(v, (uint32_t)directory->id, name, &data, renamed);

    // Without room for the new name, the entry goes back where it was rather than being lost.
    if(status != FS_OK)
    {
        fs_entry restored;

        add_entry(v, (uint32_t)entry->parent, entry->name, &data, &restored);
        return status;
    }

    if((entry->attributes & FS_ATTR_DIRECTORY) && entry->parent != directory->id && entry->id)
    {
        uint32_t parent = (uint32_t)directory->id;

        status = update_entry(v, (uint32_t)entry->id, 1, set_dotdot, &parent);
    }

    return status;
}

/** Whether a short entry has DR-DOS's password (D238). */
static bool drdos_protected(const fat_volume *v, const uint8_t *e)
{ return v->type != 32 && (e[11] & FS_ATTR_HIDDEN) && get16(e + 20); }

static void set_attribute_byte(fat_volume *v, uint8_t *e, const void *context)
{
    uint8_t value = *(const uint8_t *)context;

    // The hidden attribute of an entry with a password is its mark, which stays.
    if(drdos_protected(v, e)) value |= FS_ATTR_HIDDEN;

    e[11] = (uint8_t)((e[11] & (FS_ATTR_DIRECTORY | FS_ATTR_VOLUME)) |
                      (value & (FS_ATTR_READ_ONLY | FS_ATTR_HIDDEN | FS_ATTR_SYSTEM | FS_ATTR_ARCHIVE)));
}

typedef struct
{
    uint16_t hash, rights;
} drdos_password;

static void set_drdos_fields(fat_volume *v, uint8_t *e, const void *context)
{
    (void)v;

    const drdos_password *p = context;

    if(p->rights)
    {
        e[11] |= FS_ATTR_HIDDEN;
        e[13] = 0;
        put16(e + 14, p->hash);
    }
    else
    {
        // As DR DOS 6 leaves it: no hidden mark, and a creation time of 0.
        e[11] &= (uint8_t)~FS_ATTR_HIDDEN;
        put16(e + 14, 0);
    }

    put16(e + 20, p->rights);
}

static fs_status fat_set_drdos_password(fs_volume *volume, const fs_entry *entry, uint16_t hash, uint16_t rights)
{
    fat_volume    *v        = (fat_volume *)volume;
    drdos_password password = {hash, rights};

    if(v->type == 32) return FS_UNSUPPORTED;
    if(!entry) return FS_OK;
    if(!writable(v)) return FS_READ_ONLY;
    if(entry->name[0] == '\\' && !entry->name[1]) return FS_UNSUPPORTED;

    return update_entry(v, (uint32_t)entry->parent, entry->position, set_drdos_fields, &password);
}

static fs_status fat_set_attributes(fs_volume *volume, const fs_entry *entry, uint8_t attributes)
{
    fat_volume *v = (fat_volume *)volume;

    if(!writable(v)) return FS_READ_ONLY;
    if(entry->name[0] == '\\' && !entry->name[1]) return FS_UNSUPPORTED;

    return update_entry(v, (uint32_t)entry->parent, entry->position, set_attribute_byte, &attributes);
}

typedef struct
{
    const fs_time *created, *modified, *accessed;
} time_change;

static void set_time_fields(fat_volume *v, uint8_t *e, const void *context)
{
    const time_change *change = context;
    uint16_t           date, time;
    uint8_t            tenths;

    if(change->created)
    {
        encode_time(change->created, &date, &time, &tenths);

        // DR-DOS's password hash is where the creation time would be (D238).
        if(!drdos_protected(v, e))
        {
            e[13] = tenths;
            put16(e + 14, time);
        }

        put16(e + 16, date);
    }

    if(change->accessed)
    {
        encode_time(change->accessed, &date, &time, NULL);
        put16(e + 18, date);
    }

    if(change->modified)
    {
        encode_time(change->modified, &date, &time, NULL);
        put16(e + 22, time);
        put16(e + 24, date);
    }
}

static fs_status fat_set_times(fs_volume *volume, const fs_entry *entry, const fs_time *created,
                               const fs_time *modified, const fs_time *accessed)
{
    fat_volume *v      = (fat_volume *)volume;
    time_change change = {created, modified, accessed};

    if(!writable(v)) return FS_READ_ONLY;
    if(entry->name[0] == '\\' && !entry->name[1]) return FS_UNSUPPORTED;

    return update_entry(v, (uint32_t)entry->parent, entry->position, set_time_fields, &change);
}
#endif

static fs_status fat_root(fs_volume *volume, fs_entry *entry)
{
    (void)volume;

    base_memset(entry, 0, sizeof(*entry));
    entry->name[0]    = '\\';
    entry->attributes = FS_ATTR_DIRECTORY;

    return FS_OK;
}

static fs_status fat_file_open(fs_volume *volume, const fs_entry *entry, fs_file **file)
{
    fat_volume *v = (fat_volume *)volume;
    fs_file    *f = allocate(v, sizeof(*f));

    if(!f) return FS_NO_MEMORY;

    base_memset(f, 0, sizeof(*f));
    f->volume     = v;
    f->first      = (uint32_t)entry->id;
    f->size       = entry->size;
    f->directory  = entry->attributes & FS_ATTR_DIRECTORY;
    f->parent     = (uint32_t)entry->parent;
    f->position   = entry->position;
    f->attributes = entry->attributes;
    f->sector     = allocate(v, v->bytes_per_sector * v->device_per_sector);

    if(!f->sector || (f->first && !valid_cluster(v, f->first)))
    {
        fs_status status = f->sector ? FS_CORRUPT : FS_NO_MEMORY;

        release(v, f->sector);
        release(v, f);
        return status;
    }

    *file = f;

    return FS_OK;
}

static fs_status fat_file_read(fs_file *f, uint64_t offset, void *buffer, size_t length, size_t *done)
{
    fat_volume *v   = f->volume;
    uint8_t    *out = buffer;

    *done = 0;

    if(offset >= f->size) return FS_OK;

    if(length > f->size - offset) length = (size_t)(f->size - offset);

    while(length)
    {
        uint32_t  index  = (uint32_t)(offset / v->cluster_size);
        uint32_t  within = (uint32_t)(offset % v->cluster_size);
        fs_status status = seek_cluster(v, f->first, index, &f->cluster, &f->cluster_index);

        if(status == FS_END) return FS_CORRUPT;  // The chain is shorter than the size says.
        if(status != FS_OK) return status;

        uint64_t sector = cluster_sector(v, f->cluster) + within / v->bytes_per_sector;
        uint32_t skip   = within % v->bytes_per_sector;

        // Whole sectors go straight to the caller, as many as follow each other on the disk; partial ones through the
        // file's sector buffer.
        if(!skip && length >= v->bytes_per_sector)
        {
            uint32_t sectors = sector_run(v, f->cluster, within, length);

            if(!read_sectors(v, sector, sectors, out)) return FS_IO_ERROR;

            uint32_t bytes = sectors * v->bytes_per_sector;

            out += bytes;
            offset += bytes;
            length -= bytes;
            *done += bytes;
            continue;
        }

        if(!read_sectors(v, sector, 1, f->sector)) return FS_IO_ERROR;

        uint32_t bytes = v->bytes_per_sector - skip;

        if(bytes > length) bytes = (uint32_t)length;

        base_memcpy(out, f->sector + skip, bytes);
        out += bytes;
        offset += bytes;
        length -= bytes;
        *done += bytes;
    }

    return FS_OK;
}

#ifndef FS_READ_ONLY_BUILD
/** Makes the chain long enough for @p bytes, allocating the first cluster of an empty file too. */
static fs_status grow_chain(fs_file *f, uint64_t bytes)
{
    fat_volume *v      = f->volume;
    uint64_t    needed = (bytes + v->cluster_size - 1) / v->cluster_size;

    if(!needed) return FS_OK;

    fs_status status;

    if(!f->first)
    {
        if((status = allocate_cluster(v, 0, &f->first)) != FS_OK) return status;

        f->changed = true;
    }

    uint32_t last = f->first, count = 1;

    for(uint32_t next; count < needed && (status = next_cluster(v, last, &next)) == FS_OK; count++) last = next;

    if(count < needed && status != FS_END) return status;

    while(count < needed)
    {
        if((status = allocate_cluster(v, last, &last)) != FS_OK) return status;

        count++;
    }

    return FS_OK;
}

static fs_status write_at(fs_file *f, uint64_t offset, const uint8_t *in, size_t length, size_t *done)
{
    fat_volume *v = f->volume;

    while(length)
    {
        uint32_t  index  = (uint32_t)(offset / v->cluster_size);
        uint32_t  within = (uint32_t)(offset % v->cluster_size);
        fs_status status = seek_cluster(v, f->first, index, &f->cluster, &f->cluster_index);

        if(status != FS_OK) return status == FS_END ? FS_CORRUPT : status;

        uint64_t sector = cluster_sector(v, f->cluster) + within / v->bytes_per_sector;
        uint32_t skip   = within % v->bytes_per_sector;

        if(!skip && length >= v->bytes_per_sector)
        {
            uint32_t sectors = sector_run(v, f->cluster, within, length);

            if(!write_sectors(v, sector, sectors, in)) return FS_IO_ERROR;

            uint32_t bytes = sectors * v->bytes_per_sector;

            in += bytes;
            offset += bytes;
            length -= bytes;
            *done += bytes;
            continue;
        }

        // A partial sector: read, change, write.
        if(!read_sectors(v, sector, 1, f->sector)) return FS_IO_ERROR;

        uint32_t bytes = v->bytes_per_sector - skip;

        if(bytes > length) bytes = (uint32_t)length;

        if(in)
            base_memcpy(f->sector + skip, in, bytes);
        else
            base_memset(f->sector + skip, 0, bytes);

        if(!write_sectors(v, sector, 1, f->sector)) return FS_IO_ERROR;

        if(in) in += bytes;

        offset += bytes;
        length -= bytes;
        *done += bytes;
    }

    return FS_OK;
}

/** Writes zeros from @p from to @p to, a sector at a time. */
static fs_status write_zeros(fs_file *f, uint64_t from, uint64_t to)
{
    fat_volume *v     = f->volume;
    uint8_t    *zeros = allocate(v, v->bytes_per_sector);

    if(!zeros) return FS_NO_MEMORY;

    base_memset(zeros, 0, v->bytes_per_sector);

    fs_status status = FS_OK;

    while(from < to && status == FS_OK)
    {
        size_t chunk = to - from < v->bytes_per_sector ? (size_t)(to - from) : v->bytes_per_sector;
        size_t done  = 0;

        status = write_at(f, from, zeros, chunk, &done);
        from += done;
    }

    release(v, zeros);

    return status;
}

static fs_status fat_file_write(fs_file *f, uint64_t offset, const void *buffer, size_t length, size_t *done)
{
    fat_volume *v = f->volume;

    *done = 0;

    if(!writable(v)) return FS_READ_ONLY;
    if(f->directory) return FS_IS_DIRECTORY;
    if(!length) return FS_OK;

    // FAT files end below 4 GiB.
    if(offset + length > 0xFFFFFFFFULL) return FS_NO_SPACE;

    fs_status status = grow_chain(f, offset + length);

    if(status != FS_OK) return status;

    // Writing past the end first fills the gap with zeros.
    if(offset > f->size && (status = write_zeros(f, f->size, offset)) != FS_OK) return status;

    status = write_at(f, offset, buffer, length, done);

    if(offset + *done > f->size) f->size = offset + *done;

    f->changed = true;

    return status;
}

static fs_status fat_file_truncate(fs_file *f, uint64_t size)
{
    fat_volume *v = f->volume;

    if(!writable(v)) return FS_READ_ONLY;
    if(f->directory) return FS_IS_DIRECTORY;
    if(size > 0xFFFFFFFFULL) return FS_NO_SPACE;

    f->changed = true;

    if(size > f->size)
    {
        fs_status status = grow_chain(f, size);

        if(status == FS_OK) status = write_zeros(f, f->size, size);
        if(status == FS_OK) f->size = size;

        return status;
    }

    uint32_t keep = (uint32_t)((size + v->cluster_size - 1) / v->cluster_size);

    f->size    = size;
    f->cluster = 0;

    if(!f->first) return FS_OK;

    if(!keep)
    {
        fs_status status = free_chain(v, f->first);

        f->first = 0;
        return status;
    }

    uint32_t  last = 0, at = 0, next;
    fs_status status = seek_cluster(v, f->first, keep - 1, &last, &at);

    if(status != FS_OK) return status == FS_END ? FS_OK : status;

    status = next_cluster(v, last, &next);

    if(status == FS_END) return FS_OK;
    if(status != FS_OK) return status;

    if((status = fat_set(v, last, end_of_chain_value(v))) != FS_OK) return status;

    return free_chain(v, next);
}

static void set_size_and_cluster(fat_volume *v, uint8_t *e, const void *context)
{
    const fs_file *f = context;
    fs_time        t;
    uint16_t       date, time;

    if(v->type == 32) put16(e + 20, f->first >> 16);

    put16(e + 26, f->first);
    put32(e + 28, (uint32_t)f->size);
    e[11] |= FS_ATTR_ARCHIVE;

    now(v, &t);
    encode_time(&t, &date, &time, NULL);
    put16(e + 22, time);
    put16(e + 24, date);
    put16(e + 18, date);
}
#endif

#ifndef FS_READ_ONLY_BUILD
/** Writes the entry of a file that changed, from its size and first cluster, stamped now and marked to archive. */
static fs_status fat_file_commit(fs_file *f)
{
    if(!f->changed || !writable(f->volume)) return FS_OK;

    fs_status status = update_entry(f->volume, f->parent, f->position, set_size_and_cluster, f);

    // Until it changes again, closing it has nothing to write.
    if(status == FS_OK) f->changed = false;

    return status;
}
#endif

static void fat_file_close(fs_file *f)
{
#ifndef FS_READ_ONLY_BUILD
    fat_file_commit(f);
#endif

    release(f->volume, f->sector);
    release(f->volume, f);
}

/** Counts the free clusters when the count is not known yet. */
static fs_status count_free(fat_volume *v)
{
    if(v->free_count >= 0) return FS_OK;

    int64_t count = 0;

    for(uint32_t c = 2; c <= v->clusters + 1; c++)
    {
        uint32_t  value;
        fs_status status = fat_get(v, c, &value);

        if(status != FS_OK)
        {
            v->free_count = 0;
            return status;
        }

        if(!value) count++;
    }

    v->free_count = count;

    return FS_OK;
}

static fs_status fat_info(fs_volume *volume, fs_volume_info *info)
{
    fat_volume *v = (fat_volume *)volume;

    base_memset(info, 0, sizeof(*info));
    info->type[0] = 'F';
    info->type[1] = 'A';
    info->type[2] = 'T';
    info->type[3] = (char)('0' + v->type / 10);
    info->type[4] = (char)('0' + v->type % 10);
    // The label's bytes read in the code page the volume has now.
    size_t n = nls_codepage_to_utf8(v->common.device.codepage, (const char *)v->label, v->label_length, info->label,
                                    sizeof(info->label));

    info->label[n]     = '\0';
    info->serial       = v->serial;
    info->cluster_size = v->cluster_size;
    info->clusters     = v->clusters;

    fs_status status = count_free(v);

    info->free_clusters = (uint64_t)v->free_count;

    return status;
}

/** The volume label, from the root directory's label entry or else the boot sector. */
static void read_label(fat_volume *v, const uint8_t *boot_label)
{
    fs_dir  *d;
    fs_entry root;
    uint8_t  label[11];
    bool     found = false;

    base_memcpy(label, boot_label, 11);
    fat_root(&v->common, &root);

    if(fat_dir_open(&v->common, &root, &d) == FS_OK)
    {
        for(uint32_t i = 0;; i++)
        {
            uint8_t *e;

            if(dir_entry(d, i, &e) != FS_OK || e[0] == 0) break;

            if(e[0] != 0xE5 && (e[11] & 0x3F) != ATTR_LONG_NAME && (e[11] & FS_ATTR_VOLUME))
            {
                base_memcpy(label, e, 11);
                found = true;
                break;
            }
        }

        fat_dir_close(d);
    }

    if(!found && !base_memcmp(label, "NO NAME    ", 11)) return;

    // Labels are 11 bytes in the OEM code page, padded with spaces; they are kept as bytes, like short names.
    size_t length = 11;

    while(length && label[length - 1] == ' ') length--;

    base_memcpy(v->label, label, 11);
    v->label_length = (uint8_t)length;
}

#ifndef FS_READ_ONLY_BUILD
/** Rewrites the boot sector, and the FAT32 backup boot sector, through @p change. */
static fs_status boot_update(fat_volume *v, void (*change)(fat_volume *v, uint8_t *boot, const void *context),
                             const void *context)
{
    uint8_t *boot = allocate(v, v->bytes_per_sector);

    if(!boot) return FS_NO_MEMORY;

    fs_status status    = FS_OK;
    uint32_t  copies[2] = {0, v->backup_boot};

    for(uint32_t i = 0; i < 2 && status == FS_OK; i++)
    {
        if(i && !copies[i]) break;

        if(!read_sectors(v, copies[i], 1, boot))
            status = FS_IO_ERROR;
        else
        {
            change(v, boot, context);

            if(!write_sectors(v, copies[i], 1, boot)) status = FS_IO_ERROR;
        }
    }

    release(v, boot);

    return status;
}

static void put_boot_label(fat_volume *v, uint8_t *boot, const void *context)
{ base_memcpy(boot + v->extended + 7, context, 11); }

static void put_boot_serial(fat_volume *v, uint8_t *boot, const void *context)
{ put32(boot + v->extended + 3, *(const uint32_t *)context); }

static void put_label_entry(fat_volume *v, uint8_t *e, const void *context)
{
    entry_data data;

    base_memset(&data, 0, sizeof(data));
    data.attributes = FS_ATTR_VOLUME;
    now(v, &data.modified);
    fill_short(v, e, context, &data);
}

/**
 * Converts a label to its 11 bytes: upper case in the OEM code page, padded with spaces. Labels take the characters of
 * short names and spaces, but no dot.
 */
static fs_status label_bytes(fat_volume *v, const char *label, uint8_t out[FS_SHORT_NAME])
{
    const nls_codepage *codepage = v->common.device.codepage;
    size_t              length = base_strlen(label), n = 0;

    base_memset(out, ' ', FS_SHORT_NAME);

    for(size_t i = 0; i < length;)
    {
        uint8_t bytes[2];
        size_t  count = 0;
        size_t  used  = nls_codepage_encode_utf8(codepage, NULL, label + i, length - i, (char *)bytes, &count);

        if(!used) return FS_NAME_INVALID;

        // A character of two bytes is kept whole and its trail byte as it is (D056).
        if(count == 1) bytes[0] = nls_byte_upper(codepage, bytes[0]);

        if((!fs_short_char_valid(bytes[0]) && bytes[0] != ' ') || n + count > FS_SHORT_NAME) return FS_NAME_INVALID;

        for(size_t k = 0; k < count; k++) out[n++] = bytes[k];

        i += used;
    }

    if(out[0] == ' ' && n) return FS_NAME_INVALID;

    if(out[0] == 0xE5) out[0] = 0x05;

    return FS_OK;
}

/** Finds the label entry of the root directory. */
static fs_status find_label(fs_dir *d, uint32_t *position)
{
    for(uint32_t i = 0;; i++)
    {
        uint8_t  *e;
        fs_status status = dir_entry(d, i, &e);

        if(status != FS_OK) return status == FS_END ? FS_NOT_FOUND : status;

        if(e[0] == 0) return FS_NOT_FOUND;

        if(e[0] != 0xE5 && (e[11] & 0x3F) != ATTR_LONG_NAME && (e[11] & FS_ATTR_VOLUME))
        {
            *position = i;
            return FS_OK;
        }
    }
}

static void read_label(fat_volume *v, const uint8_t *boot_label);

static fs_status fat_set_label(fs_volume *volume, const char *label)
{
    fat_volume *v = (fat_volume *)volume;
    uint8_t     bytes[FS_SHORT_NAME];
    fs_dir     *d;
    uint32_t    position;

    if(!writable(v)) return FS_READ_ONLY;

    fs_status status = label_bytes(v, label, bytes);

    if(status != FS_OK) return status;

    bool empty = bytes[0] == ' ';

    if((status = dir_open_cluster(v, 0, &d)) != FS_OK) return status;

    status = find_label(d, &position);

    if(status == FS_NOT_FOUND && !empty) status = find_free_run(d, 1, &position);

    fat_dir_close(d);

    if(status == FS_NOT_FOUND && empty)
        status = FS_OK;
    else if(status == FS_OK && empty)
        status = delete_entries(v, 0, position);
    else if(status == FS_OK)
        status = update_entry(v, 0, position, put_label_entry, bytes);

    if(status != FS_OK) return status;

    if(v->extended)
    {
        static const uint8_t no_name[FS_SHORT_NAME] = {'N', 'O', ' ', 'N', 'A', 'M', 'E', ' ', ' ', ' ', ' '};

        status = boot_update(v, put_boot_label, empty ? no_name : bytes);
    }

    v->label_length = 0;

    if(!empty)
    {
        if(bytes[0] == 0x05) bytes[0] = 0xE5;

        read_label(v, bytes);
    }

    return status;
}

static fs_status fat_set_serial(fs_volume *volume, uint32_t serial)
{
    fat_volume *v = (fat_volume *)volume;

    if(!writable(v)) return FS_READ_ONLY;

    if(!v->extended) return FS_UNSUPPORTED;

    fs_status status = boot_update(v, put_boot_serial, &serial);

    if(status == FS_OK) v->serial = serial;

    return status;
}

/** Writes the FAT32 FSInfo sector with the free cluster count and the next free cluster hint. */
static fs_status fat_flush(fs_volume *volume)
{
    fat_volume *v = (fat_volume *)volume;

    if(!v->fsinfo_dirty || !writable(v)) return FS_OK;

    v->fsinfo_dirty = false;

    if(v->fsinfo_sector == 0 || v->fsinfo_sector == 0xFFFF) return FS_OK;

    fs_status status = count_free(v);

    if(status != FS_OK) return status;

    uint8_t *sector = allocate(v, v->bytes_per_sector);

    if(!sector) return FS_NO_MEMORY;

    if(!read_sectors(v, v->fsinfo_sector, 1, sector))
        status = FS_IO_ERROR;
    else if(get32(sector) == 0x41615252 && get32(sector + 484) == 0x61417272)
    {
        put32(sector + 488, (uint32_t)v->free_count);
        put32(sector + 492, v->next_free);

        if(!write_sectors(v, v->fsinfo_sector, 1, sector)) status = FS_IO_ERROR;
    }

    release(v, sector);

    return status;
}
#endif

/** Takes the free cluster count and the next free cluster hint from the FAT32 FSInfo sector when they look right. */
static void read_fsinfo(fat_volume *v)
{
    if(v->type != 32 || v->fsinfo_sector == 0 || v->fsinfo_sector == 0xFFFF) return;

    uint8_t *sector = allocate(v, v->bytes_per_sector);

    if(!sector) return;

    if(read_sectors(v, v->fsinfo_sector, 1, sector) && get32(sector) == 0x41615252 && get32(sector + 484) == 0x61417272)
    {
        uint32_t count = get32(sector + 488), hint = get32(sector + 492);

        if(count <= v->clusters) v->free_count = count;
        if(valid_cluster(v, hint)) v->next_free = hint;
    }

    release(v, sector);
}

static fs_status fat_mount(const fs_device *device, fs_volume **volume)
{
    uint8_t *boot = device->allocate(device->sector_size > 512 ? device->sector_size : 512);

    if(!boot) return FS_NO_MEMORY;

    if(!device->read(device->context, 0, 1, boot))
    {
        device->free(boot);
        return FS_IO_ERROR;
    }

    uint32_t bps      = get16(boot + 11);
    uint32_t spc      = boot[13];
    uint32_t reserved = get16(boot + 14);
    uint32_t fats     = boot[16];
    uint32_t roots    = get16(boot + 17);
    uint32_t total    = get16(boot + 19) ? get16(boot + 19) : get32(boot + 32);
    uint32_t fat_size = get16(boot + 22) ? get16(boot + 22) : get32(boot + 36);

    bool plausible = (boot[0] == 0xEB || boot[0] == 0xE9) && bps >= 512 && bps <= 4096 && !(bps & (bps - 1)) && spc &&
                     !(spc & (spc - 1)) && reserved && fats >= 1 && fats <= 4 && fat_size && total &&
                     bps >= device->sector_size && bps % device->sector_size == 0 && boot[21] >= 0xF0;

    if(!plausible)
    {
        device->free(boot);
        return FS_NOT_FS;
    }

    fat_volume *v = device->allocate(sizeof(*v));

    if(!v)
    {
        device->free(boot);
        return FS_NO_MEMORY;
    }

    base_memset(v, 0, sizeof(*v));
    v->common.driver = &fs_fat_driver;
    v->common.device = *device;

    // Short names are read in code page 437 when the device gives none.
    if(!v->common.device.codepage) v->common.device.codepage = nls_codepage_find(437);

    v->bytes_per_sector    = bps;
    v->device_per_sector   = bps / device->sector_size;
    v->sectors_per_cluster = spc;
    v->cluster_size        = bps * spc;
    v->fats                = fats;
    v->fat_sectors         = fat_size;
    v->root_entries        = roots;
    v->fat_start           = reserved;
    v->root_start          = reserved + (uint64_t)fats * fat_size;

    uint32_t root_sectors = (roots * ENTRY_SIZE + bps - 1) / bps;

    v->data_start = v->root_start + root_sectors;

    if(v->data_start >= total || (uint64_t)total * v->device_per_sector > device->sectors)
    {
        device->free(v);
        device->free(boot);
        return FS_NOT_FS;
    }

    // The FAT type follows from the number of clusters alone.
    v->clusters = (uint32_t)((total - v->data_start) / spc);
    v->type     = v->clusters < 4085 ? 12 : v->clusters < 65525 ? 16 : 32;

    const uint8_t *extended = boot + 36;

    if(v->type == 32)
    {
        v->root_cluster  = get32(boot + 44);
        v->fsinfo_sector = get16(boot + 48);
        v->backup_boot   = get16(boot + 50);
        extended         = boot + 64;

        if(v->backup_boot == 0xFFFF || v->backup_boot >= reserved) v->backup_boot = 0;

        if(roots || !valid_cluster(v, v->root_cluster))
        {
            device->free(v);
            device->free(boot);
            return FS_NOT_FS;
        }
    }

    // The FAT must be able to describe every cluster.
    if((uint64_t)fat_size * bps * 8 / (v->type == 12 ? 12 : v->type) < (uint64_t)v->clusters + 2)
    {
        device->free(v);
        device->free(boot);
        return FS_NOT_FS;
    }

    v->free_count = -1;
    v->next_free  = 2;
    v->fat_cache  = device->allocate(bps);
    v->fat_cached = UINT64_MAX;

    if(!v->fat_cache)
    {
        device->free(v);
        device->free(boot);
        return FS_NO_MEMORY;
    }

    // Extended boot signature 0x29: serial number and label follow.
    uint8_t label[11];

    base_memcpy(label, "NO NAME    ", 11);

    if(extended[2] == 0x29)
    {
        v->extended = (uint32_t)(extended - boot);
        v->serial   = get32(extended + 3);
        base_memcpy(label, extended + 7, 11);
    }

    device->free(boot);
    read_label(v, label);
    read_fsinfo(v);

    *volume = &v->common;

    return FS_OK;
}

static void fat_unmount(fs_volume *volume)
{
    fat_volume *v = (fat_volume *)volume;

#ifndef FS_READ_ONLY_BUILD
    // Nothing is left to write after an operation; one that failed halfway may have left its last changes.
    fat_sync(v);
#endif
    release(v, v->fat_cache);
    release(v, v);
}

#ifndef FS_READ_ONLY_BUILD
// The operations that change the FAT end with its sector in memory written (fat_sync()).

static fs_status synced(fat_volume *v, fs_status status)
{ return !fat_sync(v) && status == FS_OK ? FS_IO_ERROR : status; }

static fs_status fat_file_write_synced(fs_file *f, uint64_t offset, const void *buffer, size_t length, size_t *done)
{ return synced(f->volume, fat_file_write(f, offset, buffer, length, done)); }

static fs_status fat_file_truncate_synced(fs_file *f, uint64_t size)
{ return synced(f->volume, fat_file_truncate(f, size)); }

static fs_status fat_create_synced(fs_volume *volume, const fs_entry *directory, const char *name, uint8_t attributes,
                                   fs_entry *created)
{ return synced((fat_volume *)volume, fat_create(volume, directory, name, attributes, created)); }

static fs_status fat_remove_synced(fs_volume *volume, const fs_entry *entry)
{ return synced((fat_volume *)volume, fat_remove(volume, entry)); }

static fs_status fat_rename_synced(fs_volume *volume, const fs_entry *entry, const fs_entry *directory,
                                   const char *name, fs_entry *renamed)
{ return synced((fat_volume *)volume, fat_rename(volume, entry, directory, name, renamed)); }

static fs_status fat_set_label_synced(fs_volume *volume, const char *label)
{ return synced((fat_volume *)volume, fat_set_label(volume, label)); }

static fs_status fat_file_commit_synced(fs_file *f) { return synced(f->volume, fat_file_commit(f)); }

static fs_status fat_flush_synced(fs_volume *volume)
{
    fat_volume *v = (fat_volume *)volume;

    return fat_sync(v) ? fat_flush(volume) : FS_IO_ERROR;
}
#endif

const fs_driver fs_fat_driver = {
    .name         = "FAT",
    .mount        = fat_mount,
    .unmount      = fat_unmount,
    .info         = fat_info,
    .root         = fat_root,
    .dir_open     = fat_dir_open,
    .dir_read     = fat_dir_read,
    .dir_close    = fat_dir_close,
    .file_open    = fat_file_open,
    .file_read    = fat_file_read,
    .file_close   = fat_file_close,
    .file_extents = fat_file_extents,
#ifndef FS_READ_ONLY_BUILD
    .file_write     = fat_file_write_synced,
    .file_truncate  = fat_file_truncate_synced,
    .create         = fat_create_synced,
    .remove         = fat_remove_synced,
    .rename         = fat_rename_synced,
    .set_attributes = fat_set_attributes,
    .set_times      = fat_set_times,
    .set_label      = fat_set_label_synced,
    .set_serial     = fat_set_serial,
    .flush          = fat_flush_synced,

    .set_drdos_password = fat_set_drdos_password,
    .file_commit        = fat_file_commit_synced,
#endif
};