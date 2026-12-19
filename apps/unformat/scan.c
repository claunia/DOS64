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
 * @file scan.c
 * @brief UNFORMAT without an image: rebuilds a FAT volume from the directories left in its data area.
 *
 * A format that keeps the data area, as a safe FORMAT does, empties the FATs and the root directory but leaves every
 * subdirectory where it was: a cluster starting with a "." entry that names it and a ".." entry. The scan finds them,
 * follows each into the clusters after it while they are full of directory entries, and gives every file the
 * clusters from its first one on that its size needs. Those claims make the new FAT. The top directories go in the
 * root directory, named SUBDIR.n, as their names went with the old root; the files that were in the root are lost.
 */

#include "scan.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DEPTH_MAX 32

/** The volume, from its boot sector. */
typedef struct
{
    const fs_device *device;
    uint32_t         sector_size, cluster_sectors, cluster_bytes;
    uint32_t         fats, fat_sectors, root_entries, root_sectors, root_cluster, fsinfo;
    uint64_t         fat_start, root_start, data_start;
    uint32_t         clusters;  ///< Data clusters; numbered from 2.
    int              type;      ///< 12, 16 or 32.
} volume;

/** A subdirectory found: its clusters, one after another from its first. */
typedef struct
{
    uint32_t start, count;
    uint32_t parent;   ///< Its ".." entry's cluster, 0 for the root.
    bool     top;      ///< Goes in the root directory.
    bool     visited;  ///< Walked already.
    uint8_t  dot[32];  ///< Its "." entry, whose dates the root's entry takes.
} directory;

typedef struct
{
    volume       v;
    uint32_t    *owner;  ///< Per cluster: 0 free, else what took it (1 the root, 2 a directory, 3 a file).
    uint32_t    *next;   ///< The chain being built: the FAT.
    directory   *dirs;
    uint32_t     dir_count, dir_max;
    bool         write;  ///< Writes what it rebuilds.
    scan_each    each;
    void        *context;
    scan_result *result;
} scan;

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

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

static bool read_layout(const fs_device *device, volume *v)
{
    uint8_t *boot = malloc(device->sector_size);
    bool     ok   = boot && device->read(device->context, 0, 1, boot);

    if(ok)
    {
        uint32_t bps = get16(boot + 11), spc = boot[13], reserved = get16(boot + 14);
        uint32_t total = get16(boot + 19) ? get16(boot + 19) : get32(boot + 32);

        v->device          = device;
        v->sector_size     = bps;
        v->cluster_sectors = spc;
        v->fats            = boot[16];
        v->root_entries    = get16(boot + 17);
        v->fat_sectors     = get16(boot + 22) ? get16(boot + 22) : get32(boot + 36);
        v->root_sectors    = (v->root_entries * 32 + bps - 1) / (bps ? bps : 1);
        v->fat_start       = reserved;
        v->root_start      = reserved + (uint64_t)v->fats * v->fat_sectors;
        v->data_start      = v->root_start + v->root_sectors;

        ok = get16(boot + 510) == 0xAA55 && bps == device->sector_size && spc && !(spc & (spc - 1)) && v->fats &&
             v->fat_sectors && total > v->data_start && total <= device->sectors;

        if(ok)
        {
            v->cluster_bytes = bps * spc;
            v->clusters      = (uint32_t)((total - v->data_start) / spc);
            v->type          = v->clusters < 4085 ? 12 : v->clusters < 65525 ? 16 : 32;
            v->root_cluster  = v->type == 32 ? get32(boot + 44) : 0;
            v->fsinfo        = v->type == 32 ? get16(boot + 48) : 0;
            ok               = (v->type == 32) == (v->root_entries == 0);
        }
    }

    free(boot);
    return ok;
}

static uint64_t cluster_sector(const volume *v, uint32_t cluster)
{ return v->data_start + (uint64_t)(cluster - 2) * v->cluster_sectors; }

static bool read_cluster(scan *s, uint32_t cluster, uint8_t *buffer)
{ return s->v.device->read(s->v.device->context, cluster_sector(&s->v, cluster), s->v.cluster_sectors, buffer); }

