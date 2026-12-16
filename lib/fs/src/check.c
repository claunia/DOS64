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
 * @file check.c
 * @brief Checking FAT and exFAT volumes, without mounting them.
 *
 * Every cluster chain is followed once, each cluster marked as it is reached: a cluster reached twice is cross-linked,
 * one in use but never reached is lost. File sizes are compared with their chains, the FAT copies with each other,
 * and on exFAT the clusters reached with the allocation bitmap, and each entry set with its checksum.
 */

#include <base/string.h>

#include <fs/check.h>

#define MAX_DEPTH 64
#define PATH_MAX  1024

typedef struct
{
    const fs_device          *device;
    fs_check_report          *report;
    const fs_check_callbacks *callbacks;

    bool     exfat;
    uint32_t bits;  ///< 12, 16 or 32: the FAT's width.
    uint32_t sector_size, cluster_sectors, cluster_size;
    uint64_t fat_start;    ///< Sector of the first FAT.
    uint64_t fat_sectors;  ///< Of one FAT.
    uint32_t fats;
    uint64_t root_start, root_sectors;  ///< FAT12 and FAT16: the fixed root directory.
    uint32_t root_cluster;              ///< FAT32 and exFAT.
    uint64_t data_start;                ///< Sector of cluster 2.
    uint32_t clusters;                  ///< Data clusters, numbered from 2.

    uint8_t *fat;     ///< The first FAT, whole.
    uint8_t *owned;   ///< One bit for each cluster reached.
    uint8_t *bitmap;  ///< exFAT's allocation bitmap, or NULL.
    uint8_t *buffer;  ///< One cluster.
    char     path[PATH_MAX];
} checker;

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p) { return get16(p) | (uint32_t)get16(p + 2) << 16; }

static uint64_t get64(const uint8_t *p) { return get32(p) | (uint64_t)get32(p + 4) << 32; }

static void problem(checker *c, const char *path, const char *text)
{
    c->report->errors++;

    if(c->callbacks && c->callbacks->problem) c->callbacks->problem(c->callbacks->context, path, text);
}

// ----- The FAT

static uint32_t fat_entry(const checker *c, uint32_t cluster)
{
    if(c->bits == 12)
    {
        uint32_t offset = cluster + cluster / 2, value = get16(c->fat + offset);

        return cluster & 1 ? value >> 4 : value & 0xFFF;
    }

    if(c->bits == 16) return get16(c->fat + cluster * 2);

    return get32(c->fat + cluster * 4) & (c->exfat ? 0xFFFFFFFF : 0x0FFFFFFF);
}

static uint32_t bad_mark(const checker *c)
{ return c->bits == 12 ? 0xFF7 : c->bits == 16 ? 0xFFF7 : c->exfat ? 0xFFFFFFF7 : 0x0FFFFFF7; }

static bool end_of_chain(const checker *c, uint32_t value) { return value > bad_mark(c); }

static bool in_heap(const checker *c, uint32_t cluster) { return cluster >= 2 && cluster < c->clusters + 2; }

static bool is_owned(const checker *c, uint32_t cluster)
{ return c->owned[(cluster - 2) / 8] & 1 << (cluster - 2) % 8; }

static void own(checker *c, uint32_t cluster) { c->owned[(cluster - 2) / 8] |= (uint8_t)(1 << (cluster - 2) % 8); }

static bool read_sectors(checker *c, uint64_t sector, uint32_t count, void *buffer)
{ return c->device->read(c->device->context, sector, count, buffer); }

static uint64_t cluster_sector(const checker *c, uint32_t cluster)
{ return c->data_start + (uint64_t)(cluster - 2) * c->cluster_sectors; }

typedef struct
{
    uint32_t *list;  ///< The clusters, when asked for; from the device's allocate.
    uint32_t  count, capacity;
    uint32_t  fragments;
} chain;

/**
 * Follows a chain from @p first, marking its clusters; with @p contiguous, @p length clusters in a row as exFAT's
 * NoFatChain says. Problems go to @p path. With @p keep, the clusters are listed in @p out.
 */
