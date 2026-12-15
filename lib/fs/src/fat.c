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
    char      label[12];

    uint8_t *fat_cache;
    uint64_t fat_cached;  ///< FAT sector held in fat_cache, or UINT64_MAX.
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

/** Reads one byte of the first FAT. */
static bool fat_byte(fat_volume *v, uint64_t offset, uint8_t *byte)
{
    uint64_t sector = v->fat_start + offset / v->bytes_per_sector;

    if(sector != v->fat_cached)
    {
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

/** Follows a chain one step. FS_END marks the end of the chain; anything not a valid cluster is corruption. */
static fs_status next_cluster(fat_volume *v, uint32_t cluster, uint32_t *next)
{
    fs_status status = fat_get(v, cluster, next);

    if(status != FS_OK) return status;

    if(end_of_chain(v, *next)) return FS_END;

    return valid_cluster(v, *next) ? FS_OK : FS_CORRUPT;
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

        base_memset(out, 0, sizeof(*out));
        short_name_text(v, e, out->short_name, sizeof(out->short_name));

        // "." and ".." keep their names; their short form is not a valid 8.3 name to format.
        if(e[0] == '.') { base_strlcpy(out->short_name, e[1] == '.' ? ".." : ".", sizeof(out->short_name)); }

        if(long_name_valid)
        {
            // Long names end at a 0 unit or 0xFFFF padding.
            for(int i = 0; i < LFN_MAX_PARTS * 13; i++)
                if(lfn[i] == 0xFFFF) lfn[i] = 0;

            nls_utf16_to_utf8(lfn, LFN_MAX_PARTS * 13, out->name, sizeof(out->name));
        }
        else
            base_strlcpy(out->name, out->short_name, sizeof(out->name));

        out->attributes = e[11];
        out->size       = out->attributes & FS_ATTR_DIRECTORY ? 0 : get32(e + 28);
        out->id         = (v->type == 32 ? (uint32_t)get16(e + 20) << 16 : 0) | get16(e + 26);
        out->parent     = d->start;
        out->position   = d->index;

        // A ".." entry naming the FAT32 root by number is the root, 0, like everywhere else.
        if(v->type == 32 && out->id == v->root_cluster && (out->attributes & FS_ATTR_DIRECTORY)) out->id = 0;

        decode_time(get16(e + 16), get16(e + 14), e[13], &out->created);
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
    f->volume    = v;
    f->first     = (uint32_t)entry->id;
    f->size      = entry->size;
    f->directory = entry->attributes & FS_ATTR_DIRECTORY;
    f->sector    = allocate(v, v->bytes_per_sector * v->device_per_sector);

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

        // Whole sectors go straight to the caller; partial ones through the file's sector buffer.
        if(!skip && length >= v->bytes_per_sector)
        {
            uint32_t sectors = (uint32_t)(length / v->bytes_per_sector);
            uint32_t left    = v->sectors_per_cluster - within / v->bytes_per_sector;

            if(sectors > left) sectors = left;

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

static void fat_file_close(fs_file *f)
{
    release(f->volume, f->sector);
    release(f->volume, f);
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
    base_strlcpy(info->label, v->label, sizeof(info->label));
    info->serial       = v->serial;
    info->cluster_size = v->cluster_size;
    info->clusters     = v->clusters;

    for(uint32_t c = 2; c <= v->clusters + 1; c++)
    {
        uint32_t  value;
        fs_status status = fat_get(v, c, &value);

        if(status != FS_OK) return status;

        if(!value) info->free_clusters++;
    }

    return FS_OK;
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

    // Labels are 11 bytes in the OEM code page, padded with spaces.
    size_t length = 11;

    while(length && label[length - 1] == ' ') length--;

    char   text[64];
    size_t n = 0;

    for(size_t i = 0; i < length && n + 4 < sizeof(text); i++)
        n += nls_utf8_encode(nls_byte_to_unicode(v->common.device.codepage, label[i]), text + n);

    text[n] = '\0';
    base_strlcpy(v->label, text, sizeof(v->label));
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
    v->common.driver       = &fs_fat_driver;
    v->common.device       = *device;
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
        extended         = boot + 64;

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
        v->serial = get32(extended + 3);
        base_memcpy(label, extended + 7, 11);
    }

    device->free(boot);
    read_label(v, label);

    *volume = &v->common;

    return FS_OK;
}

static void fat_unmount(fs_volume *volume)
{
    fat_volume *v = (fat_volume *)volume;

    release(v, v->fat_cache);
    release(v, v);
}

const fs_driver fs_fat_driver = {
    .name       = "FAT",
    .mount      = fat_mount,
    .unmount    = fat_unmount,
    .info       = fat_info,
    .root       = fat_root,
    .dir_open   = fat_dir_open,
    .dir_read   = fat_dir_read,
    .dir_close  = fat_dir_close,
    .file_open  = fat_file_open,
    .file_read  = fat_file_read,
    .file_close = fat_file_close,
};