static bool in_volume(const volume *v, uint32_t cluster) { return cluster >= 2 && cluster < v->clusters + 2; }

static uint32_t entry_cluster(const volume *v, const uint8_t *e)
{ return get16(e + 26) | (v->type == 32 ? (uint32_t)get16(e + 20) << 16 : 0); }

/** Whether the cluster starts a subdirectory: a "." entry naming it, then "..". */
static bool starts_directory(const volume *v, uint32_t cluster, const uint8_t *data)
{
    return !memcmp(data, ".          ", 11) && (data[11] & FS_ATTR_DIRECTORY) && entry_cluster(v, data) == cluster &&
           !memcmp(data + 32, "..         ", 11) && (data[43] & FS_ATTR_DIRECTORY);
}

/** Whether a directory entry is one; free ones count. */
static bool valid_entry(const uint8_t *e)
{
    if(e[0] == 0x00 || e[0] == 0xE5) return true;

    if(e[11] == 0x0F) return true;  // A long name's piece.

    if(e[11] & 0xC0) return false;

    for(int i = 0; i < 11; i++)
        if(e[i] < 0x20 || (i && e[i] == '.' && e[0] != '.')) return false;

    return true;
}

/** Whether a whole cluster is directory entries, with something in it. */
static bool looks_like_directory(const volume *v, const uint8_t *data)
{
    if(!data[0]) return false;

    for(uint32_t at = 0; at < v->cluster_bytes; at += 32)
        if(!valid_entry(data + at)) return false;

    return true;
}

/** Whether the cluster's entries go on past it: none is the end mark. */
static bool full(const volume *v, const uint8_t *data)
{
    for(uint32_t at = 0; at < v->cluster_bytes; at += 32)
        if(!data[at]) return false;

    return true;
}

static directory *find_directory(scan *s, uint32_t start)
{
    for(uint32_t i = 0; i < s->dir_count; i++)
        if(s->dirs[i].start == start) return &s->dirs[i];

    return NULL;
}

/** Takes @p count clusters from @p first for @p what, chained; returns how many it got before one was taken. */
static uint32_t claim(scan *s, uint32_t first, uint32_t count, uint32_t what)
{
    uint32_t got = 0;

    while(got < count && in_volume(&s->v, first + got) && !s->owner[first + got])
    {
        s->owner[first + got] = what;

        if(got) s->next[first + got - 1] = first + got;

        got++;
    }

    if(got) s->next[first + got - 1] = UINT32_MAX;  // The end of the chain, written as the type's own.

    return got;
}

/** Finds every subdirectory's first cluster, reading the data area a piece at a time. */
static scan_status find_directories(scan *s)
{
    const volume *v      = &s->v;
    uint32_t      per    = 256 * 1024 / v->cluster_bytes ? 256 * 1024 / v->cluster_bytes : 1;
    uint8_t      *pieces = malloc((size_t)per * v->cluster_bytes);

    if(!pieces) return SCAN_MEMORY;

    for(uint32_t cluster = 2; cluster < v->clusters + 2; cluster += per)
    {
        uint32_t n = v->clusters + 2 - cluster < per ? v->clusters + 2 - cluster : per;

        if(!v->device->read(v->device->context, cluster_sector(v, cluster), n * v->cluster_sectors, pieces))
        {
            free(pieces);
            return SCAN_IO;
        }

        for(uint32_t i = 0; i < n; i++)
        {
            const uint8_t *data = pieces + (size_t)i * v->cluster_bytes;

            if(!starts_directory(v, cluster + i, data)) continue;

            if(s->dir_count == s->dir_max)
            {
                uint32_t   max  = s->dir_max ? s->dir_max * 2 : 64;
                directory *dirs = realloc(s->dirs, max * sizeof(directory));

                if(!dirs)
                {
                    free(pieces);
                    return SCAN_MEMORY;
                }

                s->dirs    = dirs;
                s->dir_max = max;
            }

            directory *d = &s->dirs[s->dir_count++];

            memset(d, 0, sizeof(*d));
            d->start  = cluster + i;
            d->parent = entry_cluster(v, data + 32);
            memcpy(d->dot, data, 32);
        }
    }

    free(pieces);
    return SCAN_OK;
}

