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
 * @file disk.c
 * @brief UNDELETE's reading of a FAT or exFAT volume's own structures.
 *
 * A deleted FAT entry keeps all of its 8.3 name but the first character, its size and its first cluster; the long
 * name entries before it keep their characters and the short name's checksum, from which the first character is found
 * again. A deleted exFAT entry set keeps its whole name, its length, its first cluster, and whether its clusters
 * follow each other. Whether a deleted file's clusters are still free says how much of it can come back.
 */

#include "disk.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#define PATH_DEPTH 64

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static uint64_t get64(const uint8_t *p) { return get32(p) | (uint64_t)get32(p + 4) << 32; }

static bool in_volume(const disk *d, uint32_t cluster) { return cluster >= 2 && cluster < d->clusters + 2; }

static uint64_t cluster_sector(const disk *d, uint32_t cluster)
{ return d->data_start + (uint64_t)(cluster - 2) * d->cluster_sectors; }

static uint32_t fat_entry(const disk *d, uint32_t cluster)
{
    switch(d->type)
    {
        case 12:
        {
            uint32_t v = get16(d->fat + cluster + cluster / 2);

            return cluster & 1 ? v >> 4 : v & 0xFFF;
        }
        case 16:
            return get16(d->fat + (size_t)cluster * 2);
        case 32:
            return get32(d->fat + (size_t)cluster * 4) & 0x0FFFFFFF;
        default:
            return get32(d->fat + (size_t)cluster * 4);
    }
}

bool disk_open(const fs_device *device, disk *d)
{
    uint8_t *boot = malloc(device->sector_size);
    bool     ok   = boot && device->read(device->context, 0, 1, boot) && get16(boot + 510) == 0xAA55;

    memset(d, 0, sizeof(*d));
    d->device = device;

    if(ok && !memcmp(boot + 3, "EXFAT   ", 8))
    {
        d->type            = DISK_EXFAT;
        d->sector_size     = 1u << boot[108];
        d->cluster_sectors = 1u << (boot[109] & 31);
        d->fat_start       = get32(boot + 80);
        d->fat_sectors     = get32(boot + 84);
        d->data_start      = get32(boot + 88);
        d->clusters        = get32(boot + 92);
        d->root_cluster    = get32(boot + 96);
    }
    else if(ok)
    {
        uint32_t bps = get16(boot + 11), spc = boot[13], reserved = get16(boot + 14), fats = boot[16];
        uint32_t entries = get16(boot + 17), total = get16(boot + 19) ? get16(boot + 19) : get32(boot + 32);

        d->sector_size     = bps;
        d->cluster_sectors = spc;
        d->fat_sectors     = get16(boot + 22) ? get16(boot + 22) : get32(boot + 36);
        d->fat_start       = reserved;
        d->root_start      = reserved + (uint64_t)fats * d->fat_sectors;
        d->root_sectors    = bps ? (entries * 32 + bps - 1) / bps : 0;
        d->data_start      = d->root_start + d->root_sectors;
        ok                 = bps && spc && !(spc & (spc - 1)) && fats && d->fat_sectors && total > d->data_start;

        if(ok)
        {
            d->clusters     = (uint32_t)((total - d->data_start) / spc);
            d->type         = d->clusters < 4085 ? 12 : d->clusters < 65525 ? 16 : 32;
            d->root_cluster = d->type == 32 ? get32(boot + 44) : 0;
        }
    }

    free(boot);
    ok = ok && d->sector_size == device->sector_size && d->clusters;

    if(!ok) return false;

    d->cluster_bytes = d->sector_size * d->cluster_sectors;
    d->fat           = malloc((size_t)d->fat_sectors * d->sector_size);

    if(!d->fat || !device->read(device->context, d->fat_start, d->fat_sectors, d->fat))
    {
        disk_close(d);
        return false;
    }

    if(d->type != DISK_EXFAT) return true;

    // exFAT's bitmap, from its entry in the root directory.
    uint8_t *root;
    size_t   bytes;

    if(!disk_directory(d, "\\", &root, &bytes))
    {
        disk_close(d);
        return false;
    }

    for(size_t at = 0; at < bytes && root[at] && !d->map; at += 32)
        if(root[at] == 0x81)
        {
            uint32_t first = get32(root + at + 20);
            uint64_t size  = get64(root + at + 24);
            uint64_t whole = (size + d->cluster_bytes - 1) / d->cluster_bytes * d->cluster_bytes;

            if(in_volume(d, first) && size >= (d->clusters + 7) / 8 && (d->map = malloc((size_t)whole)) &&
               !disk_read_file(d, first, size, d->map))
            {
                free(d->map);
                d->map = NULL;
            }
        }

    free(root);

    if(!d->map)
    {
        disk_close(d);
        return false;
    }

    return true;
}

