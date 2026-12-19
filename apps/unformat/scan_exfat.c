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
 * @file scan_exfat.c
 * @brief UNFORMAT without an image on exFAT: rebuilds the volume from the directory entry sets left in its data area.
 *
 * exFAT's directories have no "." entries: a cluster whose first entry starts an entry set with a right checksum is
 * taken as a directory's. The directories other directories name, by their stream extension entries, are theirs; the
 * rest are the top ones, whose names went with the old root. Each file is given its clusters from its first on, as
 * its data length needs: exactly those of a contiguous one, and the clusters after its first for one whose FAT chain
 * went with the FAT. The new FAT and allocation bitmap are built on those of the format, which keep its own clusters
 * and those of the files its root holds, and the top directories are put in the root directory as SUBDIR.n (D197).
 */

#include "scan.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DEPTH_MAX 32
#define END       0xFFFFFFFFu

enum
{
    TYPE_BITMAP    = 0x81,
    TYPE_UPCASE    = 0x82,
    TYPE_FILE      = 0x85,
    TYPE_STREAM    = 0xC0,
    TYPE_FILE_NAME = 0xC1,
    FLAG_NO_CHAIN  = 0x02,
};

typedef struct
{
    const fs_device *device;
    uint32_t         sector_size, cluster_sectors, cluster_bytes;
    uint64_t         fat_start, heap_start;
    uint32_t         fat_sectors, clusters, root;
} volume;

/** A directory found: its clusters, one after another from its first. */
typedef struct
{
    uint32_t start, count;
    bool     top, chained, visited;
} directory;

typedef struct
{
    volume       v;
    uint32_t    *fat;        ///< The FAT being built, from the format's.
    uint8_t     *map;        ///< The clusters taken: the allocation bitmap being built.
    bool        *candidate;  ///< Clusters that start with an entry set.
    directory   *dirs;
    uint32_t     dir_count, dir_max;
    uint32_t     bitmap_first, bitmap_count;
    bool         write;
    scan_each    each;
    void        *context;
    scan_result *result;
} scan;

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static uint64_t get64(const uint8_t *p) { return get32(p) | (uint64_t)get32(p + 4) << 32; }

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, (uint16_t)v);
    put16(p + 2, (uint16_t)(v >> 16));
}

static void put64(uint8_t *p, uint64_t v)
{
    put32(p, (uint32_t)v);
    put32(p + 4, (uint32_t)(v >> 32));
}

static bool read_layout(const fs_device *device, volume *v)
{
    uint8_t *boot = malloc(device->sector_size);
    bool     ok   = boot && device->read(device->context, 0, 1, boot) && !memcmp(boot + 3, "EXFAT   ", 8) &&
                    get16(boot + 510) == 0xAA55 && boot[108] >= 9 && boot[108] <= 12 && boot[109] <= 25 - boot[108];

    if(ok)
    {
        v->device          = device;
        v->sector_size     = 1u << boot[108];
        v->cluster_sectors = 1u << boot[109];
        v->cluster_bytes   = v->sector_size * v->cluster_sectors;
        v->fat_start       = get32(boot + 80);
        v->fat_sectors     = get32(boot + 84);
        v->heap_start      = get32(boot + 88);
        v->clusters        = get32(boot + 92);
        v->root            = get32(boot + 96);
        ok                 = v->sector_size == device->sector_size &&
                             v->heap_start + (uint64_t)v->clusters * v->cluster_sectors <= device->sectors &&
                             (uint64_t)(v->clusters + 2) * 4 <= (uint64_t)v->fat_sectors * v->sector_size;
    }

    free(boot);
    return ok;
}

static bool in_volume(const volume *v, uint32_t cluster) { return cluster >= 2 && cluster < v->clusters + 2; }

static uint64_t cluster_sector(const volume *v, uint32_t cluster)
{ return v->heap_start + (uint64_t)(cluster - 2) * v->cluster_sectors; }

static bool clusters_io(const volume *v, uint32_t first, uint32_t count, void *buffer, bool write)
{
    uint64_t sector = cluster_sector(v, first), sectors = (uint64_t)count * v->cluster_sectors;

    return write ? v->device->write(v->device->context, sector, (uint32_t)sectors, buffer)
                 : v->device->read(v->device->context, sector, (uint32_t)sectors, buffer);
}

static bool taken(const scan *s, uint32_t cluster) { return s->map[(cluster - 2) / 8] & 1 << ((cluster - 2) % 8); }