/** Each directory's clusters: its first, and those after it while it is full and they look like its entries. */
static scan_status follow_directories(scan *s)
{
    uint8_t *data = malloc(s->v.cluster_bytes);

    if(!data) return SCAN_MEMORY;

    for(uint32_t i = 0; i < s->dir_count; i++)
    {
        directory *d       = &s->dirs[i];
        uint32_t   cluster = d->start;

        if(!claim(s, cluster, 1, 2)) continue;

        d->count = 1;

        for(;;)
        {
            if(!read_cluster(s, cluster, data))
            {
                free(data);
                return SCAN_IO;
            }

            uint32_t following = cluster + 1;

            if(!full(&s->v, data) || !in_volume(&s->v, following) || s->owner[following] ||
               find_directory(s, following))
                break;

            if(!read_cluster(s, following, data))
            {
                free(data);
                return SCAN_IO;
            }

            if(!looks_like_directory(&s->v, data)) break;

            s->owner[following] = 2;
            s->next[cluster]    = following;
            s->next[following]  = UINT32_MAX;
            cluster             = following;
            d->count++;
        }

        // The top ones: the root's, and those whose parent was not found.
        d->top = d->parent == 0 || d->parent == s->v.root_cluster || !find_directory(s, d->parent);
    }

    free(data);
    return SCAN_OK;
}

/** "NAME.EXT" from an entry's 8.3 name. */
static void short_name(const uint8_t *e, char *out)
{
    int n = 0;

    for(int i = 0; i < 8 && e[i] != ' '; i++) out[n++] = (char)(i == 0 && e[i] == 0x05 ? 0xE5 : e[i]);

    if(e[8] != ' ')
    {
        out[n++] = '.';

        for(int i = 8; i < 11 && e[i] != ' '; i++) out[n++] = (char)e[i];
    }

    out[n] = '\0';
}

/** Gives the files of a directory their clusters, and walks its subdirectories, telling of each. */
static scan_status walk(scan *s, directory *d, const char *path, unsigned depth)
{
    const volume *v = &s->v;

    if(d->visited || depth > DEPTH_MAX) return SCAN_OK;

    d->visited = true;

    uint8_t *data = malloc(v->cluster_bytes);

    if(!data) return SCAN_MEMORY;

    uint32_t cluster = d->start;

    for(uint32_t c = 0; c < d->count; c++, cluster = s->next[cluster])
    {
        bool changed = false;

        if(!read_cluster(s, cluster, data))
        {
            free(data);
            return SCAN_IO;
        }

        for(uint32_t at = 0; at < v->cluster_bytes; at += 32)
        {
            uint8_t *e = data + at;

            if(!e[0]) break;

            if(e[0] == 0xE5 || e[11] == 0x0F || (e[11] & FS_ATTR_VOLUME) || e[0] == '.') continue;

            char name[16], inner[600];

            short_name(e, name);
            snprintf(inner, sizeof(inner), "%s\\%s", path, name);

            uint32_t first = entry_cluster(v, e);

            if(e[11] & FS_ATTR_DIRECTORY)
            {
                directory *child = find_directory(s, first);

                if(!child || child->top) continue;

                s->result->directories++;

                if(s->each) s->each(s->context, inner, true, 0, false);

                scan_status status = walk(s, child, inner, depth + 1);

                if(status != SCAN_OK)
                {
                    free(data);
                    return status;
                }

                continue;
            }

            uint64_t size   = get32(e + 28);
            uint32_t needed = (uint32_t)((size + v->cluster_bytes - 1) / v->cluster_bytes);
            uint32_t got    = needed && in_volume(v, first) ? claim(s, first, needed, 3) : 0;
            bool     cut    = got < needed;

            s->result->files++;

            // A file cut keeps what it got: its size, and with nothing its first cluster, say so.
            if(cut)
            {
                s->result->truncated++;

                uint64_t kept = (uint64_t)got * v->cluster_bytes;

                put32(e + 28, (uint32_t)(kept < size ? kept : size));

                if(!got)
                {
                    put16(e + 26, 0);
                    put16(e + 20, 0);
                }

                changed = true;
            }

            if(s->each) s->each(s->context, inner, false, size, cut);
        }

        if(changed && s->write &&
           !v->device->write(v->device->context, cluster_sector(v, cluster), v->cluster_sectors, data))
        {
            free(data);
            return SCAN_IO;
        }
    }

    free(data);
    return SCAN_OK;
}