void disk_close(disk *d)
{
    free(d->fat);
    free(d->map);
    d->fat = d->map = NULL;
}

bool disk_cluster_free(const disk *d, uint32_t cluster)
{
    if(!in_volume(d, cluster)) return false;

    if(d->map) return !(d->map[(cluster - 2) / 8] & 1 << ((cluster - 2) % 8));

    return fat_entry(d, cluster) == 0;
}

uint32_t disk_cluster_of(const disk *d, uint64_t sector)
{
    if(sector < d->data_start) return 0;

    uint64_t cluster = (sector - d->data_start) / d->cluster_sectors + 2;

    return cluster < (uint64_t)d->clusters + 2 ? (uint32_t)cluster : 0;
}

static bool read_clusters(const disk *d, uint32_t first, uint32_t count, uint8_t *out)
{ return d->device->read(d->device->context, cluster_sector(d, first), count * d->cluster_sectors, out); }

/** The end of a FAT chain, or a bad or free entry, which also ends it. */
static bool chain_ends(const disk *d, uint32_t next)
{ return !in_volume(d, next) || (d->type == 12 && next >= 0xFF7) || (d->type == 16 && next >= 0xFFF7); }

/** A directory's data: its clusters through the FAT, or @p contiguous of them one after another. */
static bool read_chain(const disk *d, uint32_t first, uint32_t contiguous, uint8_t **data, size_t *bytes)
{
    uint32_t count = 0;

    if(contiguous)
        count = contiguous;
    else
        for(uint32_t c = first; in_volume(d, c) && count < d->clusters; c = fat_entry(d, c))
        {
            count++;

            if(chain_ends(d, fat_entry(d, c))) break;
        }

    if(!count || !in_volume(d, first)) return false;

    *bytes = (size_t)count * d->cluster_bytes;
    *data  = malloc(*bytes);

    if(!*data) return false;

    uint32_t c = first;

    for(uint32_t i = 0; i < count; i++, c = contiguous ? c + 1 : fat_entry(d, c))
        if(!in_volume(d, c) || !read_clusters(d, c, 1, *data + (size_t)i * d->cluster_bytes))
        {
            free(*data);
            return false;
        }

    return true;
}

/** Appends a UTF-16 unit to a UTF-8 name. */
static void put_unit(char *out, size_t *n, uint16_t c)
{
    if(*n + 4 >= DISK_NAME) return;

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

/** Names compared as DOS does, without regard to case. */
static bool same_name(const char *a, const char *b)
{
    while(*a && *b && toupper((unsigned char)*a) == toupper((unsigned char)*b)) a++, b++;

    return !*a && !*b;
}

static uint8_t short_checksum(const uint8_t name[11])
{
    uint8_t sum = 0;

    for(int i = 0; i < 11; i++) sum = (uint8_t)(((sum & 1) << 7) + (sum >> 1) + name[i]);

    return sum;
}

/** "NAME.EXT" from an 8.3 name. */
static void short_name(const uint8_t *e, char *out)
{
    size_t n = 0;

    for(int i = 0; i < 8 && e[i] != ' '; i++) out[n++] = (char)(i == 0 && e[i] == 0x05 ? 0xE5 : e[i]);

    if(e[8] != ' ')
    {
        out[n++] = '.';

        for(int i = 8; i < 11 && e[i] != ' '; i++) out[n++] = (char)e[i];
    }

    out[n] = '\0';
}

/** A long name from its pieces, the entries in front of a short one, nearest first. */
static void long_name(const uint8_t *const *pieces, size_t count, char *out)
{
    static const uint8_t at[13] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};
    size_t               n      = 0;

    out[0] = '\0';

    for(size_t p = 0; p < count; p++)
        for(int i = 0; i < 13; i++)
        {
            uint16_t c = get16(pieces[p] + at[i]);

            if(c == 0 || c == 0xFFFF) return;

            put_unit(out, &n, c);
        }
}