static void follow(checker *c, uint32_t first, bool contiguous, uint64_t length, const char *path, bool keep,
                   chain *out)
{
    *out = (chain){0};

    if(!first) return;

    uint32_t cluster = first, previous = 0;
    bool     crossed = false;

    for(uint64_t n = 0;; n++)
    {
        if(!in_heap(c, cluster))
        {
            problem(c, path, "contains an invalid cluster");
            break;
        }

        if(is_owned(c, cluster))
        {
            if(!crossed) c->report->cross_linked++;

            problem(c, path, "is cross-linked with another file or directory");
            break;
        }

        own(c, cluster);

        if(!previous || cluster != previous + 1) out->fragments++;

        if(keep)
        {
            if(out->count == out->capacity)
            {
                uint32_t  capacity = out->capacity ? out->capacity * 2 : 16;
                uint32_t *bigger   = c->device->allocate(capacity * sizeof(uint32_t));

                if(!bigger) break;

                if(out->list)
                {
                    base_memcpy(bigger, out->list, out->count * sizeof(uint32_t));
                    c->device->free(out->list);
                }

                out->list     = bigger;
                out->capacity = capacity;
            }

            out->list[out->count] = cluster;
        }

        out->count++;
        previous = cluster;

        if(contiguous)
        {
            if(n + 1 >= length) break;

            cluster++;
            continue;
        }

        uint32_t next = fat_entry(c, cluster);

        if(end_of_chain(c, next)) break;

        if(next == bad_mark(c))
        {
            problem(c, path, "contains a cluster marked bad");
            break;
        }

        if(next < 2)
        {
            problem(c, path, "has a chain that ends in a free cluster");
            break;
        }

        cluster = next;
    }
}

static void release(checker *c, chain *ch)
{
    if(ch->list) c->device->free(ch->list);
}

/** Checks that @p size bytes fill @p clusters clusters. */
static void check_size(checker *c, const char *path, uint64_t size, uint32_t clusters)
{
    uint64_t needed = (size + c->cluster_size - 1) / c->cluster_size;

    if(needed != clusters) problem(c, path, "has a size that does not match its allocation");
}

static void count_entry(checker *c, uint8_t attributes, uint32_t clusters)
{
    if(attributes & FS_ATTR_DIRECTORY)
    {
        c->report->directories++;
        c->report->directory_clusters += clusters;
    }
    else if(attributes & FS_ATTR_HIDDEN)
    {
        c->report->hidden_files++;
        c->report->hidden_clusters += clusters;
    }
    else
    {
        c->report->files++;
        c->report->file_clusters += clusters;
    }
}

static void visit(checker *c, uint8_t attributes, uint64_t size, uint32_t fragments)
{
    if(c->callbacks && c->callbacks->file)
        c->callbacks->file(c->callbacks->context, c->path, attributes, size, fragments);
}

/** Appends @p name to the path; where the path ended before, to put it back. */
static size_t enter(checker *c, const char *name)
{
    size_t length = base_strlen(c->path);
    bool   root   = length == 1 && c->path[0] == '\\';
    size_t at     = root ? 1 : length;

    if(at + base_strlen(name) + 2 >= sizeof(c->path)) return length;

    if(!root) c->path[at++] = '\\';

    base_strlcpy(c->path + at, name, sizeof(c->path) - at);
    return length;
}

// ----- FAT directories

/** The 8.3 name of a directory entry, as DOS shows it. */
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

static void fat_directory(checker *c, const uint8_t *entries, uint32_t count, bool root, int depth, bool *done);