/** The FAT's entry for a cluster in the chain built: the end mark of the type for the chain's last. */
static uint32_t fat_value(const volume *v, uint32_t next)
{
    if(next != UINT32_MAX) return next;

    return v->type == 12 ? 0xFFF : v->type == 16 ? 0xFFFF : 0x0FFFFFFF;
}

/** Writes the FAT built into every copy, keeping its first two entries. */
static bool write_fats(scan *s)
{
    const volume *v     = &s->v;
    size_t        bytes = (size_t)v->fat_sectors * v->sector_size;
    uint8_t      *fat   = calloc(1, bytes);
    bool          ok    = fat && v->device->read(v->device->context, v->fat_start, 1, fat);

    if(ok)
    {
        uint8_t head[8];

        memcpy(head, fat, sizeof(head));
        memset(fat, 0, bytes);
        memcpy(fat, head, v->type == 12 ? 3 : v->type == 16 ? 4 : 8);

        for(uint32_t c = 2; c < v->clusters + 2; c++)
        {
            if(!s->owner[c]) continue;

            uint32_t value = fat_value(v, s->next[c]);

            if(v->type == 32)
                put32(fat + (size_t)c * 4, value);
            else if(v->type == 16)
                put16(fat + (size_t)c * 2, (uint16_t)value);
            else
            {
                uint8_t *p = fat + c + c / 2;

                if(c & 1)
                {
                    p[0] = (uint8_t)((p[0] & 0x0F) | (value & 0x0F) << 4);
                    p[1] = (uint8_t)(value >> 4);
                }
                else
                {
                    p[0] = (uint8_t)value;
                    p[1] = (uint8_t)((p[1] & 0xF0) | ((value >> 8) & 0x0F));
                }
            }
        }

        for(uint32_t copy = 0; ok && copy < v->fats; copy++)
            ok = v->device->write(v->device->context, v->fat_start + (uint64_t)copy * v->fat_sectors, v->fat_sectors,
                                  fat);
    }

    free(fat);
    return ok;
}

/** A root directory entry for a top directory found, SUBDIR.n, with the dates of its "." entry. */
static void subdir_entry(uint8_t *e, const directory *d, uint32_t number, int type)
{
    char name[12];

    snprintf(name, sizeof(name), "SUBDIR  %-3u", number);
    memcpy(e, d->dot, 32);
    memcpy(e, name, 11);
    e[11] = FS_ATTR_DIRECTORY;
    put16(e + 26, (uint16_t)d->start);
    put16(e + 20, type == 32 ? (uint16_t)(d->start >> 16) : 0);
    put32(e + 28, 0);
}

/** Points a top directory's ".." at the root, as one whose parent was not found named another. */
static bool parent_to_root(scan *s, directory *d)
{
    uint8_t *data = malloc(s->v.cluster_bytes);
    bool     ok   = data && read_cluster(s, d->start, data);

    if(ok && (get16(data + 32 + 26) || get16(data + 32 + 20)))
    {
        put16(data + 32 + 26, 0);
        put16(data + 32 + 20, 0);
        ok = s->v.device->write(s->v.device->context, cluster_sector(&s->v, d->start), s->v.cluster_sectors, data);
    }

    free(data);
    return ok;
}