static fs_time fat_time(uint16_t date, uint16_t time)
{
    return (fs_time){(uint16_t)(1980 + (date >> 9)),
                     (uint8_t)((date >> 5) & 15),
                     (uint8_t)(date & 31),
                     (uint8_t)(time >> 11),
                     (uint8_t)((time >> 5) & 63),
                     (uint8_t)((time & 31) * 2),
                     0};
}

/** A FAT directory's entries, live or deleted: calls @p each with each file's names; stops when it returns true. */
typedef bool (*fat_visit)(void *context, const uint8_t *entry, const char *long_name, bool deleted);

static void fat_entries(const uint8_t *data, size_t bytes, fat_visit visit, void *context)
{
    const uint8_t *pieces[20];
    size_t         count = 0;
    char          *name  = malloc(DISK_NAME);

    if(!name) return;

    for(size_t at = 0; at < bytes && data[at]; at += 32)
    {
        const uint8_t *e = data + at;

        if(e[11] == 0x0F)
        {
            // A live piece starts the name when it is the last one; a deleted one lost that mark.
            if(e[0] != 0xE5 && (e[0] & 0x40)) count = 0;

            if(count < 20) memmove(pieces + 1, pieces, count++ * sizeof(*pieces)), pieces[0] = e;

            continue;
        }

        bool deleted = e[0] == 0xE5;

        name[0] = '\0';

        // The pieces belong to this entry when their checksum is its name's, the first character tried from the
        // long name for a deleted one.
        if(count && !(e[11] & 0x08))
        {
            uint8_t short83[11];

            memcpy(short83, e, 11);

            if(deleted)
            {
                char first = 0;

                long_name(pieces, count, name);

                for(int c = 0; c < 256 && !first; c++)
                {
                    uint8_t candidate = (uint8_t)(c == 0 ? toupper((unsigned char)name[0]) : c);

                    short83[0] = candidate;

                    if(candidate > ' ' && short_checksum(short83) == pieces[0][13]) first = (char)candidate;
                }

                if(!first) name[0] = '\0';
            }
            else if(short_checksum(short83) == pieces[0][13])
                long_name(pieces, count, name);
        }

        count = 0;

        // The file the kernel keeps passwords in (D239) is no program's: it is neither listed nor recovered.
        if(!memcmp(e + 1, "OS64   PWD", 10) && (deleted || e[0] == 'D')) continue;

        if(!(e[11] & 0x08) && visit(context, e, name, deleted)) break;
    }

    free(name);
}

/** Whether a long name is DOS64.PWD's, in any case. */
static bool passwords_file(const char *name)
{
    const char *want = "DOS64.PWD";

    for(; *name && *want; name++, want++)
        if(toupper((unsigned char)*name) != *want) return false;

    return !*name && !*want;
}

/** exFAT's entry sets, live or deleted, whose checksum is right as it was when they were written. */
typedef bool (*exfat_visit)(void *context, const uint8_t *set, uint32_t entries, const char *name, bool deleted);