static void take(scan *s, uint32_t cluster) { s->map[(cluster - 2) / 8] |= (uint8_t)(1 << ((cluster - 2) % 8)); }

/**
 * Takes @p count clusters from @p first, chained in the FAT when @p chained; returns how many it got before one was
 * taken already.
 */
static uint32_t claim(scan *s, uint32_t first, uint32_t count, bool chained)
{
    uint32_t got = 0;

    while(got < count && in_volume(&s->v, first + got) && !taken(s, first + got))
    {
        take(s, first + got);

        if(chained && got) s->fat[first + got - 1] = first + got;

        got++;
    }

    if(chained && got) s->fat[first + got - 1] = END;

    return got;
}

static uint16_t set_checksum(const uint8_t *set, uint32_t entries)
{
    uint16_t checksum = 0;

    for(uint32_t i = 0; i < entries * 32; i++)
        if(i != 2 && i != 3) checksum = (uint16_t)(((checksum & 1) ? 0x8000 : 0) + (checksum >> 1) + set[i]);

    return checksum;
}

/** How many entries the set at @p e takes when it is a whole and right file entry set within @p left entries. */
static uint32_t file_set(const uint8_t *e, uint32_t left)
{
    if(e[0] != TYPE_FILE) return 0;

    uint32_t entries = 1u + e[1];

    if(e[1] < 2 || entries > left || e[32] != TYPE_STREAM || e[64] != TYPE_FILE_NAME) return 0;

    return set_checksum(e, entries) == get16(e + 2) ? entries : 0;
}

static directory *find_directory(scan *s, uint32_t start)
{
    for(uint32_t i = 0; i < s->dir_count; i++)
        if(s->dirs[i].start == start) return &s->dirs[i];

    return NULL;
}

static directory *add_directory(scan *s, uint32_t start, uint32_t count, bool chained)
{
    directory *d = find_directory(s, start);

    if(d) return d;

    if(s->dir_count == s->dir_max)
    {
        uint32_t   max  = s->dir_max ? s->dir_max * 2 : 64;
        directory *dirs = realloc(s->dirs, max * sizeof(directory));

        if(!dirs) return NULL;

        s->dirs    = dirs;
        s->dir_max = max;
    }

    d  = &s->dirs[s->dir_count++];
    *d = (directory){.start = start, .count = count, .chained = chained};
    return d;
}

/** The format's FAT and bitmap, with its own clusters: the bitmap, the up-case table and the root directory. */
static scan_status load_format(scan *s)
{
    const volume *v     = &s->v;
    size_t        bytes = (size_t)v->fat_sectors * v->sector_size;
    uint8_t      *fat   = malloc(bytes);
    uint8_t      *root  = malloc(v->cluster_bytes);

    if(!fat || !root)
    {
        free(fat);
        free(root);
        return SCAN_MEMORY;
    }

    scan_status status = SCAN_NOT_FAT;

    if(v->device->read(v->device->context, v->fat_start, v->fat_sectors, fat) &&
       clusters_io(v, v->root, 1, root, false))
    {
        for(uint32_t c = 0; c < v->clusters + 2; c++) s->fat[c] = get32(fat + (size_t)c * 4);

        // The bitmap and the up-case table, contiguous as the format makes them, and the root's chain.
        for(uint32_t at = 0; at < v->cluster_bytes && root[at]; at += 32)
        {
            const uint8_t *e = root + at;

            if(e[0] != TYPE_BITMAP && e[0] != TYPE_UPCASE) continue;

            uint32_t first = get32(e + 20);
            uint32_t count = (uint32_t)((get64(e + 24) + v->cluster_bytes - 1) / v->cluster_bytes);

            for(uint32_t c = first; c < first + count && in_volume(v, c); c++) take(s, c);

            if(e[0] == TYPE_BITMAP)
            {
                s->bitmap_first = first;
                s->bitmap_count = count;
            }
        }

        for(uint32_t c = v->root, n = 0; in_volume(v, c) && n < v->clusters; c = s->fat[c], n++) take(s, c);

        status = s->bitmap_first ? SCAN_OK : SCAN_NOT_FAT;

        // The files the root keeps, such as MIRORSAV.FIL, keep their clusters: the format's bitmap says which.
        uint8_t *map = status == SCAN_OK ? malloc((size_t)s->bitmap_count * v->cluster_bytes) : NULL;

        if(status == SCAN_OK && (!map || !clusters_io(v, s->bitmap_first, s->bitmap_count, map, false)))
            status = map ? SCAN_IO : SCAN_MEMORY;
        else if(map)
            for(size_t i = 0; i < (v->clusters + 7) / 8; i++) s->map[i] |= map[i];

        free(map);
    }

    free(fat);
    free(root);
    return status;
}

