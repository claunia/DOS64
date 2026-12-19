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
 * @file volume.c
 * @brief DEFRAG's model of a FAT or exFAT volume.
 *
 * The FAT is read whole into next[], each cluster's successor, with END for the last of a chain; exFAT's clusters in
 * use are its allocation bitmap's, as a contiguous file's are not chained in its FAT. The directories are walked from
 * the root: each file and directory becomes an object with its clusters in order, and owner[] says whose each cluster
 * is. An object knows the directory its entry is in and the entry's offset there, which moving it rewrites.
 */

#include "volume.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define END       0xFFFFFFFFu  ///< next[] of the last cluster of a chain.
#define DEPTH_MAX 64

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static uint64_t get64(const uint8_t *p) { return get32(p) | (uint64_t)get32(p + 4) << 32; }

static bool in_volume(const volume *v, uint32_t c) { return c >= 2 && c < v->clusters + 2; }

static bool read_layout(const fs_device *device, volume *v)
{
    uint8_t *boot = malloc(device->sector_size);
    bool     ok   = boot && device->read(device->context, 0, 1, boot) && get16(boot + 510) == 0xAA55;

    if(ok && !memcmp(boot + 3, "EXFAT   ", 8))
    {
        v->type            = VOLUME_EXFAT;
        v->sector_size     = 1u << boot[108];
        v->cluster_sectors = 1u << (boot[109] & 31);
        v->fat_start       = get32(boot + 80);
        v->fat_sectors     = get32(boot + 84);
        v->fats            = boot[110] ? boot[110] : 1;
        v->data_start      = get32(boot + 88);
        v->clusters        = get32(boot + 92);
        v->root_cluster    = get32(boot + 96);
    }
    else if(ok)
    {
        uint32_t bps = get16(boot + 11), spc = boot[13], reserved = get16(boot + 14);
        uint32_t entries = get16(boot + 17), total = get16(boot + 19) ? get16(boot + 19) : get32(boot + 32);

        v->sector_size     = bps;
        v->cluster_sectors = spc;
        v->fats            = boot[16];
        v->fat_sectors     = get16(boot + 22) ? get16(boot + 22) : get32(boot + 36);
        v->fat_start       = reserved;
        v->root_start      = reserved + (uint64_t)v->fats * v->fat_sectors;
        v->root_sectors    = bps ? (entries * 32 + bps - 1) / bps : 0;
        v->data_start      = v->root_start + v->root_sectors;
        ok                 = bps && spc && !(spc & (spc - 1)) && v->fats && v->fat_sectors && total > v->data_start;

        if(ok)
        {
            v->clusters     = (uint32_t)((total - v->data_start) / spc);
            v->type         = v->clusters < 4085 ? 12 : v->clusters < 65525 ? 16 : 32;
            v->root_cluster = v->type == 32 ? get32(boot + 44) : 0;
        }
    }

    free(boot);
    return ok && v->sector_size == device->sector_size && v->clusters;
}

/** next[] from the FAT, and bad clusters marked in owner[]. */
static bool read_fat(volume *v)
{
    size_t   bytes = (size_t)v->fat_sectors * v->sector_size;
    uint8_t *fat   = malloc(bytes);

    if(!fat || !v->device->read(v->device->context, v->fat_start, v->fat_sectors, fat))
    {
        free(fat);
        return false;
    }

    uint32_t bad = v->type == 12 ? 0xFF7 : v->type == 16 ? 0xFFF7 : v->type == 32 ? 0x0FFFFFF7 : 0xFFFFFFF7;
    uint32_t eoc = v->type == 12 ? 0xFF8 : v->type == 16 ? 0xFFF8 : v->type == 32 ? 0x0FFFFFF8 : 0xFFFFFFF8;

    for(uint32_t c = 2; c < v->clusters + 2; c++)
    {
        uint32_t value;

        if(v->type == 12)
        {
            uint32_t w = get16(fat + c + c / 2);

            value = c & 1 ? w >> 4 : w & 0xFFF;
        }
        else if(v->type == 16)
            value = get16(fat + (size_t)c * 2);
        else
            value = get32(fat + (size_t)c * 4) & (v->type == 32 ? 0x0FFFFFFF : 0xFFFFFFFF);

        if(value == bad)
        {
            v->owner[c] = CLUSTER_BAD;
            value       = 0;
        }
        else if(value >= eoc)
            value = END;

        v->next[c] = value;
    }

    free(fat);
    return true;
}

