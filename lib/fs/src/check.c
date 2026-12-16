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
 * and on exFAT the clusters reached with the allocation bitmap. Directory entries are checked as fsck.vfat and
 * fsck.exfat check them: names, long-name pieces, "." and "..", duplicates, dates and attributes on FAT; entry sets,
 * their checksums and name hashes on exFAT. The boot sector, its backup, FSInfo and the exFAT boot checksum and
 * up-case table are checked too.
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
    uint64_t total_sectors;  ///< As the boot sector gives them.
    uint64_t fat_start;      ///< Sector of the first FAT.
    uint64_t fat_sectors;    ///< Of one FAT.
    uint32_t fats;
    uint8_t  media;
    uint64_t root_start, root_sectors;  ///< FAT12 and FAT16: the fixed root directory.
    uint32_t root_cluster;              ///< FAT32 and exFAT.
    uint64_t data_start;                ///< Sector of cluster 2.
    uint32_t clusters;                  ///< Data clusters, numbered from 2.

    uint8_t *fat;     ///< The first FAT, whole.
    uint8_t *owned;   ///< One bit for each cluster reached.
    uint8_t *bitmap;  ///< exFAT's allocation bitmap, or NULL.
    uint8_t *buffer;  ///< One cluster.
    char     path[PATH_MAX];

    bool     has_fsinfo;  ///< FAT32's FSInfo was valid, with these.
    uint32_t fsinfo_free, fsinfo_next;

    bool     cancelled;  ///< The progress callback stopped the check.
    uint64_t reached;    ///< Clusters reached, for the progress of the directories.
    uint64_t in_use;     ///< Clusters the FAT or bitmap says are in use, to measure it against.
} checker;

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p) { return get16(p) | (uint32_t)get16(p + 2) << 16; }

static uint64_t get64(const uint8_t *p) { return get32(p) | (uint64_t)get32(p + 4) << 32; }

static void problem(checker *c, fs_check_area area, const char *path, const char *text)
{
    c->report->errors++;
    c->report->area_errors[area]++;

    if(c->callbacks && c->callbacks->problem) c->callbacks->problem(c->callbacks->context, area, path, text);
}

static bool read_sectors(checker *c, uint64_t sector, uint32_t count, void *buffer)
{ return c->device->read(c->device->context, sector, count, buffer); }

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

/** Tells the caller how far the check is; false once it has been stopped. */
static bool progress(checker *c, fs_check_area area, uint64_t done, uint64_t total)
{
    if(!c->cancelled && c->callbacks && c->callbacks->progress &&
       !c->callbacks->progress(c->callbacks->context, area, done, total))
        c->cancelled = true;

    return !c->cancelled;
}

static void own(checker *c, uint32_t cluster)
{
    c->owned[(cluster - 2) / 8] |= (uint8_t)(1 << (cluster - 2) % 8);

    if(!(++c->reached % 256)) progress(c, FS_AREA_DIRECTORIES, c->reached, c->in_use);
}

static uint64_t cluster_sector(const checker *c, uint32_t cluster)
{ return c->data_start + (uint64_t)(cluster - 2) * c->cluster_sectors; }