static void exfat_entries(const uint8_t *data, size_t bytes, exfat_visit visit, void *context)
{
    char *name = malloc(DISK_NAME);

    if(!name) return;

    for(size_t at = 0; at + 96 <= bytes && data[at];)
    {
        const uint8_t *e       = data + at;
        uint32_t       entries = 1u + e[1];
        bool           deleted = e[0] == 0x05;

        if((e[0] != 0x85 && !deleted) || e[1] < 2 || at + entries * 32 > bytes || (e[32] & 0x7F) != 0x40)
        {
            at += 32;
            continue;
        }

        // The checksum, over the entries as they were, in use.
        uint16_t sum = 0;

        for(uint32_t i = 0; i < entries * 32; i++)
        {
            uint8_t b = e[i];

            if(i % 32 == 0) b |= 0x80;

            if(i != 2 && i != 3) sum = (uint16_t)(((sum & 1) ? 0x8000 : 0) + (sum >> 1) + b);
        }

        if(sum != get16(e + 2))
        {
            at += 32;
            continue;
        }

        size_t   n      = 0;
        uint32_t length = e[32 + 3];

        name[0] = '\0';

        for(uint32_t i = 0; i < length && 2 + i / 15 < entries; i++)
            put_unit(name, &n, get16(e + (2 + i / 15) * 32 + 2 + (i % 15) * 2));

        // The file the kernel keeps passwords in (D239) is no program's: it is neither listed nor recovered.
        if(passwords_file(name))
        {
            at += entries * 32;
            continue;
        }

        if(visit(context, e, entries, name, deleted)) break;

        at += entries * 32;
    }

    free(name);
}

typedef struct
{
    const char *want;
    bool        found;
    uint32_t    first, contiguous;
    const disk *d;
} lookup;

static bool fat_lookup(void *context, const uint8_t *e, const char *long_name, bool deleted)
{
    lookup *l = context;
    char    name[13];

    if(deleted || !(e[11] & 0x10)) return false;

    short_name(e, name);

    if(!same_name(name, l->want) && !(long_name[0] && same_name(long_name, l->want))) return false;

    l->found = true;
    l->first = get16(e + 26) | (l->d->type == 32 ? (uint32_t)get16(e + 20) << 16 : 0);
    return true;
}

static bool exfat_lookup(void *context, const uint8_t *set, uint32_t entries, const char *name, bool deleted)
{
    lookup *l = context;

    (void)entries;

    if(deleted || !(get16(set + 4) & 0x10) || !same_name(name, l->want)) return false;

    l->found = true;
    l->first = get32(set + 32 + 20);
    l->contiguous =
        set[33] & 0x02 ? (uint32_t)((get64(set + 32 + 24) + l->d->cluster_bytes - 1) / l->d->cluster_bytes) : 0;
    return true;
}

bool disk_directory(disk *d, const char *path, uint8_t **data, size_t *bytes)
{
    bool ok;

    // The root first.
    if(d->type == 12 || d->type == 16)
    {
        *bytes = (size_t)d->root_sectors * d->sector_size;
        *data  = malloc(*bytes);
        ok     = *data && d->device->read(d->device->context, d->root_start, d->root_sectors, *data);
    }
    else
        ok = read_chain(d, d->root_cluster, 0, data, bytes);

    while(ok && *path)
    {
        while(*path == '\\') path++;

        if(!*path) break;

        char   part[DISK_NAME];
        size_t n = 0;

        while(*path && *path != '\\' && n + 1 < sizeof(part)) part[n++] = *path++;

        part[n] = '\0';

        lookup l = {part, false, 0, 0, d};

        if(d->type == DISK_EXFAT)
            exfat_entries(*data, *bytes, exfat_lookup, &l);
        else
            fat_entries(*data, *bytes, fat_lookup, &l);

        free(*data);
        *data = NULL;
        ok    = l.found && read_chain(d, l.first, l.contiguous, data, bytes);
    }

    if(!ok)
    {
        free(*data);
        *data = NULL;
    }

    return ok;
}

typedef struct
{
    const disk   *d;
    disk_deleted *out;
    size_t        count, max;
} gather;