static object *add_object(volume *v, const char *path, object_kind kind, uint8_t attributes, uint64_t size,
                          uint32_t parent, uint32_t entry)
{
    if(v->object_count == v->object_capacity)
    {
        uint32_t capacity = v->object_capacity ? v->object_capacity * 2 : 256;
        object  *objects  = realloc(v->objects, capacity * sizeof(object));

        if(!objects) return NULL;

        v->objects         = objects;
        v->object_capacity = capacity;
    }

    object *o = &v->objects[v->object_count++];

    memset(o, 0, sizeof(*o));
    snprintf(o->path, sizeof(o->path), "%s", path);
    o->kind       = kind;
    o->attributes = attributes;
    o->size       = size;
    o->parent     = parent;
    o->entry      = entry;
    return o;
}

/** The object's clusters: @p count one after another from @p first, or with @p count 0 its chain in next[]. */
static bool collect(volume *v, uint32_t index, uint32_t first, uint32_t count)
{
    object  *o        = &v->objects[index];
    uint32_t capacity = count ? count : 16;

    o->count = 0;

    if(!in_volume(v, first)) return true;

    o->clusters = malloc(capacity * sizeof(uint32_t));

    if(!o->clusters) return false;

    for(uint32_t c = first, n = 0; in_volume(v, c) && n < v->clusters; n++)
    {
        if(count && n == count) break;

        if(o->count == capacity)
        {
            uint32_t *more = realloc(o->clusters, (capacity *= 2) * sizeof(uint32_t));

            if(!more) return false;

            o->clusters = more;
        }

        // A cross-linked cluster stays its first owner's.
        if(v->owner[c] == CLUSTER_FREE) v->owner[c] = index + 1;

        o->clusters[o->count++] = c;

        if(count)
            c++;
        else if(v->next[c] == END)
            break;
        else
            c = v->next[c];
    }

    o->fragments = o->count ? 1 : 0;

    for(uint32_t i = 1; i < o->count; i++)
        if(o->clusters[i] != o->clusters[i - 1] + 1) o->fragments++;

    if(o->kind != OBJECT_FILE) o->size = (uint64_t)o->count * v->cluster_bytes;

    return true;
}

/** A directory's entries, whole: its clusters', or the FAT12 and FAT16 root's sectors. */
static uint8_t *directory_data(volume *v, uint32_t index, size_t *bytes)
{
    object  *o = &v->objects[index];
    uint8_t *data;

    if(o->kind == OBJECT_ROOT && (v->type == 12 || v->type == 16))
    {
        *bytes = (size_t)v->root_sectors * v->sector_size;

        if(!(data = malloc(*bytes)) || !v->device->read(v->device->context, v->root_start, v->root_sectors, data))
        {
            free(data);
            return NULL;
        }

        return data;
    }

    *bytes = (size_t)o->count * v->cluster_bytes;

    if(!*bytes || !(data = malloc(*bytes))) return NULL;

    for(uint32_t i = 0; i < o->count; i++)
        if(!v->device->read(v->device->context, v->data_start + (uint64_t)(o->clusters[i] - 2) * v->cluster_sectors,
                            v->cluster_sectors, data + (size_t)i * v->cluster_bytes))
        {
            free(data);
            return NULL;
        }

    return data;
}

static void put_unit(char *out, size_t *n, size_t size, uint16_t c)
{
    if(*n + 4 >= size) return;

    if(c < 0x80)
        out[(*n)++] = (char)c;
    else if(c < 0x800)
    {
        out[(*n)++] = (char)(0xC0 | c >> 6);
        out[(*n)++] = (char)(0x80 | (c & 0x3F));
    }
    else
    {
        out[(*n)++] = (char)(0xE0 | c >> 12);
        out[(*n)++] = (char)(0x80 | ((c >> 6) & 0x3F));
        out[(*n)++] = (char)(0x80 | (c & 0x3F));
    }

    out[*n] = '\0';
}

static uint8_t short_checksum(const uint8_t *name)
{
    uint8_t sum = 0;

    for(int i = 0; i < 11; i++) sum = (uint8_t)(((sum & 1) << 7) + (sum >> 1) + name[i]);

    return sum;
}

static bool walk(volume *v, uint32_t index, unsigned depth);