/** Finds the clusters that start with an entry set, reading the data area a piece at a time. */
static scan_status find_candidates(scan *s)
{
    const volume *v      = &s->v;
    uint32_t      per    = 256 * 1024 / v->cluster_bytes ? 256 * 1024 / v->cluster_bytes : 1;
    uint8_t      *pieces = malloc((size_t)per * v->cluster_bytes);

    if(!pieces) return SCAN_MEMORY;

    for(uint32_t cluster = 2; cluster < v->clusters + 2; cluster += per)
    {
        uint32_t n = v->clusters + 2 - cluster < per ? v->clusters + 2 - cluster : per;

        if(!clusters_io(v, cluster, n, pieces, false))
        {
            free(pieces);
            return SCAN_IO;
        }

        for(uint32_t i = 0; i < n; i++)
            s->candidate[cluster + i] =
                !taken(s, cluster + i) && file_set(pieces + (size_t)i * v->cluster_bytes, v->cluster_bytes / 32);
    }

    free(pieces);
    return SCAN_OK;
}

/** The directories the found ones name; the rest of the clusters found start the top ones. */
static scan_status find_directories(scan *s)
{
    const volume *v    = &s->v;
    uint8_t      *data = malloc(v->cluster_bytes);
    bool         *held = calloc(v->clusters + 2, sizeof(bool));

    if(!data || !held)
    {
        free(data);
        free(held);
        return SCAN_MEMORY;
    }

    scan_status status = SCAN_OK;

    for(uint32_t c = 2; c < v->clusters + 2 && status == SCAN_OK; c++)
    {
        if(!s->candidate[c]) continue;

        if(!clusters_io(v, c, 1, data, false))
        {
            status = SCAN_IO;
            break;
        }

        for(uint32_t at = 0; at < v->cluster_bytes / 32;)
        {
            const uint8_t *e       = data + at * 32;
            uint32_t       entries = file_set(e, v->cluster_bytes / 32 - at);

            if(!entries)
            {
                at++;
                continue;
            }

            if(get16(e + 4) & FS_ATTR_DIRECTORY)
            {
                uint32_t first = get32(e + 32 + 20);
                uint32_t count = (uint32_t)((get64(e + 32 + 24) + v->cluster_bytes - 1) / v->cluster_bytes);

                if(in_volume(v, first) && count && first != c)
                {
                    if(!add_directory(s, first, count, !(e[33] & FLAG_NO_CHAIN)))
                    {
                        status = SCAN_MEMORY;
                        break;
                    }

                    for(uint32_t k = first; k < first + count && in_volume(v, k); k++) held[k] = true;
                }
            }

            at += entries;
        }
    }

    // A cluster found that no directory holds starts a top one, which goes on while the clusters after it start sets
    // and no directory holds them either.
    for(uint32_t c = 2; c < v->clusters + 2 && status == SCAN_OK; c++)
    {
        if(!s->candidate[c] || held[c]) continue;

        uint32_t count = 1;

        while(in_volume(v, c + count) && s->candidate[c + count] && !held[c + count]) count++;

        directory *d = add_directory(s, c, count, true);

        if(!d)
            status = SCAN_MEMORY;
        else
            d->top = true;

        c += count - 1;
    }

    // Each takes its clusters before the files do.
    for(uint32_t i = 0; i < s->dir_count && status == SCAN_OK; i++)
        s->dirs[i].count = claim(s, s->dirs[i].start, s->dirs[i].count, s->dirs[i].chained);

    free(data);
    free(held);
    return status;
}

/** A set's name, as UTF-8, from its file name entries. */
static void set_name(const uint8_t *e, uint32_t entries, char *out, size_t size)
{
    uint32_t length = e[32 + 3], n = 0;

    for(uint32_t i = 0; i < length && 2 + i / 15 < entries && n + 4 < size; i++)
    {
        uint16_t c = get16(e + (2 + i / 15) * 32 + 2 + (i % 15) * 2);

        if(c < 0x80)
            out[n++] = (char)c;
        else if(c < 0x800)
        {
            out[n++] = (char)(0xC0 | c >> 6);
            out[n++] = (char)(0x80 | (c & 0x3F));
        }
        else
        {
            out[n++] = (char)(0xE0 | c >> 12);
            out[n++] = (char)(0x80 | ((c >> 6) & 0x3F));
            out[n++] = (char)(0x80 | (c & 0x3F));
        }
    }

    out[n] = '\0';
}

