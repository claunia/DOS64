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
 * @brief The exFAT filesystem, read only.
 *
 * Mounting checks the main boot region and its checksum, then finds the allocation bitmap, the up-case table and the
 *  * label in the root directory. Entry ids are first cluster numbers with bit 32 set when the data is contiguous
 *  * (NoFatChain); the root directory has its own cluster. An entry's position is the index of its file entry in the
 *  * parent directory. Data past the valid data length reads as zeros. Entry sets whose checksum does not match are
 *  * skipped. exFAT keeps no 8.3 names, so listings give aliases as on CDs.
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

#define CONTIGUOUS_ID (1ull << 32)  ///< In entry ids: the clusters follow one another, without FAT chain.

#define END_OF_CHAIN 0xFFFFFFF8  ///< FAT values from here up end a chain; 0xFFFFFFF7 marks a bad cluster.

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
} exfat_volume;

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

struct fs_dir
{
    exfat_volume *volume;
    chain         data;
    uint32_t      index;  ///< Next entry to read.
    uint8_t      *sector;
    uint64_t      sector_number;  ///< Held in sector, or UINT64_MAX.
    fs_alias_list aliases;
};

struct fs_file
{
    exfat_volume *volume;
    chain         data;
    uint64_t      valid;  ///< Valid data length; the rest reads as zeros.
    uint8_t      *sector;
    uint64_t      sector_number;
};

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p) { return (uint32_t)get16(p) | (uint32_t)get16(p + 2) << 16; }

static uint64_t get64(const uint8_t *p) { return (uint64_t)get32(p) | (uint64_t)get32(p + 4) << 32; }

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

static bool valid_cluster(const exfat_volume *v, uint32_t cluster)
{ return cluster >= 2 && cluster <= v->clusters + 1; }

static uint64_t cluster_sector(const exfat_volume *v, uint32_t cluster)
{ return v->heap_start + (uint64_t)(cluster - 2) * v->sectors_per_cluster; }

static fs_status fat_get(exfat_volume *v, uint32_t cluster, uint32_t *value)
{
    uint64_t offset = (uint64_t)cluster * 4;
    uint64_t sector = v->fat_start + offset / v->bytes_per_sector;

    if(sector != v->fat_cached)
    {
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
        size_t   part   = v->cluster_size - within;

        if(part > length) part = length;
        if(part > valid - offset) part = (size_t)(valid - offset);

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

static fs_status open_dir(exfat_volume *v, uint64_t id, uint64_t size, fs_dir **dir)
{
    fs_dir *d = allocate(v, sizeof(*d));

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

static fs_status exfat_dir_open(fs_volume *volume, const fs_entry *directory, fs_dir **dir)
{
    if(!(directory->attributes & FS_ATTR_DIRECTORY)) return FS_NOT_DIRECTORY;

    return open_dir((exfat_volume *)volume, directory->id, directory->size, dir);
}

static void exfat_dir_close(fs_dir *d)
{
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

        if(status != FS_OK) return status;

        if(e[0] == TYPE_END) return FS_END;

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
        entry->parent = d->data.first | (d->data.contiguous ? CONTIGUOUS_ID : 0);

        return fs_alias_give(&d->aliases, &d->volume->common.device, entry, entry->name);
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

    // The valid data length is in the stream extension entry, right after the file entry.
    fs_dir   *parent;
    uint8_t  *e;
    fs_status status = open_dir(v, entry->parent, 0, &parent);

    if(status != FS_OK) return status;

    uint64_t valid = 0;

    if((status = dir_entry(parent, (uint32_t)entry->position + 1, &e)) == FS_OK)
    {
        if(e[0] == TYPE_STREAM)
            valid = get64(e + 8);
        else
            status = FS_CORRUPT;
    }

    exfat_dir_close(parent);

    if(status != FS_OK) return status == FS_END ? FS_CORRUPT : status;

    fs_file *f = allocate(v, sizeof(*f));

    if(!f) return FS_NO_MEMORY;

    base_memset(f, 0, sizeof(*f));
    f->volume        = v;
    f->valid         = valid < entry->size ? valid : entry->size;
    f->sector_number = UINT64_MAX;
    f->sector        = allocate(v, v->bytes_per_sector);
    chain_start(&f->data, entry->id, entry->size);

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

static void exfat_file_close(fs_file *f)
{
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

    release(v, v->upcase);
    release(v, v->fat_cache);
    release(v, v);
}

static fs_status exfat_mount(const fs_device *device, fs_volume **volume)
{
    uint8_t *boot = device->allocate(device->sector_size > 512 ? device->sector_size : 512);

    if(!boot) return FS_NO_MEMORY;

    if(!device->read(device->context, 0, 1, boot))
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
                     (1u << bps_shift) % device->sector_size == 0;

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
    v->common.driver       = &fs_exfat_driver;
    v->common.device       = *device;
    v->bytes_per_sector    = 1u << bps_shift;
    v->device_per_sector   = v->bytes_per_sector / device->sector_size;
    v->sectors_per_cluster = 1u << spc_shift;
    v->cluster_size        = v->bytes_per_sector << spc_shift;

    uint64_t length      = get64(boot + 72);
    uint32_t fat_offset  = get32(boot + 80);
    uint32_t fat_length  = get32(boot + 84);
    uint32_t heap_offset = get32(boot + 88);
    uint32_t fats        = boot[110];

    v->clusters     = get32(boot + 92);
    v->root_cluster = get32(boot + 96);
    v->serial       = get32(boot + 100);
    v->fat_start    = fat_offset;
    v->heap_start   = heap_offset;
    v->free_count   = -1;
    v->fat_cached   = UINT64_MAX;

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

    // The main boot region: twelve sectors, the last holding the checksum of the others.
    uint8_t  *region = allocate(v, 12 * v->bytes_per_sector);
    fs_status status = FS_OK;

    if(!region || !(v->fat_cache = allocate(v, v->bytes_per_sector)))
        status = FS_NO_MEMORY;
    else if(!read_sectors(v, 0, 12, region))
        status = FS_IO_ERROR;
    else if(!boot_checksum_valid(region, v->bytes_per_sector))
        status = FS_CORRUPT;

    release(v, region);

    if(status == FS_OK) status = read_root_entries(v);

    if(status != FS_OK)
    {
        exfat_unmount(&v->common);
        return status;
    }

    *volume = &v->common;

    return FS_OK;
}

const fs_driver fs_exfat_driver = {
    .name       = "exFAT",
    .mount      = exfat_mount,
    .unmount    = exfat_unmount,
    .info       = exfat_info,
    .root       = exfat_root,
    .dir_open   = exfat_dir_open,
    .dir_read   = exfat_dir_read,
    .dir_close  = exfat_dir_close,
    .file_open  = exfat_file_open,
    .file_read  = exfat_file_read,
    .file_close = exfat_file_close,
};