/** Checks one directory entry, and what it holds. */
static void fat_entry_check(checker *c, const uint8_t *e, bool root, int depth)
{
    uint8_t attributes = e[11];

    // Labels and long-name pieces hold no clusters.
    if((attributes & 0x3F) == 0x0F) return;

    if(attributes & FS_ATTR_VOLUME)
    {
        if(root && !c->report->label[0])
        {
            int n = 11;

            base_memcpy(c->report->label, e, 11);

            while(n && c->report->label[n - 1] == ' ') n--;

            c->report->label[n] = '\0';

            uint16_t time = get16(e + 22), date = get16(e + 24);

            if(date)
                c->report->label_time = (fs_time){(uint16_t)(1980 + (date >> 9)),
                                                  (uint8_t)(date >> 5 & 15),
                                                  (uint8_t)(date & 31),
                                                  (uint8_t)(time >> 11),
                                                  (uint8_t)(time >> 5 & 63),
                                                  (uint8_t)((time & 31) * 2),
                                                  0};
        }

        return;
    }

    if(e[0] == '.') return;

    char   name[16];
    size_t back;

    short_name(e, name);
    back = enter(c, name);

    uint32_t first     = get16(e + 26) | (c->bits == 32 ? (uint32_t)get16(e + 20) << 16 : 0);
    uint64_t size      = get32(e + 28);
    bool     directory = attributes & FS_ATTR_DIRECTORY;
    chain    clusters;

    follow(c, first, false, 0, c->path, directory, &clusters);
    count_entry(c, attributes, clusters.count);
    visit(c, attributes, size, clusters.fragments);

    if(!directory)
        check_size(c, c->path, size, clusters.count);
    else if(!first)
        problem(c, c->path, "is a directory without clusters");
    else if(depth >= MAX_DEPTH)
        problem(c, c->path, "is nested too deep to check");
    else
    {
        // The directory's entries, cluster by cluster, while the buffer serves the one below.
        uint32_t per_cluster = c->cluster_size / 32;
        uint8_t *own_buffer  = c->device->allocate(c->cluster_size);
        bool     ended       = false;

        for(uint32_t i = 0; own_buffer && i < clusters.count && !ended; i++)
        {
            if(!read_sectors(c, cluster_sector(c, clusters.list[i]), c->cluster_sectors, own_buffer))
            {
                problem(c, c->path, "cannot be read");
                break;
            }

            fat_directory(c, own_buffer, per_cluster, false, depth + 1, &ended);
        }

        if(own_buffer) c->device->free(own_buffer);
    }

    release(c, &clusters);
    c->path[back] = '\0';
}

static void fat_directory(checker *c, const uint8_t *entries, uint32_t count, bool root, int depth, bool *done)
{
    for(uint32_t i = 0; i < count; i++)
    {
        const uint8_t *e = entries + i * 32;

        if(!e[0])
        {
            *done = true;
            return;
        }

        if(e[0] != 0xE5) fat_entry_check(c, e, root, depth);
    }
}

static fs_status check_fat(checker *c)
{
    bool ended = false;

    if(c->bits != 32)
    {
        // The fixed root directory, read whole.
        uint8_t *root = c->device->allocate(c->root_sectors * c->sector_size);

        if(!root) return FS_NO_MEMORY;

        if(read_sectors(c, c->root_start, (uint32_t)c->root_sectors, root))
            fat_directory(c, root, (uint32_t)(c->root_sectors * c->sector_size / 32), true, 0, &ended);
        else
            problem(c, "\\", "cannot be read");

        c->device->free(root);
        return FS_OK;
    }

    chain clusters;

    follow(c, c->root_cluster, false, 0, "\\", true, &clusters);
    c->report->directory_clusters += clusters.count;

    for(uint32_t i = 0; i < clusters.count && !ended; i++)
    {
        if(!read_sectors(c, cluster_sector(c, clusters.list[i]), c->cluster_sectors, c->buffer)) break;

        fat_directory(c, c->buffer, c->cluster_size / 32, true, 0, &ended);
    }

    release(c, &clusters);
    return FS_OK;
}

// ----- exFAT directories

/** Appends the UTF-16 code unit @p u to @p out as UTF-8. */
static size_t put_utf8(char *out, size_t at, size_t size, uint16_t u)
{
    if(u < 0x80 && at + 1 < size)
        out[at++] = (char)u;
    else if(u < 0x800 && at + 2 < size)
    {
        out[at++] = (char)(0xC0 | u >> 6);
        out[at++] = (char)(0x80 | (u & 0x3F));
    }
    else if(at + 3 < size)
    {
        out[at++] = (char)(0xE0 | u >> 12);
        out[at++] = (char)(0x80 | (u >> 6 & 0x3F));
        out[at++] = (char)(0x80 | (u & 0x3F));
    }

    out[at] = '\0';
    return at;
}