/** Gives the files of a directory their clusters, and walks its subdirectories, telling of each. */
static scan_status walk(scan *s, directory *d, const char *path, unsigned depth)
{
    const volume *v = &s->v;

    if(d->visited || depth > DEPTH_MAX || !d->count) return SCAN_OK;

    d->visited = true;

    uint8_t *data = malloc((size_t)d->count * v->cluster_bytes);

    if(!data) return SCAN_MEMORY;

    if(!clusters_io(v, d->start, d->count, data, false))
    {
        free(data);
        return SCAN_IO;
    }

    uint32_t    total   = d->count * v->cluster_bytes / 32;
    bool        changed = false;
    scan_status status  = SCAN_OK;

    for(uint32_t at = 0; at < total && data[at * 32] && status == SCAN_OK;)
    {
        uint8_t *e       = data + at * 32;
        uint32_t entries = file_set(e, total - at);

        if(!entries)
        {
            at++;
            continue;
        }

        char     name[800], inner[1024];
        uint32_t first = get32(e + 32 + 20);
        uint64_t size  = get64(e + 32 + 24);

        set_name(e, entries, name, sizeof(name));
        snprintf(inner, sizeof(inner), "%s\\%s", path, name);
        at += entries;

        if(get16(e + 4) & FS_ATTR_DIRECTORY)
        {
            directory *child = find_directory(s, first);

            if(!child || child->top) continue;

            s->result->directories++;

            if(s->each) s->each(s->context, inner, true, 0, false);

            status = walk(s, child, inner, depth + 1);
            continue;
        }

        uint32_t needed = (uint32_t)((size + v->cluster_bytes - 1) / v->cluster_bytes);
        uint32_t got    = needed && in_volume(v, first) ? claim(s, first, needed, !(e[33] & FLAG_NO_CHAIN)) : 0;
        bool     cut    = got < needed;

        s->result->files++;

        // A file cut keeps what it got: its lengths, and with nothing its first cluster, say so.
        if(cut)
        {
            uint64_t kept = (uint64_t)got * v->cluster_bytes;

            s->result->truncated++;

            if(kept > size) kept = size;

            put64(e + 32 + 24, kept);

            if(get64(e + 32 + 8) > kept) put64(e + 32 + 8, kept);

            if(!got) put32(e + 32 + 20, 0);

            put16(e + 2, set_checksum(e, entries));
            changed = true;
        }

        if(s->each) s->each(s->context, inner, false, size, cut);
    }

    if(status == SCAN_OK && changed && s->write && !clusters_io(v, d->start, d->count, data, true)) status = SCAN_IO;

    free(data);
    return status;
}

/** The entry set of a top directory in the root: SUBDIR.n, its clusters chained in the FAT. */
static void subdir_set(uint8_t *e, const directory *d, uint32_t number, uint32_t cluster_bytes)
{
    char     name[16];
    uint16_t hash = 0;
    uint32_t length;

    length = (uint32_t)snprintf(name, sizeof(name), "SUBDIR.%u", number);
    memset(e, 0, 96);

    e[0] = TYPE_FILE;
    e[1] = 2;
    put16(e + 4, FS_ATTR_DIRECTORY);
    put32(e + 8, 0x00210000);  // 1980-01-01, as the dates went with the old root.
    put32(e + 12, 0x00210000);
    put32(e + 16, 0x00210000);

    uint8_t *stream = e + 32;

    stream[0] = TYPE_STREAM;
    stream[1] = 0x01;  // Allocation possible, chained in the FAT.
    stream[3] = (uint8_t)length;
    put32(stream + 20, d->start);
    put64(stream + 8, (uint64_t)d->count * cluster_bytes);
    put64(stream + 24, (uint64_t)d->count * cluster_bytes);

    uint8_t *names = e + 64;

    names[0] = TYPE_FILE_NAME;

    // The name is in capitals and digits already, as the up-case table leaves them.
    for(uint32_t i = 0; i < length; i++)
    {
        put16(names + 2 + i * 2, (uint8_t)name[i]);
        hash = (uint16_t)(((hash & 1) ? 0x8000 : 0) + (hash >> 1) + (uint8_t)name[i]);
        hash = (uint16_t)(((hash & 1) ? 0x8000 : 0) + (hash >> 1));
    }

    put16(stream + 4, hash);
    put16(e + 2, set_checksum(e, 3));
}