/** Writes the root directory: its label, kept, and the top directories. */
static bool write_root(scan *s, uint32_t *root_clusters, uint32_t root_count)
{
    const volume *v = &s->v;
    uint64_t      bytes =
        v->type == 32 ? (uint64_t)root_count * v->cluster_bytes : (uint64_t)v->root_sectors * v->sector_size;
    uint8_t *root   = calloc(1, (size_t)bytes);
    uint8_t *first  = malloc(v->sector_size);
    uint64_t sector = v->type == 32 ? cluster_sector(v, root_clusters[0]) : v->root_start;
    uint32_t used = 0, number = 1;
    bool     ok = root && first && v->device->read(v->device->context, sector, 1, first);

    // The label the format wrote, if any.
    for(uint32_t at = 0; ok && at < v->sector_size && first[at]; at += 32)
        if(first[at] != 0xE5 && first[at + 11] == FS_ATTR_VOLUME) memcpy(root + (size_t)used++ * 32, first + at, 32);

    for(uint32_t i = 0; ok && i < s->dir_count; i++)
    {
        directory *d = &s->dirs[i];

        if(!d->top || !d->count) continue;

        if((uint64_t)(used + 1) * 32 > bytes) break;

        subdir_entry(root + (size_t)used++ * 32, d, number++, v->type);
    }

    if(ok && v->type == 32)
        for(uint32_t c = 0; ok && c < root_count; c++)
            ok = v->device->write(v->device->context, cluster_sector(v, root_clusters[c]), v->cluster_sectors,
                                  root + (size_t)c * v->cluster_bytes);
    else if(ok)
        ok = v->device->write(v->device->context, v->root_start, v->root_sectors, root);

    free(root);
    free(first);
    return ok;
}

/** FAT32's FSInfo: the free clusters counted again, the next free one unknown. */
static bool write_fsinfo(scan *s)
{
    const volume *v    = &s->v;
    uint8_t      *info = malloc(v->sector_size);
    bool          ok   = info && v->device->read(v->device->context, v->fsinfo, 1, info);

    if(ok && get32(info) == 0x41615252)
    {
        uint32_t free_clusters = 0;

        for(uint32_t c = 2; c < v->clusters + 2; c++) free_clusters += !s->owner[c];

        put32(info + 488, free_clusters);
        put32(info + 492, 0xFFFFFFFF);
        ok = v->device->write(v->device->context, v->fsinfo, 1, info);
    }

    free(info);
    return ok;
}

scan_status scan_fat(const fs_device *device, bool write, scan_each each, void *context, scan_result *result)
{
    scan        s      = {.write = write, .each = each, .context = context, .result = result};
    scan_status status = SCAN_OK;
    uint32_t    root_clusters[64], root_count = 0;

    memset(result, 0, sizeof(*result));

    if(!read_layout(device, &s.v)) return SCAN_NOT_FAT;

    s.owner = calloc(s.v.clusters + 2, sizeof(uint32_t));
    s.next  = calloc(s.v.clusters + 2, sizeof(uint32_t));

    if(!s.owner || !s.next)
    {
        status = SCAN_MEMORY;
        goto done;
    }

    // FAT32's root directory keeps the cluster the format gave it, before anything else claims it.
    if(s.v.type == 32)
    {
        if(!claim(&s, s.v.root_cluster, 1, 1))
        {
            status = SCAN_NOT_FAT;
            goto done;
        }

        root_clusters[root_count++] = s.v.root_cluster;
    }

    if((status = find_directories(&s)) != SCAN_OK || (status = follow_directories(&s)) != SCAN_OK) goto done;

    if(!s.dir_count)
    {
        status = SCAN_NONE;
        goto done;
    }

    // The tree, from the top directories, in the order they are on the disk.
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

    if(status != SCAN_OK || !write) goto done;

    // FAT32's root grows into free clusters when the top directories do not fit in its cluster.
    uint32_t per_cluster = s.v.cluster_bytes / 32, wanted = number;

    for(uint32_t c = 2; s.v.type == 32 && root_count * per_cluster < wanted && root_count < 64 && c < s.v.clusters + 2;
        c++)
        if(!s.owner[c])
        {
            s.owner[c]                            = 1;
            s.next[root_clusters[root_count - 1]] = c;
            s.next[c]                             = UINT32_MAX;
            root_clusters[root_count++]           = c;
        }

    for(uint32_t i = 0; i < s.dir_count && status == SCAN_OK; i++)
        if(s.dirs[i].top && s.dirs[i].count && !parent_to_root(&s, &s.dirs[i])) status = SCAN_IO;

    if(status == SCAN_OK &&
       (!write_root(&s, root_clusters, root_count) || !write_fats(&s) || (s.v.type == 32 && !write_fsinfo(&s))))
        status = SCAN_IO;

done:
    free(s.owner);
    free(s.next);
    free(s.dirs);
    return status;
}