static uint16_t set_checksum(const uint8_t *set, uint32_t entries)
{
    uint16_t sum = 0;

    for(uint32_t i = 0; i < entries * 32; i++)
        if(i != 2 && i != 3) sum = (uint16_t)(((sum & 1) ? 0x8000 : 0) + (sum >> 1) + set[i]);

    return sum;
}

static void exfat_directory(checker *c, const chain *clusters, int depth);

/** Checks the entry set starting at @p set, of @p count entries in all, and what it holds. */
static void exfat_file(checker *c, const uint8_t *set, uint32_t count, int depth)
{
    char name[512] = "";

    if(count < 2 || set[32] != 0xC0)
    {
        problem(c, c->path, "has a file entry without its stream");
        return;
    }

    const uint8_t *stream = set + 32;
    uint32_t       length = stream[3];
    size_t         n      = 0;

    for(uint32_t e = 2, done = 0; e < count && done < length; e++)
        for(int i = 0; i < 15 && done < length; i++, done++)
            n = put_utf8(name, n, sizeof(name), get16(set + e * 32 + 2 + i * 2));

    size_t back = enter(c, name);

    if(set_checksum(set, count) != get16(set + 2)) problem(c, c->path, "has an entry set with a wrong checksum");

    uint8_t  attributes = (uint8_t)get16(set + 4);
    bool     directory  = attributes & FS_ATTR_DIRECTORY;
    uint64_t size       = get64(stream + 24);
    chain    clusters;

    follow(c, get32(stream + 20), stream[1] & 2, (size + c->cluster_size - 1) / c->cluster_size, c->path, directory,
           &clusters);
    count_entry(c, attributes, clusters.count);
    visit(c, attributes, size, clusters.fragments);
    check_size(c, c->path, size, clusters.count);

    if(directory && depth < MAX_DEPTH) exfat_directory(c, &clusters, depth + 1);

    release(c, &clusters);
    c->path[back] = '\0';
}

/** Checks a directory's entries, reading its clusters in turn. Entry sets may cross clusters. */
static void exfat_directory(checker *c, const chain *clusters, int depth)
{
    uint8_t  set[19 * 32];
    uint32_t wanted = 0, have = 0;

    for(uint32_t i = 0; i < clusters->count; i++)
    {
        uint8_t *data = c->device->allocate(c->cluster_size);

        if(!data || !read_sectors(c, cluster_sector(c, clusters->list[i]), c->cluster_sectors, data))
        {
            if(data) c->device->free(data);

            problem(c, c->path, "cannot be read");
            return;
        }

        for(uint32_t at = 0; at < c->cluster_size; at += 32)
        {
            const uint8_t *e = data + at;

            if(wanted)
            {
                base_memcpy(set + have * 32, e, 32);

                if(++have == wanted)
                {
                    exfat_file(c, set, wanted, depth);
                    wanted = 0;
                }

                continue;
            }

            if(!e[0])
            {
                c->device->free(data);
                return;
            }

            if(e[0] == 0x83 && depth == 0)
            {
                size_t n = 0;

                for(int k = 0; k < e[1] && k < 11; k++) n = put_utf8(c->report->label, n, 64, get16(e + 2 + k * 2));
            }
            else if((e[0] == 0x81 || e[0] == 0x82) && depth == 0)
            {
                // The allocation bitmap and the up-case table: chained in the FAT, or contiguous when it says nothing.
                uint32_t first = get32(e + 20);
                uint64_t size  = get64(e + 24);
                chain    ch;

                follow(c, first, in_heap(c, first) && fat_entry(c, first) == 0,
                       (size + c->cluster_size - 1) / c->cluster_size,
                       e[0] == 0x81 ? "Allocation bitmap" : "Up-case table", false, &ch);
            }
            else if(e[0] == 0x85)
            {
                wanted = (uint32_t)e[1] + 1;
                have   = 1;
                base_memcpy(set, e, 32);

                if(wanted > 19)
                {
                    problem(c, c->path, "has an entry set that is too long");
                    wanted = 0;
                }
            }
        }

        c->device->free(data);
    }
}