/** A FAT directory's entries: its files and subdirectories. */
static bool walk_fat(volume *v, uint32_t index, const uint8_t *data, size_t bytes, unsigned depth)
{
    static const uint8_t at[13] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};
    const uint8_t       *pieces[20];
    unsigned             count = 0;
    char                 name[300], path[VOLUME_PATH];

    for(size_t offset = 0; offset < bytes && data[offset]; offset += 32)
    {
        const uint8_t *e = data + offset;

        if(e[0] == 0xE5)
        {
            count = 0;
            continue;
        }

        if(e[11] == 0x0F)
        {
            if(e[0] & 0x40) count = 0;

            if(count < 20) memmove(pieces + 1, pieces, count++ * sizeof(*pieces)), pieces[0] = e;

            continue;
        }

        if(e[11] & FS_ATTR_VOLUME || (e[0] == '.' && (e[1] == ' ' || e[1] == '.')))
        {
            count = 0;
            continue;
        }

        // Its long name when the pieces before it are its own; else its 8.3 name.
        size_t n = 0;

        name[0] = '\0';

        if(count && pieces[0][13] == short_checksum(e))
            for(unsigned p = 0; p < count; p++)
                for(int i = 0; i < 13; i++)
                {
                    uint16_t c = get16(pieces[p] + at[i]);

                    if(c == 0 || c == 0xFFFF) break;

                    put_unit(name, &n, sizeof(name), c);
                }

        if(!name[0])
        {
            for(int i = 0; i < 8 && e[i] != ' '; i++) name[n++] = (char)(i == 0 && e[i] == 0x05 ? 0xE5 : e[i]);

            if(e[8] != ' ')
            {
                name[n++] = '.';

                for(int i = 8; i < 11 && e[i] != ' '; i++) name[n++] = (char)e[i];
            }

            name[n] = '\0';
        }

        count = 0;
        snprintf(path, sizeof(path), "%s\\%s", v->objects[index].kind == OBJECT_ROOT ? "" : v->objects[index].path,
                 name);

        bool     directory = e[11] & FS_ATTR_DIRECTORY;
        uint32_t first     = get16(e + 26) | (v->type == 32 ? (uint32_t)get16(e + 20) << 16 : 0);
        object  *o = add_object(v, path, directory ? OBJECT_DIRECTORY : OBJECT_FILE, e[11], get32(e + 28), index,
                                (uint32_t)offset);

        if(!o || !collect(v, v->object_count - 1, first, 0)) return false;

        if(directory && !walk(v, v->object_count - 1, depth + 1)) return false;
    }

    return true;
}

/** An exFAT directory's entry sets: its files and subdirectories, and the root's bitmap and up-case table. */
static bool walk_exfat(volume *v, uint32_t index, const uint8_t *data, size_t bytes, unsigned depth)
{
    char name[300], path[VOLUME_PATH];

    for(size_t offset = 0; offset + 32 <= bytes && data[offset];)
    {
        const uint8_t *e = data + offset;

        if(e[0] == 0x81 || e[0] == 0x82)
        {
            uint32_t count = (uint32_t)((get64(e + 24) + v->cluster_bytes - 1) / v->cluster_bytes);
            object  *o     = add_object(v, e[0] == 0x81 ? "(allocation bitmap)" : "(up-case table)", OBJECT_SYSTEM, 0,
                                        get64(e + 24), index, (uint32_t)offset);

            if(!o || !collect(v, v->object_count - 1, get32(e + 20), count)) return false;

            if(e[0] == 0x81 && !v->bitmap_first)
            {
                v->bitmap_first = get32(e + 20);
                v->bitmap_count = count;
            }

            offset += 32;
            continue;
        }

        uint32_t entries = 1u + e[1];

        if(e[0] != 0x85 || e[1] < 2 || offset + entries * 32 > bytes || e[32] != 0xC0)
        {
            offset += 32;
            continue;
        }

        size_t   n      = 0;
        uint32_t length = e[32 + 3];

        name[0] = '\0';

        for(uint32_t i = 0; i < length && 2 + i / 15 < entries; i++)
            put_unit(name, &n, sizeof(name), get16(e + (2 + i / 15) * 32 + 2 + (i % 15) * 2));

        snprintf(path, sizeof(path), "%s\\%s", v->objects[index].kind == OBJECT_ROOT ? "" : v->objects[index].path,
                 name);

        bool     directory = get16(e + 4) & FS_ATTR_DIRECTORY;
        bool     no_chain  = e[33] & 0x02;
        uint64_t size      = get64(e + 32 + 24);
        object  *o = add_object(v, path, directory ? OBJECT_DIRECTORY : OBJECT_FILE, (uint8_t)get16(e + 4), size, index,
                                (uint32_t)offset);

        if(!o) return false;

        o->no_chain = no_chain;

        uint32_t count = no_chain ? (uint32_t)((size + v->cluster_bytes - 1) / v->cluster_bytes) : 0;

        // An empty contiguous file has no clusters to collect.
        if((count || !no_chain) && !collect(v, v->object_count - 1, get32(e + 32 + 20), count)) return false;

        if(directory && !walk(v, v->object_count - 1, depth + 1)) return false;

        offset += entries * 32;
    }

    return true;
}