/** Counts the clusters in use, as the FAT or the bitmap says, to measure the directories' progress by. */
static void count_in_use(checker *c)
{
    c->in_use = 0;

    for(uint32_t cluster = 2; cluster < c->clusters + 2; cluster++)
        if(c->exfat ? c->bitmap && c->bitmap[(cluster - 2) / 8] & 1 << (cluster - 2) % 8
                    : fat_entry(c, cluster) && fat_entry(c, cluster) != bad_mark(c))
            c->in_use++;

    if(!c->in_use) c->in_use = 1;
}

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

    for(uint64_t n = 0; !c->cancelled; n++)
    {
        if(!in_heap(c, cluster))
        {
            problem(c, FS_AREA_FILES, path, "contains an invalid cluster");
            break;
        }

        if(is_owned(c, cluster))
        {
            c->report->cross_linked++;
            problem(c, FS_AREA_FILES, path, "is cross-linked with another file or directory");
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
            problem(c, FS_AREA_FILES, path, "contains a cluster marked bad");
            break;
        }

        if(next < 2)
        {
            problem(c, FS_AREA_FILES, path, "has a chain that ends in a free cluster");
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

    if(needed != clusters) problem(c, FS_AREA_FILES, path, "has a size that does not match its allocation");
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

/** A list of the names in one directory, to find duplicates. */
typedef struct
{
    char  *names;  ///< Each @p width bytes.
    size_t count, capacity, width;
} name_list;

/** Adds @p name, @p length bytes compared without regard to the case of ASCII letters; false when it was there. */
static bool add_name(checker *c, name_list *list, const char *name, size_t length)
{
    if(length > list->width) length = list->width;

    for(size_t i = 0; i < list->count; i++)
    {
        const char *other = list->names + i * list->width;
        size_t      n;

        for(n = 0; n < list->width; n++)
        {
            char a = n < length ? name[n] : 0, b = other[n];

            if(a >= 'a' && a <= 'z') a = (char)(a - 32);
            if(b >= 'a' && b <= 'z') b = (char)(b - 32);
            if(a != b) break;
            if(!a) return false;
        }

        if(n == list->width) return false;
    }

    if(list->count == list->capacity)
    {
        size_t capacity = list->capacity ? list->capacity * 2 : 32;
        char  *bigger   = c->device->allocate(capacity * list->width);

        if(!bigger) return true;

        if(list->names)
        {
            base_memcpy(bigger, list->names, list->count * list->width);
            c->device->free(list->names);
        }

        list->names    = bigger;
        list->capacity = capacity;
    }

    char *slot = list->names + list->count++ * list->width;

    base_memset(slot, 0, list->width);
    base_memcpy(slot, name, length);
    return true;
}

static void free_names(checker *c, name_list *list)
{
    if(list->names) c->device->free(list->names);
}

// ----- FAT directories

/** What one FAT directory's walk keeps between entries. */
typedef struct
{
    uint32_t  self, parent;  ///< The directory's first cluster and its parent's; 0 for the root.
    bool      root;
    uint32_t  index;         ///< Of the next entry.
    uint32_t  lfn_expected;  ///< The long-name piece expected next, or 0.
    uint8_t   lfn_checksum;
    bool      lfn_pending;
    name_list names;
    bool      label_seen;
} fat_dir;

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

static uint8_t lfn_checksum(const uint8_t *name)
{
    uint8_t sum = 0;

    for(int i = 0; i < 11; i++) sum = (uint8_t)(((sum & 1) << 7) + (sum >> 1) + name[i]);

    return sum;
}

static bool valid_date(uint16_t date, bool may_be_zero)
{
    if(!date) return may_be_zero;

    unsigned month = date >> 5 & 15, day = date & 31;

    return month >= 1 && month <= 12 && day >= 1;
}

static bool valid_time(uint16_t time) { return time >> 11 < 24 && (time >> 5 & 63) < 60 && (time & 31) < 30; }

/** The checks of an 8.3 name's characters: none below a blank, none of those DOS forbids, no lowercase. */
static const char *bad_short_name(const uint8_t *e)
{
    static const char forbidden[] = "\"*+,./:;<=>?[\\]|";

    if(e[0] == ' ') return "has a short name that starts with a blank";

    for(int i = 0; i < 11; i++)
    {
        uint8_t ch = e[i];

        if(i == 0 && ch == 0x05) continue;
        if(ch < 0x20) return "has a control character in its short name";
        if(ch >= 'a' && ch <= 'z') return "has lowercase letters in its short name";
        if(ch < 0x80 && base_strchr(forbidden, ch)) return "has a character DOS forbids in its short name";
    }

    return NULL;
}

/** Ends a long name that never reached its short entry. */
static void orphan_lfn(checker *c, fat_dir *dir)
{
    if(dir->lfn_pending) problem(c, FS_AREA_DIRECTORIES, c->path, "has a long name with no short entry after it");

    dir->lfn_pending = false;
}

/** Checks a long-name piece against the ones before it. */
static void fat_lfn(checker *c, fat_dir *dir, const uint8_t *e)
{
    uint8_t order = e[0];

    if(get16(e + 26)) problem(c, FS_AREA_DIRECTORIES, c->path, "has a long-name entry with a cluster");

    if(order & 0x40)
    {
        orphan_lfn(c, dir);

        unsigned pieces = order & 0x1F;

        if(!pieces || pieces > 20)
        {
            problem(c, FS_AREA_DIRECTORIES, c->path, "has a long-name entry with a wrong sequence number");
            return;
        }

        dir->lfn_pending  = true;
        dir->lfn_expected = pieces - 1;
        dir->lfn_checksum = e[13];
        return;
    }

    if(!dir->lfn_pending || order != dir->lfn_expected || !order)
    {
        problem(c, FS_AREA_DIRECTORIES, c->path, "has long-name entries out of order");
        dir->lfn_pending = false;
        return;
    }

    if(e[13] != dir->lfn_checksum)
    {
        problem(c, FS_AREA_DIRECTORIES, c->path, "has long-name entries with different checksums");
        dir->lfn_pending = false;
        return;
    }

    dir->lfn_expected--;
}

static void fat_directory(checker *c, fat_dir *dir, const uint8_t *entries, uint32_t count, int depth, bool *done);

/** Checks the "." and ".." entries a subdirectory starts with. */
static void fat_dots(checker *c, fat_dir *dir, const uint8_t *e, uint32_t index)
{
    static const char dot[] = ".          ", dotdot[] = "..         ";
    const char       *want  = index == 0 ? dot : dotdot;
    uint32_t          first = get16(e + 26) | (c->bits == 32 ? (uint32_t)get16(e + 20) << 16 : 0);
    uint32_t          right = index == 0 ? dir->self : dir->parent;

    if(base_memcmp(e, want, 11) || !(e[11] & FS_ATTR_DIRECTORY))
        problem(c, FS_AREA_DIRECTORIES, c->path,
                index == 0 ? "does not start with its \".\" entry" : "has no \"..\" entry after its \".\"");
    else if(first != right && !(index == 1 && c->bits == 32 && dir->parent == 0 && first == c->root_cluster))
        problem(c, FS_AREA_DIRECTORIES, c->path,
                index == 0 ? "has a \".\" entry that points elsewhere" : "has a \"..\" entry that points elsewhere");
}

/** Checks one directory entry, and what it holds. */
static void fat_entry_check(checker *c, fat_dir *dir, const uint8_t *e, int depth)
{
    uint8_t  attributes = e[11];
    uint32_t index      = dir->index++;

    if((attributes & 0x3F) == 0x0F)
    {
        fat_lfn(c, dir, e);
        return;
    }

    // A subdirectory's first two entries are "." and "..".
    if(!dir->root && index < 2)
    {
        orphan_lfn(c, dir);
        fat_dots(c, dir, e, index);

        if(e[0] == '.') return;
    }

    if(attributes & FS_ATTR_VOLUME && !(attributes & FS_ATTR_DIRECTORY))
    {
        orphan_lfn(c, dir);

        if(!dir->root)
            problem(c, FS_AREA_DIRECTORIES, c->path, "has a volume label outside the root directory");
        else if(dir->label_seen)
            problem(c, FS_AREA_DIRECTORIES, c->path, "has more than one volume label");
        else if(!c->report->label[0])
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

        dir->label_seen = true;
        return;
    }

    char   name[16];
    size_t back;

    short_name(e, name);
    back = enter(c, name);

    // A long name belongs to the short entry after it, which its checksum names.
    if(dir->lfn_pending)
    {
        if(dir->lfn_expected)
            problem(c, FS_AREA_DIRECTORIES, c->path, "has a long name with pieces missing");
        else if(dir->lfn_checksum != lfn_checksum(e))
            problem(c, FS_AREA_DIRECTORIES, c->path, "has a long name that belongs to another short name");

        dir->lfn_pending = false;
    }

    const char *bad = e[0] == '.' ? "has a name that starts with a dot" : bad_short_name(e);

    if(bad) problem(c, FS_AREA_DIRECTORIES, c->path, bad);

    if(!add_name(c, &dir->names, (const char *)e, 11))
        problem(c, FS_AREA_DIRECTORIES, c->path, "has the same name as another entry in its directory");

    if(attributes & 0xC0) problem(c, FS_AREA_DIRECTORIES, c->path, "has attribute bits DOS does not define");

    if(!valid_date(get16(e + 24), false) || !valid_time(get16(e + 22)) || !valid_date(get16(e + 16), true) ||
       !valid_time(get16(e + 14)) || !valid_date(get16(e + 18), true))
        problem(c, FS_AREA_DIRECTORIES, c->path, "has an invalid date or time");

    uint32_t first     = get16(e + 26) | (c->bits == 32 ? (uint32_t)get16(e + 20) << 16 : 0);
    uint64_t size      = get32(e + 28);
    bool     directory = attributes & FS_ATTR_DIRECTORY;
    chain    clusters;

    follow(c, first, false, 0, c->path, directory, &clusters);
    count_entry(c, attributes, clusters.count);
    visit(c, attributes, size, clusters.fragments);

    if(!directory)
        check_size(c, c->path, size, clusters.count);
    else if(size)
        problem(c, FS_AREA_DIRECTORIES, c->path, "is a directory with a size");

    if(directory && !first)
        problem(c, FS_AREA_DIRECTORIES, c->path, "is a directory without clusters");
    else if(directory && depth >= MAX_DEPTH)
        problem(c, FS_AREA_DIRECTORIES, c->path, "is nested too deep to check");
    else if(directory)
    {
        // The directory's entries, cluster by cluster.
        fat_dir  sub         = {.self = first, .parent = dir->root ? 0 : dir->self, .names = {.width = 11}};
        uint32_t per_cluster = c->cluster_size / 32;
        uint8_t *data        = c->device->allocate(c->cluster_size);
        bool     ended       = false;

        for(uint32_t i = 0; data && i < clusters.count && !ended; i++)
        {
            if(!read_sectors(c, cluster_sector(c, clusters.list[i]), c->cluster_sectors, data))
            {
                problem(c, FS_AREA_DIRECTORIES, c->path, "cannot be read");
                break;
            }

            fat_directory(c, &sub, data, per_cluster, depth + 1, &ended);
        }

        orphan_lfn(c, &sub);

        if(sub.index < 2) problem(c, FS_AREA_DIRECTORIES, c->path, "is missing its \".\" and \"..\" entries");

        free_names(c, &sub.names);

        if(data) c->device->free(data);
    }

    release(c, &clusters);
    c->path[back] = '\0';
}

static void fat_directory(checker *c, fat_dir *dir, const uint8_t *entries, uint32_t count, int depth, bool *done)
{
    for(uint32_t i = 0; i < count && !c->cancelled; i++)
    {
        const uint8_t *e = entries + i * 32;

        if(!e[0])
        {
            *done = true;
            return;
        }

        if(e[0] == 0xE5)
        {
            orphan_lfn(c, dir);
            dir->index++;
            continue;
        }

        fat_entry_check(c, dir, e, depth);
    }
}

static fs_status check_fat_directories(checker *c)
{
    fat_dir root  = {.root = true, .names = {.width = 11}};
    bool    ended = false;

    if(c->bits != 32)
    {
        // The fixed root directory, read whole.
        uint8_t *data = c->device->allocate(c->root_sectors * c->sector_size);

        if(!data) return FS_NO_MEMORY;

        if(read_sectors(c, c->root_start, (uint32_t)c->root_sectors, data))
            fat_directory(c, &root, data, (uint32_t)(c->root_sectors * c->sector_size / 32), 0, &ended);
        else
            problem(c, FS_AREA_DIRECTORIES, "\\", "cannot be read");

        c->device->free(data);
    }
    else
    {
        chain clusters;

        follow(c, c->root_cluster, false, 0, "\\", true, &clusters);
        c->report->directory_clusters += clusters.count;

        for(uint32_t i = 0; i < clusters.count && !ended; i++)
        {
            if(!read_sectors(c, cluster_sector(c, clusters.list[i]), c->cluster_sectors, c->buffer)) break;

            fat_directory(c, &root, c->buffer, c->cluster_size / 32, 0, &ended);
        }

        release(c, &clusters);
    }

    orphan_lfn(c, &root);
    free_names(c, &root.names);
    return FS_OK;
}

// ----- The FAT boot sector, its backup and FSInfo

static void check_fat_boot(checker *c, const uint8_t *boot)
{
    if(!(boot[0] == 0xEB && boot[2] == 0x90) && boot[0] != 0xE9)
        problem(c, FS_AREA_BOOT, "", "has a boot sector that does not start with a jump");

    if(c->media != 0xF0 && c->media < 0xF8) problem(c, FS_AREA_BOOT, "", "has an invalid media descriptor");

    if(c->total_sectors > c->device->sectors)
        problem(c, FS_AREA_BOOT, "", "is larger than the partition or disk that holds it");

    if(c->bits != 32 && (get16(boot + 17) * 32) % c->sector_size)
        problem(c, FS_AREA_BOOT, "", "has a root directory that does not fill whole sectors");

    if(c->bits != 32) return;

    // FAT32: the backup boot sector, and FSInfo.
    uint32_t backup = get16(boot + 50), fsinfo = get16(boot + 48);
    uint8_t *sector = c->buffer;

    if(backup && backup < c->fat_start)
    {
        if(!read_sectors(c, backup, 1, sector) || base_memcmp(sector, boot, 90) || sector[510] != 0x55 ||
           sector[511] != 0xAA)
            problem(c, FS_AREA_BOOT, "", "has a backup boot sector that differs from the boot sector");
    }
    else
        problem(c, FS_AREA_BOOT, "", "has no backup boot sector");

    if(!fsinfo || fsinfo >= c->fat_start || !read_sectors(c, fsinfo, 1, sector) || get32(sector) != 0x41615252 ||
       get32(sector + 484) != 0x61417272 || get32(sector + 508) != 0xAA550000)
    {
        problem(c, FS_AREA_BOOT, "", "has no valid FSInfo sector");
        return;
    }

    // Kept to compare with the free clusters once they are counted.
    c->has_fsinfo  = true;
    c->fsinfo_free = get32(sector + 488);
    c->fsinfo_next = get32(sector + 492);
}

// ----- exFAT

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

/** The name hash of exFAT: the up-cased name's UTF-16 bytes. False when the name is not ASCII, as only that is known.
 */
static bool name_hash(const uint8_t *set, uint32_t count, uint32_t length, uint16_t *hash)
{
    uint16_t h = 0;

    for(uint32_t e = 2, done = 0; e < count && done < length; e++)
        for(int i = 0; i < 15 && done < length; i++, done++)
        {
            uint16_t u = get16(set + e * 32 + 2 + i * 2);

            if(u >= 0x80) return false;
            if(u >= 'a' && u <= 'z') u = (uint16_t)(u - 32);

            h = (uint16_t)(((h & 1) ? 0x8000 : 0) + (h >> 1) + (u & 0xFF));
            h = (uint16_t)(((h & 1) ? 0x8000 : 0) + (h >> 1) + (u >> 8));
        }

    *hash = h;
    return true;
}

static void exfat_directory(checker *c, const chain *clusters, int depth);

/** Checks the entry set starting at @p set, of @p count entries in all, and what it holds. */
static void exfat_file(checker *c, name_list *names, const uint8_t *set, uint32_t count, int depth)
{
    char name[512] = "";

    if(count < 2 || set[32] != 0xC0)
    {
        problem(c, FS_AREA_DIRECTORIES, c->path, "has a file entry without its stream");
        return;
    }

    const uint8_t *stream = set + 32;
    uint32_t       length = stream[3];
    size_t         n      = 0;

    for(uint32_t e = 2, done = 0; e < count && done < length; e++)
    {
        if(set[e * 32] != 0xC1) break;

        for(int i = 0; i < 15 && done < length; i++, done++)
            n = put_utf8(name, n, sizeof(name), get16(set + e * 32 + 2 + i * 2));
    }

    size_t back = enter(c, name);

    if(set_checksum(set, count) != get16(set + 2))
        problem(c, FS_AREA_DIRECTORIES, c->path, "has an entry set with a wrong checksum");

    if(!length || count < 2 + (length + 14) / 15)
        problem(c, FS_AREA_DIRECTORIES, c->path, "has a name that does not fit its entry set");

    for(uint32_t e = 2; e < count; e++)
        if(set[e * 32] >= 0xC0 && set[e * 32] <= 0xDF && set[e * 32] != 0xC0 && set[e * 32] != 0xC1)
            problem(c, FS_AREA_DIRECTORIES, c->path, "has an entry of a critical kind exFAT does not define");

    uint16_t hash;

    if(name_hash(set, count, length, &hash) && hash != get16(stream + 4))
        problem(c, FS_AREA_DIRECTORIES, c->path, "has a name hash that does not match its name");

    if(!add_name(c, names, name, n))
        problem(c, FS_AREA_DIRECTORIES, c->path, "has the same name as another entry in its directory");

    uint8_t  attributes = (uint8_t)get16(set + 4);
    bool     directory  = attributes & FS_ATTR_DIRECTORY;
    uint64_t size       = get64(stream + 24);
    uint32_t first      = get32(stream + 20);

    if(get64(stream + 8) > size) problem(c, FS_AREA_FILES, c->path, "has more valid data than it has data");

    if(!(stream[1] & 1) && first) problem(c, FS_AREA_FILES, c->path, "has clusters but says it may not have any");

    chain clusters;

    follow(c, first, stream[1] & 2, (size + c->cluster_size - 1) / c->cluster_size, c->path, directory, &clusters);
    count_entry(c, attributes, clusters.count);
    visit(c, attributes, size, clusters.fragments);
    check_size(c, c->path, size, clusters.count);

    if(directory && depth < MAX_DEPTH) exfat_directory(c, &clusters, depth + 1);

    release(c, &clusters);
    c->path[back] = '\0';
}

/** The up-case table's checksum, over its data. */
static void check_upcase(checker *c, uint32_t first, uint64_t size, uint32_t checksum)
{
    uint32_t sum  = 0;
    uint64_t done = 0;

    for(uint32_t cluster = first; done < size && in_heap(c, cluster);)
    {
        if(!read_sectors(c, cluster_sector(c, cluster), c->cluster_sectors, c->buffer)) return;

        for(uint32_t i = 0; i < c->cluster_size && done < size; i++, done++)
            sum = ((sum & 1) ? 0x80000000 : 0) + (sum >> 1) + c->buffer[i];

        uint32_t next = fat_entry(c, cluster);

        cluster = next && !end_of_chain(c, next) ? next : cluster + 1;
    }

    if(sum != checksum) problem(c, FS_AREA_FREE_SPACE, "", "has an up-case table with a wrong checksum");
}

/** Checks a directory's entries, reading its clusters in turn. Entry sets may cross clusters. */
static void exfat_directory(checker *c, const chain *clusters, int depth)
{
    uint8_t   set[19 * 32];
    uint32_t  wanted = 0, have = 0;
    name_list names = {.width = 256};

    for(uint32_t i = 0; i < clusters->count && !c->cancelled; i++)
    {
        uint8_t *data = c->device->allocate(c->cluster_size);

        if(!data || !read_sectors(c, cluster_sector(c, clusters->list[i]), c->cluster_sectors, data))
        {
            if(data) c->device->free(data);

            problem(c, FS_AREA_DIRECTORIES, c->path, "cannot be read");
            break;
        }

        bool ended = false;

        for(uint32_t at = 0; at < c->cluster_size && !ended; at += 32)
        {
            const uint8_t *e = data + at;

            if(wanted)
            {
                // A set ends early where a primary entry, or the end, comes before it is whole.
                if(e[0] < 0xC0)
                {
                    problem(c, FS_AREA_DIRECTORIES, c->path, "has an entry set cut short");
                    wanted = 0;
                }
                else
                {
                    base_memcpy(set + have * 32, e, 32);

                    if(++have == wanted)
                    {
                        exfat_file(c, &names, set, wanted, depth);
                        wanted = 0;
                    }

                    continue;
                }
            }

            switch(e[0])
            {
                case 0x00:
                    ended = true;
                    break;
                case 0x83:
                    if(depth == 0)
                    {
                        size_t n = 0;

                        for(int k = 0; k < e[1] && k < 11; k++)
                            n = put_utf8(c->report->label, n, 64, get16(e + 2 + k * 2));
                    }

                    break;
                case 0x81:
                case 0x82:
                {
                    // The allocation bitmap and the up-case table: chained in the FAT, or contiguous when it says
                    // nothing.
                    uint32_t first = get32(e + 20);
                    uint64_t size  = get64(e + 24);
                    chain    ch;

                    if(depth != 0)
                    {
                        problem(c, FS_AREA_DIRECTORIES, c->path, "has a system entry outside the root directory");
                        break;
                    }

                    follow(c, first, in_heap(c, first) && fat_entry(c, first) == 0,
                           (size + c->cluster_size - 1) / c->cluster_size,
                           e[0] == 0x81 ? "Allocation bitmap" : "Up-case table", false, &ch);

                    if(e[0] == 0x82) check_upcase(c, first, size, get32(e + 4));

                    break;
                }
                case 0x85:
                    wanted = (uint32_t)e[1] + 1;
                    have   = 1;
                    base_memcpy(set, e, 32);

                    if(wanted > 19 || wanted < 3)
                    {
                        problem(c, FS_AREA_DIRECTORIES, c->path, "has an entry set of a wrong length");
                        wanted = 0;
                    }

                    break;
                default:
                    if(e[0] >= 0x80 && e[0] <= 0x9F && e[0] != 0xA0)
                        problem(c, FS_AREA_DIRECTORIES, c->path,
                                "has an entry of a critical kind exFAT does not define");
                    else if(e[0] >= 0xC0)
                        problem(c, FS_AREA_DIRECTORIES, c->path, "has a secondary entry outside an entry set");

                    break;
            }
        }

        c->device->free(data);

        if(ended) break;
    }

    if(wanted) problem(c, FS_AREA_DIRECTORIES, c->path, "has an entry set cut short");

    free_names(c, &names);
}

/** The boot region's checksum, its backup and the fields every exFAT volume must have. */
static void check_exfat_boot(checker *c, const uint8_t *boot)
{
    if(boot[0] != 0xEB || boot[1] != 0x76 || boot[2] != 0x90)
        problem(c, FS_AREA_BOOT, "", "has a boot sector that does not start with exFAT's jump");

    for(int i = 11; i < 64; i++)
        if(boot[i])
        {
            problem(c, FS_AREA_BOOT, "", "has bytes that must be zero in its boot sector");
            break;
        }

    if(get16(boot + 104) != 0x0100) problem(c, FS_AREA_BOOT, "", "has an exFAT revision other than 1.00");

    if(c->total_sectors > c->device->sectors)
        problem(c, FS_AREA_BOOT, "", "is larger than the partition or disk that holds it");

    if(c->fat_start < 24 || c->data_start < c->fat_start + c->fat_sectors * c->fats || c->fats > 2 ||
       !in_heap(c, c->root_cluster))
        problem(c, FS_AREA_BOOT, "", "has a boot sector with an impossible layout");

    // The checksum of sectors 0 to 10, in sector 11; then the backup region, sectors 12 to 23.
    uint32_t sum      = 0;
    uint8_t *sector   = c->buffer;
    bool     readable = true;

    for(uint32_t s = 0; s < 11 && readable; s++)
    {
        readable = read_sectors(c, s, 1, sector);

        for(uint32_t i = 0; readable && i < c->sector_size; i++)
            if(s || (i != 106 && i != 107 && i != 112)) sum = ((sum & 1) ? 0x80000000 : 0) + (sum >> 1) + sector[i];
    }

    if(!readable || !read_sectors(c, 11, 1, sector) || get32(sector) != sum)
        problem(c, FS_AREA_BOOT, "", "has a boot region with a wrong checksum");

    uint8_t *backup = c->device->allocate(c->sector_size);

    for(uint32_t s = 0; backup && s < 12; s++)
    {
        // VolumeFlags and PercentInUse change as the volume is used; the backup keeps what they were.
        bool same = read_sectors(c, s, 1, sector) && read_sectors(c, 12 + s, 1, backup);

        if(same && !s)
        {
            sector[106] = backup[106];
            sector[107] = backup[107];
            sector[112] = backup[112];
        }

        if(!same || base_memcmp(sector, backup, c->sector_size))
        {
            problem(c, FS_AREA_BOOT, "", "has a backup boot region that differs from the boot region");
            break;
        }
    }

    if(backup) c->device->free(backup);
}

/** Finds exFAT's allocation bitmap in the root directory, whose chain the FAT gives, and reads it. */
static void load_bitmap(checker *c)
{
    uint32_t bitmap_first = 0, cluster = c->root_cluster;
    uint64_t bitmap_size = 0;

    for(uint32_t n = 0; n < c->clusters && in_heap(c, cluster) && !bitmap_first; n++)
    {
        if(!read_sectors(c, cluster_sector(c, cluster), c->cluster_sectors, c->buffer)) break;

        for(uint32_t at = 0; at < c->cluster_size; at += 32)
            if(c->buffer[at] == 0x81)
            {
                bitmap_first = get32(c->buffer + at + 20);
                bitmap_size  = get64(c->buffer + at + 24);
                break;
            }

        uint32_t next = fat_entry(c, cluster);

        if(!next || end_of_chain(c, next)) break;

        cluster = next;
    }

    if(!bitmap_first || !in_heap(c, bitmap_first) || bitmap_size < (c->clusters + 7) / 8) return;

    uint64_t sectors = (bitmap_size + c->sector_size - 1) / c->sector_size;

    c->bitmap = c->device->allocate(sectors * c->sector_size);

    // The bitmap is contiguous in the clusters.
    if(c->bitmap && !read_sectors(c, cluster_sector(c, bitmap_first), (uint32_t)sectors, c->bitmap))
    {
        c->device->free(c->bitmap);
        c->bitmap = NULL;
    }
}

static fs_status check_exfat(checker *c)
{
    chain root;

    follow(c, c->root_cluster, false, 0, "\\", true, &root);
    c->report->directory_clusters += root.count;

    load_bitmap(c);
    count_in_use(c);
    progress(c, FS_AREA_DIRECTORIES, 0, c->in_use);

    if(!c->bitmap) problem(c, FS_AREA_FREE_SPACE, "", "has no allocation bitmap that can be read");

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
        if(boot[108] < 9 || boot[108] > 12 || boot[108] + boot[109] > 25) return false;

        c->exfat           = true;
        c->bits            = 32;
        c->sector_size     = 1u << boot[108];
        c->cluster_sectors = 1u << boot[109];
        c->total_sectors   = get64(boot + 72);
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
        c->total_sectors   = total;
        c->fat_start       = reserved;
        c->fat_sectors     = fat_size;
        c->fats            = fats;
        c->media           = boot[21];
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

/** The FATs: the media byte and the clean-shutdown bits in their first entries, and the copies. */
static void check_fats(checker *c)
{
    if(c->exfat) return;

    if(c->fat[0] != c->media) problem(c, FS_AREA_FAT, "", "has a FAT whose first entry does not give the media");

    // FAT16 and FAT32 keep "unmounted cleanly" and "no disk errors" in entry 1, set when all is well.
    uint32_t one = fat_entry(c, 1);

    if(c->bits == 16 && (one & 0xC000) != 0xC000)
        problem(c, FS_AREA_FAT, "", "was not unmounted cleanly, or had disk errors");
    else if(c->bits == 32 && (one & 0x0C000000) != 0x0C000000)
        problem(c, FS_AREA_FAT, "", "was not unmounted cleanly, or had disk errors");

    for(uint32_t copy = 1; copy < c->fats; copy++)
        for(uint64_t s = 0; s < c->fat_sectors &&
                            progress(c, FS_AREA_FAT, (copy - 1) * c->fat_sectors + s, (c->fats - 1) * c->fat_sectors);
            s++)
        {
            if(!read_sectors(c, c->fat_start + copy * c->fat_sectors + s, 1, c->buffer)) break;

            if(base_memcmp(c->buffer, c->fat + s * c->sector_size, c->sector_size))
            {
                problem(c, FS_AREA_FAT, "", "has FAT copies that differ");
                return;
            }
        }
}

/** Counts free, bad and lost clusters, and on exFAT compares what was reached with the allocation bitmap. */
static fs_status count_clusters(checker *c)
{
    fs_check_report *report  = c->report;
    uint8_t         *pointed = c->device->allocate((c->clusters + 7) / 8);
    uint64_t         outside = 0;

    if(!pointed) return FS_NO_MEMORY;

    // The lost clusters another lost cluster points to: a lost chain starts at one that none points to.
    base_memset(pointed, 0, (c->clusters + 7) / 8);

    for(uint32_t cluster = 2; !c->exfat && cluster < c->clusters + 2; cluster++)
    {
        uint32_t next = fat_entry(c, cluster);

        if(!is_owned(c, cluster) && next && in_heap(c, next)) pointed[(next - 2) / 8] |= (uint8_t)(1 << (next - 2) % 8);
    }

    bool marked_free = false;

    for(uint32_t cluster = 2; cluster < c->clusters + 2 && progress(c, FS_AREA_FREE_SPACE, cluster - 2, c->clusters);
        cluster++)
    {
        uint32_t value = fat_entry(c, cluster);
        bool     used;

        if(value == bad_mark(c))
        {
            report->bad_clusters++;
            continue;
        }

        // Values that are neither free, an end, nor a cluster of the volume.
        if(!c->exfat && value && !end_of_chain(c, value) && !in_heap(c, value)) outside++;

        if(c->exfat)
            used = c->bitmap ? c->bitmap[(cluster - 2) / 8] & 1 << (cluster - 2) % 8 : is_owned(c, cluster);
        else
            used = value != 0;

        if(!used)
        {
            report->free_clusters++;

            if(is_owned(c, cluster) && !marked_free)
            {
                problem(c, FS_AREA_FREE_SPACE, "", "has clusters in use that are marked free");
                marked_free = true;
            }

            continue;
        }

        if(is_owned(c, cluster)) continue;

        report->lost_clusters++;

        if(c->exfat ? report->lost_clusters == 1 : !(pointed[(cluster - 2) / 8] & 1 << (cluster - 2) % 8))
            report->lost_chains++;
    }

    c->device->free(pointed);

    if(outside) problem(c, FS_AREA_FAT, "", "has FAT entries that point outside the volume");

    if(report->lost_clusters)
        problem(c, FS_AREA_FREE_SPACE, "", "has lost clusters, in use but in no file or directory");

    return FS_OK;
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

    c.fat    = device->allocate(c.fat_sectors * c.sector_size);
    c.owned  = device->allocate((c.clusters + 7) / 8);
    c.buffer = device->allocate(c.cluster_size > c.sector_size ? c.cluster_size : c.sector_size);

    fs_status status = FS_NO_MEMORY;

    if(c.fat && c.owned && c.buffer)
    {
        base_memset(c.owned, 0, (c.clusters + 7) / 8);
        status = read_sectors(&c, c.fat_start, (uint32_t)c.fat_sectors, c.fat) ? FS_OK : FS_IO_ERROR;
    }

    if(status == FS_OK)
    {
        progress(&c, FS_AREA_BOOT, 0, 1);

        if(c.exfat)
            check_exfat_boot(&c, boot);
        else
            check_fat_boot(&c, boot);

        progress(&c, FS_AREA_FAT, 0, 1);
        check_fats(&c);

        if(!c.exfat)
        {
            count_in_use(&c);
            progress(&c, FS_AREA_DIRECTORIES, 0, c.in_use);
        }

        status = c.exfat ? check_exfat(&c) : check_fat_directories(&c);
        progress(&c, FS_AREA_FILES, 1, 1);
    }

    if(status == FS_OK && !c.cancelled) status = count_clusters(&c);

    if(status == FS_OK && c.has_fsinfo)
    {
        if(c.fsinfo_free != 0xFFFFFFFF && c.fsinfo_free != report->free_clusters)
            problem(&c, FS_AREA_BOOT, "", "has a free cluster count in FSInfo that is wrong");

        if(c.fsinfo_next != 0xFFFFFFFF && !in_heap(&c, c.fsinfo_next))
            problem(&c, FS_AREA_BOOT, "", "has a next free cluster in FSInfo outside the volume");
    }

    if(c.fat) device->free(c.fat);
    if(c.owned) device->free(c.owned);
    if(c.buffer) device->free(c.buffer);
    if(c.bitmap) device->free(c.bitmap);

    return status == FS_OK && c.cancelled ? FS_END : status;
}

// ----- The surface

fs_status fs_surface_open(const fs_device *device, fs_surface *surface)
{
    checker         c = {.device = device};
    fs_check_report report;
    uint8_t         boot[4096];

    base_memset(surface, 0, sizeof(*surface));
    c.report = &report;

    if(device->sector_size > sizeof(boot) || !read_boot(&c, boot)) return FS_NOT_FS;

    size_t bits = (c.clusters + 7) / 8;

    c.fat         = device->allocate(c.fat_sectors * c.sector_size);
    c.buffer      = device->allocate(c.cluster_size > c.sector_size ? c.cluster_size : c.sector_size);
    surface->used = device->allocate(bits);
    surface->bad  = device->allocate(bits);

    fs_status status = FS_NO_MEMORY;

    if(c.fat && c.buffer && surface->used && surface->bad)
        status = read_sectors(&c, c.fat_start, (uint32_t)c.fat_sectors, c.fat) ? FS_OK : FS_IO_ERROR;

    if(status == FS_OK)
    {
        if(c.exfat) load_bitmap(&c);

        base_memset(surface->used, 0, bits);
        base_memset(surface->bad, 0, bits);

        for(uint32_t cluster = 2; cluster < c.clusters + 2; cluster++)
        {
            uint32_t value = fat_entry(&c, cluster);
            uint8_t  bit   = (uint8_t)(1 << (cluster - 2) % 8);

            if(value == bad_mark(&c))
                surface->bad[(cluster - 2) / 8] |= bit;
            else if(c.exfat ? c.bitmap && c.bitmap[(cluster - 2) / 8] & bit : value != 0)
                surface->used[(cluster - 2) / 8] |= bit;
        }

        surface->data_start      = c.data_start;
        surface->cluster_sectors = c.cluster_sectors;
        surface->clusters        = c.clusters;
    }

    if(c.fat) device->free(c.fat);
    if(c.buffer) device->free(c.buffer);
    if(c.bitmap) device->free(c.bitmap);

    if(status != FS_OK) fs_surface_close(device, surface);

    return status;
}

void fs_surface_close(const fs_device *device, fs_surface *surface)
{
    if(surface->used) device->free(surface->used);
    if(surface->bad) device->free(surface->bad);

    surface->used = surface->bad = NULL;
}