static fs_status check_exfat(checker *c, const uint8_t *boot)
{
    (void)boot;

    chain root;

    follow(c, c->root_cluster, false, 0, "\\", true, &root);
    c->report->directory_clusters += root.count;

    // The allocation bitmap, found in the root directory, to compare with what was reached.
    uint32_t bitmap_first = 0;
    uint64_t bitmap_size  = 0;

    for(uint32_t i = 0; i < root.count && !bitmap_first; i++)
    {
        if(!read_sectors(c, cluster_sector(c, root.list[i]), c->cluster_sectors, c->buffer)) break;

        for(uint32_t at = 0; at < c->cluster_size; at += 32)
            if(c->buffer[at] == 0x81)
            {
                bitmap_first = get32(c->buffer + at + 20);
                bitmap_size  = get64(c->buffer + at + 24);
                break;
            }
    }

    if(bitmap_first && in_heap(c, bitmap_first) && bitmap_size >= (c->clusters + 7) / 8)
    {
        uint64_t sectors = (bitmap_size + c->sector_size - 1) / c->sector_size;

        c->bitmap = c->device->allocate(sectors * c->sector_size);

        // The bitmap is contiguous in the clusters; its chain is followed with the rest.
        if(c->bitmap && !read_sectors(c, cluster_sector(c, bitmap_first), (uint32_t)sectors, c->bitmap))
        {
            c->device->free(c->bitmap);
            c->bitmap = NULL;
        }
    }

    if(!c->bitmap) problem(c, "", "has no allocation bitmap that can be read");

    exfat_directory(c, &root, 0);
    release(c, &root);
    return FS_OK;
}

// ----- The volume

static bool read_boot(checker *c, uint8_t *boot)
{
    const fs_device *d = c->device;

    if(!d->read(d->context, 0, 1, boot)) return false;

    if(!base_memcmp(boot + 3, "EXFAT   ", 8))
    {
        c->exfat           = true;
        c->bits            = 32;
        c->sector_size     = 1u << boot[108];
        c->cluster_sectors = 1u << boot[109];
        c->fat_start       = get32(boot + 80);
        c->fat_sectors     = get32(boot + 84);
        c->fats            = boot[110];
        c->data_start      = get32(boot + 88);
        c->clusters        = get32(boot + 92);
        c->root_cluster    = get32(boot + 96);
        c->report->serial  = get32(boot + 100);
        base_strlcpy(c->report->type, "exFAT", sizeof(c->report->type));
    }
    else
    {
        uint32_t sector_size = get16(boot + 11), per_cluster = boot[13], reserved = get16(boot + 14);
        uint32_t fats = boot[16], root_entries = get16(boot + 17);
        uint64_t total    = get16(boot + 19) ? get16(boot + 19) : get32(boot + 32);
        uint64_t fat_size = get16(boot + 22) ? get16(boot + 22) : get32(boot + 36);

        if(boot[510] != 0x55 || boot[511] != 0xAA || !sector_size || (sector_size & (sector_size - 1)) ||
           !per_cluster || (per_cluster & (per_cluster - 1)) || !fats || !fat_size || !reserved)
            return false;

        c->sector_size     = sector_size;
        c->cluster_sectors = per_cluster;
        c->fat_start       = reserved;
        c->fat_sectors     = fat_size;
        c->fats            = fats;
        c->root_start      = reserved + fats * fat_size;
        c->root_sectors    = ((uint64_t)root_entries * 32 + sector_size - 1) / sector_size;
        c->data_start      = c->root_start + c->root_sectors;

        if(total <= c->data_start) return false;

        c->clusters = (uint32_t)((total - c->data_start) / per_cluster);
        c->bits     = c->clusters < 4085 ? 12 : c->clusters < 65525 ? 16 : 32;

        bool fat32 = c->bits == 32;

        c->root_cluster   = fat32 ? get32(boot + 44) : 0;
        c->report->serial = get32(boot + (fat32 ? 67 : 39));
        base_strlcpy(c->report->type,
                     c->bits == 12   ? "FAT12"
                     : c->bits == 16 ? "FAT16"
                                     : "FAT32",
                     sizeof(c->report->type));
    }

    c->cluster_size = c->sector_size * c->cluster_sectors;

    return c->sector_size == d->sector_size && c->clusters && c->fats &&
           c->fat_sectors * c->sector_size * 8 >= ((uint64_t)c->clusters + 2) * c->bits;
}