static bool walk(volume *v, uint32_t index, unsigned depth)
{
    if(depth > DEPTH_MAX) return true;

    size_t   bytes;
    uint8_t *data = directory_data(v, index, &bytes);

    // A directory that cannot be read, or has no clusters, has nothing to walk.
    if(!data) return true;

    bool ok =
        v->type == VOLUME_EXFAT ? walk_exfat(v, index, data, bytes, depth) : walk_fat(v, index, data, bytes, depth);

    free(data);
    return ok;
}

/** exFAT's clusters in use come from its bitmap: those no object owns are still not free. */
static bool read_bitmap(volume *v, uint8_t **map)
{
    size_t bytes = (size_t)v->bitmap_count * v->cluster_bytes;

    *map = malloc(bytes);

    if(!*map) return false;

    for(uint32_t i = 0; i < v->bitmap_count; i++)
        if(!v->device->read(v->device->context,
                            v->data_start + (uint64_t)(v->bitmap_first + i - 2) * v->cluster_sectors,
                            v->cluster_sectors, *map + (size_t)i * v->cluster_bytes))
            return false;

    return true;
}

bool volume_open(const fs_device *device, volume *v)
{
    memset(v, 0, sizeof(*v));
    v->device = device;

    if(!read_layout(device, v)) return false;

    v->cluster_bytes = v->sector_size * v->cluster_sectors;
    v->next          = calloc(v->clusters + 2, sizeof(uint32_t));
    v->owner         = calloc(v->clusters + 2, sizeof(uint32_t));

    if(!v->next || !v->owner || !read_fat(v))
    {
        volume_close(v);
        return false;
    }

    // The root first: FAT12 and FAT16's in its region, the others in clusters.
    object *root = add_object(v, "\\", OBJECT_ROOT, FS_ATTR_DIRECTORY, 0, 0, 0);

    if(!root || (v->root_cluster && !collect(v, 0, v->root_cluster, 0)) || !walk(v, 0, 0))
    {
        volume_close(v);
        return false;
    }

    if(v->type == VOLUME_EXFAT)
    {
        uint8_t *map = NULL;

        if(!v->bitmap_first || !read_bitmap(v, &map))
        {
            free(map);
            volume_close(v);
            return false;
        }

        // A cluster in use that no object owns, as a file's whose entry is damaged, stays put.
        for(uint32_t c = 2; c < v->clusters + 2; c++)
            if(v->owner[c] == CLUSTER_FREE && map[(c - 2) / 8] >> ((c - 2) % 8) & 1) v->owner[c] = CLUSTER_BAD;

        free(map);
    }
    else
    {
        // The same for FAT: chains no entry reaches, lost clusters for CHKDSK.
        for(uint32_t c = 2; c < v->clusters + 2; c++)
            if(v->owner[c] == CLUSTER_FREE && v->next[c]) v->owner[c] = CLUSTER_BAD;
    }

    return true;
}

void volume_close(volume *v)
{
    for(uint32_t i = 0; i < v->object_count; i++) free(v->objects[i].clusters);

    free(v->objects);
    free(v->next);
    free(v->owner);
    memset(v, 0, sizeof(*v));
}

bool volume_is_free(const volume *v, uint32_t cluster)
{ return in_volume(v, cluster) && v->owner[cluster] == CLUSTER_FREE; }

void volume_stats_of(const volume *v, volume_stats *out)
{
    uint64_t in_pieces = 0;

    memset(out, 0, sizeof(*out));

    for(uint32_t i = 0; i < v->object_count; i++)
    {
        const object *o = &v->objects[i];

        if(o->kind == OBJECT_FILE)
            out->files++;
        else if(o->kind == OBJECT_DIRECTORY)
            out->directories++;

        out->fragments += o->fragments;

        if(o->fragments > 1)
        {
            out->fragmented++;
            in_pieces += o->count;
        }
    }

    uint32_t run = 0;

    for(uint32_t c = 2; c < v->clusters + 2; c++)
    {
        if(v->owner[c] == CLUSTER_FREE)
        {
            out->free++;

            if(!run++) out->free_runs++;

            if(run > out->largest_free) out->largest_free = run;
        }
        else
        {
            out->used++;
            run = 0;
        }
    }

    out->percent = out->used ? (unsigned)(in_pieces * 100 / out->used) : 0;
}