/** Writes the root directory with the top directories after its entries, growing its chain when they need it. */
static scan_status write_root(scan *s)
{
    const volume *v = &s->v;
    uint32_t      chain[256], count = 0;

    for(uint32_t c = v->root; in_volume(v, c) && count < 256; c = s->fat[c]) chain[count++] = c;

    uint32_t tops = 0;

    for(uint32_t i = 0; i < s->dir_count; i++) tops += s->dirs[i].top && s->dirs[i].count;

    uint8_t *data = calloc(count + (tops * 96 + v->cluster_bytes - 1) / v->cluster_bytes + 1, v->cluster_bytes);

    if(!data) return SCAN_MEMORY;

    for(uint32_t i = 0; i < count; i++)
        if(!clusters_io(v, chain[i], 1, data + (size_t)i * v->cluster_bytes, false))
        {
            free(data);
            return SCAN_IO;
        }

    uint32_t used = 0;

    while(used * 32 < count * v->cluster_bytes && data[used * 32]) used++;

    uint32_t number = 1;

    for(uint32_t i = 0; i < s->dir_count; i++)
    {
        if(!s->dirs[i].top || !s->dirs[i].count) continue;

        // More clusters for the root, from the first free ones.
        while((used + 3) * 32 > count * v->cluster_bytes)
        {
            uint32_t c = 2;

            while(in_volume(v, c) && taken(s, c)) c++;

            if(!in_volume(v, c) || count == 256)
            {
                free(data);
                return SCAN_IO;
            }

            take(s, c);
            s->fat[chain[count - 1]] = c;
            s->fat[c]                = END;
            chain[count++]           = c;
        }

        subdir_set(data + used * 32, &s->dirs[i], number++, v->cluster_bytes);
        used += 3;
    }

    for(uint32_t i = 0; i < count; i++)
        if(!clusters_io(v, chain[i], 1, data + (size_t)i * v->cluster_bytes, true))
        {
            free(data);
            return SCAN_IO;
        }

    free(data);
    return SCAN_OK;
}

/** Writes the FAT built, and the allocation bitmap. */
static scan_status write_tables(scan *s)
{
    const volume *v     = &s->v;
    size_t        bytes = (size_t)v->fat_sectors * v->sector_size;
    uint8_t      *fat   = calloc(1, bytes);
    uint8_t      *map   = calloc(s->bitmap_count, v->cluster_bytes);
    bool          ok    = fat && map;

    if(ok)
    {
        for(uint32_t c = 0; c < v->clusters + 2; c++) put32(fat + (size_t)c * 4, s->fat[c]);

        memcpy(map, s->map, (v->clusters + 7) / 8);
        ok = v->device->write(v->device->context, v->fat_start, v->fat_sectors, fat) &&
             clusters_io(v, s->bitmap_first, s->bitmap_count, map, true);
    }

    free(fat);
    free(map);
    return ok ? SCAN_OK : SCAN_IO;
}

scan_status scan_exfat(const fs_device *device, bool write, scan_each each, void *context, scan_result *result)
{
    scan        s      = {.write = write, .each = each, .context = context, .result = result};
    scan_status status = SCAN_OK;

    memset(result, 0, sizeof(*result));

    if(!read_layout(device, &s.v)) return SCAN_NOT_FAT;

    s.fat       = calloc(s.v.clusters + 2, sizeof(uint32_t));
    s.map       = calloc((s.v.clusters + 7) / 8 + 1, 1);
    s.candidate = calloc(s.v.clusters + 2, sizeof(bool));

    if(!s.fat || !s.map || !s.candidate)
        status = SCAN_MEMORY;
    else if((status = load_format(&s)) == SCAN_OK && (status = find_candidates(&s)) == SCAN_OK)
        status = find_directories(&s);

    if(status == SCAN_OK && !s.dir_count) status = SCAN_NONE;

    uint32_t number = 1;

    for(uint32_t i = 0; i < s.dir_count && status == SCAN_OK; i++)
    {
        directory *d = &s.dirs[i];
        char       path[32];

        if(!d->top || !d->count) continue;

        snprintf(path, sizeof(path), "\\SUBDIR.%u", number++);
        result->directories++;

        if(each) each(context, path, true, 0, false);

        status = walk(&s, d, path, 0);
    }

    if(status == SCAN_OK && write && (status = write_root(&s)) == SCAN_OK) status = write_tables(&s);

    free(s.fat);
    free(s.map);
    free(s.candidate);
    free(s.dirs);
    return status;
}