fs_status fs_check(const fs_device *device, fs_check_report *report, const fs_check_callbacks *callbacks)
{
    checker c = {.device = device, .report = report, .callbacks = callbacks};
    uint8_t boot[4096];

    base_memset(report, 0, sizeof(*report));
    base_strlcpy(c.path, "\\", sizeof(c.path));

    if(device->sector_size > sizeof(boot) || !read_boot(&c, boot)) return FS_NOT_FS;

    report->cluster_size = c.cluster_size;
    report->clusters     = c.clusters;

    uint64_t fat_bytes = c.fat_sectors * c.sector_size;

    c.fat    = device->allocate(fat_bytes);
    c.owned  = device->allocate((c.clusters + 7) / 8);
    c.buffer = device->allocate(c.cluster_size);

    fs_status status = FS_NO_MEMORY;

    if(c.fat && c.owned && c.buffer)
    {
        base_memset(c.owned, 0, (c.clusters + 7) / 8);
        status = read_sectors(&c, c.fat_start, (uint32_t)c.fat_sectors, c.fat) ? FS_OK : FS_IO_ERROR;
    }

    // The other FAT copies must say the same.
    for(uint32_t copy = 1; status == FS_OK && !c.exfat && copy < c.fats; copy++)
    {
        for(uint64_t s = 0; s < c.fat_sectors; s++)
        {
            if(!read_sectors(&c, c.fat_start + copy * c.fat_sectors + s, 1, c.buffer)) break;

            if(base_memcmp(c.buffer, c.fat + s * c.sector_size, c.sector_size))
            {
                problem(&c, "", "has FAT copies that differ");
                break;
            }
        }
    }

    if(status == FS_OK) status = c.exfat ? check_exfat(&c, boot) : check_fat(&c);

    // What is in use but was never reached is lost; on exFAT the bitmap says what is in use.
    uint8_t *pointed = status == FS_OK ? device->allocate((c.clusters + 7) / 8) : NULL;

    if(status == FS_OK && !pointed) status = FS_NO_MEMORY;

    if(status == FS_OK)
    {
        // The lost clusters another lost cluster points to: a lost chain starts at one that none points to.
        base_memset(pointed, 0, (c.clusters + 7) / 8);

        for(uint32_t cluster = 2; !c.exfat && cluster < c.clusters + 2; cluster++)
        {
            uint32_t next = fat_entry(&c, cluster);

            if(!is_owned(&c, cluster) && next && in_heap(&c, next))
                pointed[(next - 2) / 8] |= (uint8_t)(1 << (next - 2) % 8);
        }

        for(uint32_t cluster = 2; cluster < c.clusters + 2; cluster++)
        {
            uint32_t value = fat_entry(&c, cluster);
            bool     used;

            if(value == bad_mark(&c))
            {
                report->bad_clusters++;
                continue;
            }

            if(c.exfat)
                used = c.bitmap ? c.bitmap[(cluster - 2) / 8] & 1 << (cluster - 2) % 8 : is_owned(&c, cluster);
            else
                used = value != 0;

            if(!used)
            {
                report->free_clusters++;

                if(is_owned(&c, cluster)) problem(&c, "", "has clusters in use that are marked free");

                continue;
            }

            if(is_owned(&c, cluster)) continue;

            report->lost_clusters++;

            if(c.exfat ? report->lost_clusters == 1 : !(pointed[(cluster - 2) / 8] & 1 << (cluster - 2) % 8))
                report->lost_chains++;
        }

        if(report->lost_clusters) problem(&c, "", "has lost clusters, in use but in no file or directory");
    }

    if(pointed) device->free(pointed);
    if(c.fat) device->free(c.fat);
    if(c.owned) device->free(c.owned);
    if(c.buffer) device->free(c.buffer);
    if(c.bitmap) device->free(c.bitmap);

    return status;
}