static bool fat_gather(void *context, const uint8_t *e, const char *long_name, bool deleted)
{
    gather *g = context;

    if(!deleted || (e[11] & 0x10) || g->count == g->max) return g->count == g->max;

    disk_deleted *f = &g->out[g->count++];

    memset(f, 0, sizeof(*f));

    if(long_name[0])
    {
        strncpy(f->name, long_name, sizeof(f->name) - 1);
        f->known = true;
    }
    else
    {
        short_name(e, f->name);
        f->name[0] = '?';
    }

    f->attributes = e[11];
    f->size       = get32(e + 28);
    f->first      = get16(e + 26) | (g->d->type == 32 ? (uint32_t)get16(e + 20) << 16 : 0);
    f->modified   = fat_time(get16(e + 24), get16(e + 22));
    return false;
}

static bool exfat_gather(void *context, const uint8_t *set, uint32_t entries, const char *name, bool deleted)
{
    gather *g = context;

    (void)entries;

    if(!deleted || (get16(set + 4) & 0x10) || g->count == g->max) return g->count == g->max;

    disk_deleted *f = &g->out[g->count++];
    uint32_t      t = get32(set + 12);

    memset(f, 0, sizeof(*f));
    strncpy(f->name, name, sizeof(f->name) - 1);
    f->known      = true;
    f->attributes = (uint8_t)get16(set + 4);
    f->size       = get64(set + 32 + 24);
    f->first      = get32(set + 32 + 20);
    f->contiguous = set[33] & 0x02;
    f->modified   = fat_time((uint16_t)(t >> 16), (uint16_t)t);
    return false;
}

size_t disk_deleted_files(const disk *d, const uint8_t *data, size_t bytes, disk_deleted *out, size_t max)
{
    gather g = {d, out, 0, max};

    if(d->type == DISK_EXFAT)
        exfat_entries(data, bytes, exfat_gather, &g);
    else
        fat_entries(data, bytes, fat_gather, &g);

    return g.count;
}

disk_condition disk_check(const disk *d, uint32_t first, uint64_t size)
{
    uint64_t count = (size + d->cluster_bytes - 1) / d->cluster_bytes;

    if(!count) return DISK_INTACT;

    if(!disk_cluster_free(d, first)) return DISK_LOST;

    for(uint64_t i = 1; i < count; i++)
        if(!disk_cluster_free(d, (uint32_t)(first + i))) return DISK_PARTIAL;

    return DISK_INTACT;
}

disk_condition disk_check_runs(const disk *d, const fs_extent *runs, uint32_t count)
{
    for(uint32_t r = 0; r < count; r++)
        for(uint64_t s = runs[r].sector; s < runs[r].sector + runs[r].count; s += d->cluster_sectors)
            if(!disk_cluster_free(d, disk_cluster_of(d, s)))
                return r == 0 && s == runs[0].sector ? DISK_LOST : DISK_PARTIAL;

    return DISK_INTACT;
}

bool disk_read_file(const disk *d, uint32_t first, uint64_t size, uint8_t *out)
{
    uint8_t *cluster = malloc(d->cluster_bytes);
    bool     ok      = cluster != NULL;

    for(uint64_t done = 0, c = first; ok && done < size; c++)
    {
        uint64_t n = size - done < d->cluster_bytes ? size - done : d->cluster_bytes;

        ok = in_volume(d, (uint32_t)c) && read_clusters(d, (uint32_t)c, 1, cluster);

        if(ok) memcpy(out + done, cluster, (size_t)n);

        done += n;
    }

    free(cluster);
    return ok;
}

bool disk_read_runs(const disk *d, const fs_extent *runs, uint32_t count, uint64_t size, uint8_t *out)
{
    uint8_t *sector = malloc(d->sector_size);
    uint64_t done   = 0;
    bool     ok     = sector != NULL;

    for(uint32_t r = 0; ok && r < count && done < size; r++)
        for(uint64_t s = 0; ok && s < runs[r].count && done < size; s++)
        {
            uint64_t n = size - done < d->sector_size ? size - done : d->sector_size;

            ok = d->device->read(d->device->context, runs[r].sector + s, 1, sector);

            if(ok) memcpy(out + done, sector, (size_t)n);

            done += n;
        }

    free(sector);
    return ok && done == size;
}