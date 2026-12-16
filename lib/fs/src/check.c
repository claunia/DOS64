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
#include <fs/names.h>
#include <nls/codepage.h>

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
    uint32_t fsinfo_free, fsinfo_next, fsinfo_sector;

    bool      writable;      ///< Repairs can be made: the device is writable and the caller asks.
    uint8_t  *fat_dirty;     ///< One bit for each sector of the FAT changed, to write to every copy.
    uint64_t  bitmap_start;  ///< exFAT: the sector where the allocation bitmap starts.
    uint32_t  bitmap_sectors;
    uint8_t  *bitmap_dirty;  ///< exFAT: one bit for each sector of the bitmap changed.
    uint64_t *saved;         ///< The sectors given to the saving callback, in order.
    size_t    saved_count, saved_capacity;
    uint32_t  next_free;  ///< Where to look for a free cluster next.

    bool     pinned;     ///< The first cluster of the chain being followed cannot move: the boot sector holds it.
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

/**
 * Reports a problem that can be repaired, and asks whether to: @p fix says how, @p other the other way, or NULL.
 * FS_FIX_SKIP when it is not repaired.
 */
static fs_fix_choice ask(checker *c, fs_check_area area, const char *path, const char *text, const char *fix,
                         const char *other)
{
    problem(c, area, path, text);

    if(!c->writable || c->cancelled) return FS_FIX_SKIP;

    fs_fix_choice choice = c->callbacks->fix(c->callbacks->context, area, path, text, fix, other);

    if(choice == FS_FIX_OTHER && !other) choice = FS_FIX_REPAIR;
    if(choice != FS_FIX_SKIP) c->report->fixed++;

    return choice;
}

/** Whether @p sector was given to the saving callback, and where it goes in the list when not. */
static bool was_saved(const checker *c, uint64_t sector, size_t *at)
{
    size_t low = 0, high = c->saved_count;

    while(low < high)
    {
        size_t middle = (low + high) / 2;

        if(c->saved[middle] < sector)
            low = middle + 1;
        else
            high = middle;
    }

    *at = low;
    return low < c->saved_count && c->saved[low] == sector;
}

/** Writes sectors, giving what each held to the saving callback the first time it changes. */
static bool write_out(checker *c, uint64_t sector, uint32_t count, const void *data)
{
    for(uint32_t i = 0; i < count && c->callbacks->saving; i++)
    {
        size_t at;

        if(was_saved(c, sector + i, &at)) continue;

        uint8_t *old = c->device->allocate(c->sector_size);

        if(!old || !c->device->read(c->device->context, sector + i, 1, old))
        {
            if(old) c->device->free(old);

            return false;
        }

        c->callbacks->saving(c->callbacks->context, sector + i, old, c->sector_size);
        c->device->free(old);

        if(c->saved_count == c->saved_capacity)
        {
            size_t    capacity = c->saved_capacity ? c->saved_capacity * 2 : 64;
            uint64_t *bigger   = c->device->allocate(capacity * sizeof(uint64_t));

            if(!bigger) return false;

            if(c->saved)
            {
                base_memcpy(bigger, c->saved, c->saved_count * sizeof(uint64_t));
                c->device->free(c->saved);
            }

            c->saved          = bigger;
            c->saved_capacity = capacity;
        }

        base_memmove(c->saved + at + 1, c->saved + at, (c->saved_count - at) * sizeof(uint64_t));
        c->saved[at] = sector + i;
        c->saved_count++;
    }

    return c->device->write(c->device->context, sector, count, data);
}

/** Changes a FAT entry in memory; flush_fat() writes the sectors changed to every copy. */
static void set_fat(checker *c, uint32_t cluster, uint32_t value)
{
    uint32_t offset;

    if(c->bits == 12)
    {
        offset         = cluster + cluster / 2;
        uint16_t entry = get16(c->fat + offset);

        entry =
            cluster & 1 ? (uint16_t)((entry & 0x000F) | value << 4) : (uint16_t)((entry & 0xF000) | (value & 0xFFF));
        c->fat[offset]     = (uint8_t)entry;
        c->fat[offset + 1] = (uint8_t)(entry >> 8);
    }
    else if(c->bits == 16)
    {
        offset             = cluster * 2;
        c->fat[offset]     = (uint8_t)value;
        c->fat[offset + 1] = (uint8_t)(value >> 8);
    }
    else
    {
        // FAT32 keeps the top four bits of each entry as they are.
        offset         = cluster * 4;
        uint32_t keep  = c->exfat ? 0 : get32(c->fat + offset) & 0xF0000000;
        uint32_t entry = keep | (value & (c->exfat ? 0xFFFFFFFF : 0x0FFFFFFF));

        for(int i = 0; i < 4; i++) c->fat[offset + i] = (uint8_t)(entry >> (8 * i));
    }

    uint32_t first = offset / c->sector_size, last = (offset + (c->bits == 32 ? 3 : 1)) / c->sector_size;

    for(uint32_t sector = first; sector <= last && c->fat_dirty; sector++)
        c->fat_dirty[sector / 8] |= (uint8_t)(1 << sector % 8);
}

/** The end-of-chain value of this FAT. */
static uint32_t end_mark(const checker *c)
{ return c->bits == 12 ? 0xFFF : c->bits == 16 ? 0xFFFF : c->exfat ? 0xFFFFFFFF : 0x0FFFFFFF; }

/** Writes the FAT sectors changed, to every copy of the FAT. */
static bool flush_fat(checker *c)
{
    bool ok = true;

    for(uint64_t s = 0; c->fat_dirty && s < c->fat_sectors; s++)
    {
        if(!(c->fat_dirty[s / 8] & 1 << s % 8)) continue;

        for(uint32_t copy = 0; copy < c->fats; copy++)
            ok = write_out(c, c->fat_start + copy * c->fat_sectors + s, 1, c->fat + s * c->sector_size) && ok;

        c->fat_dirty[s / 8] &= (uint8_t)~(1 << s % 8);
    }

    return ok;
}

static void unown(checker *c, uint32_t cluster) { c->owned[(cluster - 2) / 8] &= (uint8_t)~(1 << (cluster - 2) % 8); }

/** Marks a cluster in use or free in exFAT's allocation bitmap; flush_bitmap() writes what changed. */
static void set_bitmap(checker *c, uint32_t cluster, bool used)
{
    if(!c->exfat || !c->bitmap) return;

    uint32_t byte = (cluster - 2) / 8;

    if(used)
        c->bitmap[byte] |= (uint8_t)(1 << (cluster - 2) % 8);
    else
        c->bitmap[byte] &= (uint8_t)~(1 << (cluster - 2) % 8);

    uint32_t sector = byte / c->sector_size;

    if(c->bitmap_dirty) c->bitmap_dirty[sector / 8] |= (uint8_t)(1 << sector % 8);
}

static bool flush_bitmap(checker *c)
{
    bool ok = true;

    for(uint32_t s = 0; c->bitmap_dirty && s < c->bitmap_sectors; s++)
        if(c->bitmap_dirty[s / 8] & 1 << s % 8)
            ok = write_out(c, c->bitmap_start + s, 1, c->bitmap + (size_t)s * c->sector_size) && ok;

    return ok;
}

/** A free cluster no file holds, or 0. */
static uint32_t find_free(checker *c)
{
    for(uint32_t n = 0; n < c->clusters; n++)
    {
        uint32_t cluster = 2 + (c->next_free + n) % c->clusters;
        bool     free    = c->exfat ? c->bitmap && !(c->bitmap[(cluster - 2) / 8] & 1 << (cluster - 2) % 8)
                                    : fat_entry(c, cluster) == 0;

        if(free && !is_owned(c, cluster))
        {
            c->next_free = cluster - 1;
            return cluster;
        }
    }

    return 0;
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
    bool      first_changed;  ///< A repair changed the first cluster to first; the entry must say so.
    uint32_t  first;
    bool      unchained;  ///< exFAT: the clusters, contiguous, were given a FAT chain; NoFatChain must be cleared.
} chain;

static bool push(checker *c, chain *out, uint32_t cluster)
{
    if(out->count == out->capacity)
    {
        uint32_t  capacity = out->capacity ? out->capacity * 2 : 16;
        uint32_t *bigger   = c->device->allocate(capacity * sizeof(uint32_t));

        if(!bigger) return false;

        if(out->list)
        {
            base_memcpy(bigger, out->list, out->count * sizeof(uint32_t));
            c->device->free(out->list);
        }

        out->list     = bigger;
        out->capacity = capacity;
    }

    out->list[out->count] = cluster;
    return true;
}

/** Ends the chain after @p previous, or empties it when @p previous is 0. */
static void cut(checker *c, uint32_t previous, chain *out)
{
    if(previous)
        set_fat(c, previous, end_mark(c));
    else
    {
        out->first_changed = true;
        out->first         = 0;
    }
}

/**
 * Gives a file its own copies of the clusters from @p shared on, which another file holds too, linking them after
 * @p previous; the file is cut there when they cannot all be copied.
 */
static void copy_shared(checker *c, uint32_t previous, uint32_t shared, chain *out, bool keep)
{
    uint8_t *data = c->device->allocate(c->cluster_size);
    uint32_t last = previous, from = shared;

    for(uint32_t guard = 0; data && guard < c->clusters; guard++)
    {
        uint32_t fresh = find_free(c);

        if(!fresh || !read_sectors(c, cluster_sector(c, from), c->cluster_sectors, data) ||
           !write_out(c, cluster_sector(c, fresh), c->cluster_sectors, data))
            break;

        own(c, fresh);
        set_fat(c, fresh, end_mark(c));
        set_bitmap(c, fresh, true);

        if(last)
            set_fat(c, last, fresh);
        else
        {
            out->first_changed = true;
            out->first         = fresh;
        }

        if(keep) push(c, out, fresh);

        out->count++;
        out->fragments++;
        last = fresh;

        uint32_t next = fat_entry(c, from);

        if(end_of_chain(c, next) || !in_heap(c, next) || next == bad_mark(c)) break;

        from = next;
    }

    if(data) c->device->free(data);

    // Nothing could be copied: the file ends before the shared clusters.
    if(last == previous) cut(c, previous, out);
}

/** Whether the surface scan could not read @p cluster, which is not marked bad yet. */
static bool unreadable(const checker *c, uint32_t cluster)
{
    const uint8_t *bits = c->callbacks ? c->callbacks->unreadable : NULL;

    return bits && bits[(cluster - 2) / 8] & 1 << (cluster - 2) % 8 && fat_entry(c, cluster) != bad_mark(c);
}

/**
 * Moves what @p cluster holds to a free cluster, the sectors that cannot be read left zero, linking it after
 * @p previous in its place, and marks @p cluster bad. The new cluster, or 0 when there is no free one.
 */
static uint32_t move_cluster(checker *c, uint32_t previous, uint32_t cluster, chain *out)
{
    uint32_t fresh = find_free(c);
    uint8_t *data  = fresh ? c->device->allocate(c->cluster_size) : NULL;

    if(!data) return 0;

    for(uint32_t s = 0; s < c->cluster_sectors; s++)
        if(!read_sectors(c, cluster_sector(c, cluster) + s, 1, data + (size_t)s * c->sector_size))
            base_memset(data + (size_t)s * c->sector_size, 0, c->sector_size);

    bool written = write_out(c, cluster_sector(c, fresh), c->cluster_sectors, data);

    c->device->free(data);

    if(!written) return 0;

    set_fat(c, fresh, fat_entry(c, cluster));
    set_fat(c, cluster, bad_mark(c));
    set_bitmap(c, fresh, true);
    set_bitmap(c, cluster, true);
    c->report->marked_bad++;

    if(previous)
        set_fat(c, previous, fresh);
    else
    {
        out->first_changed = true;
        out->first         = fresh;
    }

    return fresh;
}

/** Gives @p length contiguous clusters from @p first a FAT chain, so that they need not stay together. */
static void give_chain(checker *c, uint32_t first, uint64_t length, chain *out)
{
    for(uint64_t i = 0; i < length; i++)
        set_fat(c, first + (uint32_t)i, i + 1 < length ? first + (uint32_t)i + 1 : end_mark(c));

    out->unchained = true;
}

/**
 * Follows a chain from @p first, marking its clusters; with @p contiguous, @p length clusters in a row as exFAT's
 * NoFatChain says. Problems go to @p path, and when repaired the chain is cut or the shared clusters copied; a new
 * first cluster is left in @p out for the caller's entry. With @p keep, the clusters are listed in @p out.
 */
static void follow(checker *c, uint32_t first, bool contiguous, uint64_t length, const char *path, bool keep,
                   chain *out)
{
    *out = (chain){0};

    if(!first) return;

    uint32_t cluster = first, previous = 0;
    int      move = -1;  ///< Whether to move the data out of clusters the surface scan could not read.

    for(uint64_t n = 0; !c->cancelled; n++)
    {
        if(!in_heap(c, cluster))
        {
            if(ask(c, FS_AREA_FILES, path, "contains an invalid cluster", "End the file before it", NULL) &&
               !contiguous)
                cut(c, previous, out);

            break;
        }

        if(is_owned(c, cluster))
        {
            c->report->cross_linked++;

            fs_fix_choice choice = ask(c, FS_AREA_FILES, path, "is cross-linked with another file or directory",
                                       "Give it its own copy of the shared clusters", "End the file before them");

            if(choice == FS_FIX_REPAIR && !contiguous)
                copy_shared(c, previous, cluster, out, keep);
            else if(choice != FS_FIX_SKIP && !contiguous)
                cut(c, previous, out);

            break;
        }

        if(unreadable(c, cluster))
        {
            // The clusters a boot sector or a system entry points to first, or keeps together, stay where they are.
            if(c->pinned && (!previous || contiguous))
                problem(c, FS_AREA_FILES, path, "has data the surface scan could not read, which cannot be moved");
            else
            {
                if(move < 0)
                    move = ask(c, FS_AREA_FILES, path, "has data in clusters the surface scan could not read",
                               "Move it to good clusters, and mark those bad", NULL) != FS_FIX_SKIP;

                if(move && contiguous)
                {
                    give_chain(c, first, length, out);
                    contiguous = false;
                }

                uint32_t fresh = move ? move_cluster(c, previous, cluster, out) : 0;

                if(fresh) cluster = fresh;
            }
        }

        own(c, cluster);

        if(!previous || cluster != previous + 1) out->fragments++;

        if(keep && !push(c, out, cluster)) break;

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
            if(ask(c, FS_AREA_FILES, path, "contains a cluster marked bad", "End the file before it", NULL))
                set_fat(c, cluster, end_mark(c));

            break;
        }

        if(next < 2)
        {
            if(ask(c, FS_AREA_FILES, path, "has a chain that ends in a free cluster", "End the file there", NULL))
                set_fat(c, cluster, end_mark(c));

            break;
        }

        cluster = next;
    }
}

static void release(checker *c, chain *ch)
{
    if(ch->list) c->device->free(ch->list);
}

/** Checks that @p size bytes fill @p clusters clusters; true when the user wants that repaired. */
static bool check_size(checker *c, const char *path, uint64_t size, uint32_t clusters)
{
    uint64_t needed = (size + c->cluster_size - 1) / c->cluster_size;

    if(needed == clusters) return false;

    return ask(c, FS_AREA_FILES, path, "has a size that does not match its allocation",
               needed > clusters ? "Make its size what its clusters hold" : "Free the clusters past its size",
               NULL) != FS_FIX_SKIP;
}

/**
 * Repairs a size that does not match its chain: a size larger than the chain becomes what the chain holds, and the
 * clusters past a smaller one are freed when the FAT chains them. The new size.
 */
static uint64_t trim(checker *c, chain *ch, uint64_t size, bool chained)
{
    uint64_t needed = (size + c->cluster_size - 1) / c->cluster_size, held = (uint64_t)ch->count * c->cluster_size;

    if(needed > ch->count || !chained || !ch->list) return held < size ? held : size;

    for(uint32_t i = (uint32_t)needed; i < ch->count; i++)
    {
        set_fat(c, ch->list[i], 0);
        set_bitmap(c, ch->list[i], false);
        unown(c, ch->list[i]);
    }

    if(needed)
        set_fat(c, ch->list[needed - 1], end_mark(c));
    else
    {
        ch->first_changed = true;
        ch->first         = 0;
    }

    ch->count = (uint32_t)needed;
    return size;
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
    uint8_t  *lfn_entries[20];  ///< The pieces of the pending long name in the buffer being read, to delete them.
    unsigned  lfn_count;
    name_list names;
    bool      label_seen;
    bool      dirty;  ///< An entry of the buffer being read changed: it is written back.
} fat_dir;

/** The 8.3 name of a directory entry, as DOS shows it. */
/** The code page short names and labels are read in: the device's, or 437 (D052). */
static const nls_codepage *codepage_of(const checker *c)
{ return c->device->codepage ? c->device->codepage : nls_codepage_find(437); }

/** An entry's 8.3 name as UTF-8, its bytes read in the code page, for the paths reported. */
static void short_name(const checker *c, const uint8_t *e, char *out, size_t size)
{ fs_short_name_format(e, codepage_of(c), out, size); }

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

static const char forbidden[] = "\"*+,./:;<=>?[\\]|";

/**
 * Whether byte @p i of an 8.3 name is the trail byte of a character of two bytes, which may be any byte from 0x40 up,
 * lowercase letters and backslashes included (D056). A pair never runs from the name into the extension.
 */
static bool trail_at(const nls_codepage *codepage, const uint8_t *e, int i)
{
    int start = i < 8 ? 0 : 8;
    int at    = start;

    while(at < i)
    {
        uint8_t lead = at == 0 && e[0] == 0x05 ? 0xE5 : e[at];

        at += nls_is_lead_byte(codepage, lead) && at + 1 < (start ? 11 : 8) ? 2 : 1;
    }

    return at > i;
}

/** The checks of an 8.3 name's characters: none below a blank, none of those DOS forbids, no lowercase. */
static const char *bad_short_name(const nls_codepage *codepage, const uint8_t *e)
{
    if(e[0] == ' ') return "has a short name that starts with a blank";

    for(int i = 0; i < 11; i++)
    {
        uint8_t ch = e[i];

        if((i == 0 && ch == 0x05) || (ch >= 0x40 && trail_at(codepage, e, i))) continue;
        if(ch < 0x20) return "has a control character in its short name";
        if(ch >= 'a' && ch <= 'z') return "has lowercase letters in its short name";
        if(ch < 0x80 && base_strchr(forbidden, ch)) return "has a character DOS forbids in its short name";
    }

    return NULL;
}

/** Makes an 8.3 name valid: capitals for lowercase letters, '_' for the characters DOS does not allow. */
static void repair_short_name(const nls_codepage *codepage, uint8_t *e)
{
    for(int i = 0; i < 11; i++)
    {
        uint8_t ch = e[i];

        if((i == 0 && ch == 0x05) || (ch >= 0x40 && trail_at(codepage, e, i))) continue;

        if(ch >= 'a' && ch <= 'z')
            e[i] = (uint8_t)(ch - 32);
        else if(ch < 0x20 || (ch < 0x80 && base_strchr(forbidden, ch)) || (i == 0 && ch == ' '))
            e[i] = '_';
    }
}

/** Renames an entry whose name another has, NAME~n in its name's part, until the name is the only one. */
static bool rename_duplicate(checker *c, fat_dir *dir, uint8_t *e)
{
    uint8_t name[11];
    int     length = 8;

    while(length > 0 && e[length - 1] == ' ') length--;

    for(int n = 1; n <= 9; n++)
    {
        base_memcpy(name, e, 11);

        int at = length > 6 ? 6 : length;

        name[at]     = '~';
        name[at + 1] = (uint8_t)('0' + n);

        if(add_name(c, &dir->names, (const char *)name, 11))
        {
            base_memcpy(e, name, 11);
            return true;
        }
    }

    return false;
}

/** The date and time to give an entry whose own are invalid: now, or 1980 when the device keeps no time. */
static void now_stamp(checker *c, uint16_t *date, uint16_t *time)
{
    fs_time t = {0};

    if(c->device->now) c->device->now(&t);

    if(t.year < 1980)
    {
        *date = 1 << 5 | 1;
        *time = 0;
        return;
    }

    *date = (uint16_t)((t.year - 1980) << 9 | t.month << 5 | t.day);
    *time = (uint16_t)(t.hour << 11 | t.minute << 5 | t.second / 2);
}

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

/** Ends a long name that never reached its short entry, deleting its pieces when asked. */
static void orphan_lfn(checker *c, fat_dir *dir)
{
    if(dir->lfn_pending && ask(c, FS_AREA_DIRECTORIES, c->path, "has a long name with no short entry after it",
                               "Delete the long name's entries", NULL))
    {
        for(unsigned i = 0; i < dir->lfn_count; i++) dir->lfn_entries[i][0] = 0xE5;

        dir->dirty = dir->dirty || dir->lfn_count;
    }

    dir->lfn_pending = false;
    dir->lfn_count   = 0;
}

/** Deletes the pieces of the pending long name, whose checksum or order is wrong. */
static void drop_lfn(checker *c, fat_dir *dir, const char *text)
{
    if(ask(c, FS_AREA_DIRECTORIES, c->path, text, "Delete the long name's entries", NULL))
    {
        for(unsigned i = 0; i < dir->lfn_count; i++) dir->lfn_entries[i][0] = 0xE5;

        dir->dirty = dir->dirty || dir->lfn_count;
    }

    dir->lfn_pending = false;
    dir->lfn_count   = 0;
}

/** Checks a long-name piece against the ones before it. */
static void fat_lfn(checker *c, fat_dir *dir, uint8_t *e)
{
    uint8_t order = e[0];

    if(get16(e + 26) && ask(c, FS_AREA_DIRECTORIES, c->path, "has a long-name entry with a cluster",
                            "Clear the cluster of the entry", NULL))
    {
        put16(e + 26, 0);
        dir->dirty = true;
    }

    if(order & 0x40)
    {
        orphan_lfn(c, dir);

        unsigned pieces = order & 0x1F;

        if(!pieces || pieces > 20)
        {
            dir->lfn_entries[0] = e;
            dir->lfn_count      = 1;
            drop_lfn(c, dir, "has a long-name entry with a wrong sequence number");
            return;
        }

        dir->lfn_pending    = true;
        dir->lfn_expected   = pieces - 1;
        dir->lfn_checksum   = e[13];
        dir->lfn_entries[0] = e;
        dir->lfn_count      = 1;
        return;
    }

    if(dir->lfn_count < 20) dir->lfn_entries[dir->lfn_count++] = e;

    if(!dir->lfn_pending || order != dir->lfn_expected || !order)
    {
        drop_lfn(c, dir, "has long-name entries out of order");
        return;
    }

    if(e[13] != dir->lfn_checksum)
    {
        drop_lfn(c, dir, "has long-name entries with different checksums");
        return;
    }

    dir->lfn_expected--;
}

static void fat_directory(checker *c, fat_dir *dir, uint8_t *entries, uint32_t count, int depth, bool *done);

static uint32_t entry_cluster(const checker *c, const uint8_t *e)
{ return get16(e + 26) | (c->bits == 32 ? (uint32_t)get16(e + 20) << 16 : 0); }

static void set_entry_cluster(checker *c, uint8_t *e, uint32_t cluster)
{
    put16(e + 26, (uint16_t)cluster);

    if(c->bits == 32) put16(e + 20, (uint16_t)(cluster >> 16));
}

/** Checks the "." and ".." entries a subdirectory starts with. */
static void fat_dots(checker *c, fat_dir *dir, uint8_t *e, uint32_t index)
{
    static const char dot[] = ".          ", dotdot[] = "..         ";
    const char       *want  = index == 0 ? dot : dotdot;
    uint32_t          first = entry_cluster(c, e);
    uint32_t          right = index == 0 ? dir->self : dir->parent;

    if(base_memcmp(e, want, 11) || !(e[11] & FS_ATTR_DIRECTORY))
        problem(c, FS_AREA_DIRECTORIES, c->path,
                index == 0 ? "does not start with its \".\" entry" : "has no \"..\" entry after its \".\"");
    else if(first != right && !(index == 1 && c->bits == 32 && dir->parent == 0 && first == c->root_cluster) &&
            ask(c, FS_AREA_DIRECTORIES, c->path,
                index == 0 ? "has a \".\" entry that points elsewhere" : "has a \"..\" entry that points elsewhere",
                "Point it where it belongs", NULL))
    {
        set_entry_cluster(c, e, right);
        dir->dirty = true;
    }
}

/** Checks the directory @p first holds, cluster by cluster, writing back the clusters repairs changed. */
static void fat_subdirectory(checker *c, fat_dir *dir, const chain *clusters, uint32_t first, int depth)
{
    fat_dir  sub         = {.self = first, .parent = dir->root ? 0 : dir->self, .names = {.width = 11}};
    uint32_t per_cluster = c->cluster_size / 32;
    uint8_t *data        = c->device->allocate(c->cluster_size);
    bool     ended       = false;
    uint64_t last        = 0;  ///< The sector of the cluster in the buffer.

    for(uint32_t i = 0; data && i < clusters->count && !ended && !c->cancelled; i++)
    {
        uint64_t sector = cluster_sector(c, clusters->list[i]);

        last = sector;

        if(!read_sectors(c, sector, c->cluster_sectors, data))
        {
            problem(c, FS_AREA_DIRECTORIES, c->path, "cannot be read");
            break;
        }

        fat_directory(c, &sub, data, per_cluster, depth + 1, &ended);

        if(sub.dirty) write_out(c, sector, c->cluster_sectors, data);

        sub.dirty = false;
    }

    orphan_lfn(c, &sub);

    // Pieces of a long name the end left behind, deleted in the cluster read last.
    if(sub.dirty && data && last) write_out(c, last, c->cluster_sectors, data);

    if(sub.index < 2) problem(c, FS_AREA_DIRECTORIES, c->path, "is missing its \".\" and \"..\" entries");

    free_names(c, &sub.names);

    if(data) c->device->free(data);
}

/** Checks one directory entry, and what it holds. */
static void fat_entry_check(checker *c, fat_dir *dir, uint8_t *e, int depth)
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

        const char *text = !dir->root        ? "has a volume label outside the root directory"
                           : dir->label_seen ? "has more than one volume label"
                                             : NULL;

        if(text)
        {
            if(ask(c, FS_AREA_DIRECTORIES, c->path, text, "Delete the label's entry", NULL))
            {
                e[0]       = 0xE5;
                dir->dirty = true;
            }

            return;
        }

        if(!c->report->label[0])
        {
            int n = 11;

            while(n && e[n - 1] == ' ') n--;

            nls_codepage_to_utf8(codepage_of(c), (const char *)e, (size_t)n, c->report->label,
                                 sizeof(c->report->label));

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

    char   name[FS_SHORT_TEXT * 4];
    size_t back;

    short_name(c, e, name, sizeof(name));
    back = enter(c, name);

    // A long name belongs to the short entry after it, which its checksum names.
    if(dir->lfn_pending)
    {
        if(dir->lfn_expected)
            drop_lfn(c, dir, "has a long name with pieces missing");
        else if(dir->lfn_checksum != lfn_checksum(e))
            drop_lfn(c, dir, "has a long name that belongs to another short name");

        dir->lfn_pending = false;
        dir->lfn_count   = 0;
    }

    const char *bad = e[0] == '.' ? "has a name that starts with a dot" : bad_short_name(codepage_of(c), e);

    if(bad && ask(c, FS_AREA_DIRECTORIES, c->path, bad, "Replace the characters DOS does not allow", NULL))
    {
        if(e[0] == '.') e[0] = '_';

        repair_short_name(codepage_of(c), e);
        dir->dirty = true;
    }

    if(!add_name(c, &dir->names, (const char *)e, 11) &&
       ask(c, FS_AREA_DIRECTORIES, c->path, "has the same name as another entry in its directory",
           "Give it a name of its own", NULL) &&
       rename_duplicate(c, dir, e))
        dir->dirty = true;

    if(attributes & 0xC0 &&
       ask(c, FS_AREA_DIRECTORIES, c->path, "has attribute bits DOS does not define", "Clear those bits", NULL))
    {
        e[11]      = attributes &= 0x3F;
        dir->dirty = true;
    }

    if((!valid_date(get16(e + 24), false) || !valid_time(get16(e + 22)) || !valid_date(get16(e + 16), true) ||
        !valid_time(get16(e + 14)) || !valid_date(get16(e + 18), true)) &&
       ask(c, FS_AREA_DIRECTORIES, c->path, "has an invalid date or time", "Give it the date and time of now", NULL))
    {
        uint16_t date, time;

        now_stamp(c, &date, &time);
        put16(e + 22, time);
        put16(e + 24, date);

        if(!valid_date(get16(e + 16), true) || !valid_time(get16(e + 14))) put16(e + 16, 0), put16(e + 14, 0);
        if(!valid_date(get16(e + 18), true)) put16(e + 18, 0);

        dir->dirty = true;
    }

    uint32_t first     = entry_cluster(c, e);
    uint64_t size      = get32(e + 28);
    bool     directory = attributes & FS_ATTR_DIRECTORY;
    chain    clusters;

    follow(c, first, false, 0, c->path, directory || c->writable, &clusters);

    if(!directory && check_size(c, c->path, size, clusters.count))
    {
        size = trim(c, &clusters, size, true);
        put32(e + 28, (uint32_t)size);
        dir->dirty = true;
    }

    if(clusters.first_changed)
    {
        first = clusters.first;
        set_entry_cluster(c, e, first);
        dir->dirty = true;

        if(!first && !directory)
        {
            put32(e + 28, 0);
            size = 0;
        }
    }

    count_entry(c, attributes, clusters.count);
    visit(c, attributes, size, clusters.fragments);

    if(directory && size && ask(c, FS_AREA_DIRECTORIES, c->path, "is a directory with a size", "Make its size 0", NULL))
    {
        put32(e + 28, 0);
        dir->dirty = true;
    }

    if(directory && !first)
        problem(c, FS_AREA_DIRECTORIES, c->path, "is a directory without clusters");
    else if(directory && depth >= MAX_DEPTH)
        problem(c, FS_AREA_DIRECTORIES, c->path, "is nested too deep to check");
    else if(directory)
        fat_subdirectory(c, dir, &clusters, first, depth);

    release(c, &clusters);
    c->path[back] = '\0';
}

static void fat_directory(checker *c, fat_dir *dir, uint8_t *entries, uint32_t count, int depth, bool *done)
{
    // The pieces of a long name in an earlier buffer cannot be deleted from this one.
    dir->lfn_count = 0;

    for(uint32_t i = 0; i < count && !c->cancelled; i++)
    {
        uint8_t *e = entries + i * 32;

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
        {
            fat_directory(c, &root, data, (uint32_t)(c->root_sectors * c->sector_size / 32), 0, &ended);
            orphan_lfn(c, &root);

            if(root.dirty) write_out(c, c->root_start, (uint32_t)c->root_sectors, data);
        }
        else
            problem(c, FS_AREA_DIRECTORIES, "\\", "cannot be read");

        c->device->free(data);
    }
    else
    {
        chain clusters;

        c->pinned = true;
        follow(c, c->root_cluster, false, 0, "\\", true, &clusters);
        c->pinned = false;
        c->report->directory_clusters += clusters.count;

        for(uint32_t i = 0; i < clusters.count && !ended && !c->cancelled; i++)
        {
            uint64_t sector = cluster_sector(c, clusters.list[i]);

            if(!read_sectors(c, sector, c->cluster_sectors, c->buffer)) break;

            fat_directory(c, &root, c->buffer, c->cluster_size / 32, 0, &ended);

            if(ended || i + 1 == clusters.count) orphan_lfn(c, &root);

            if(root.dirty) write_out(c, sector, c->cluster_sectors, c->buffer);

            root.dirty = false;
        }

        release(c, &clusters);
    }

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
        if((!read_sectors(c, backup, 1, sector) || base_memcmp(sector, boot, 90) || sector[510] != 0x55 ||
            sector[511] != 0xAA) &&
           ask(c, FS_AREA_BOOT, "", "has a backup boot sector that differs from the boot sector",
               "Copy the boot sector to its backup", NULL))
            write_out(c, backup, 1, boot);
    }
    else
        problem(c, FS_AREA_BOOT, "", "has no backup boot sector");

    if(!fsinfo || fsinfo >= c->fat_start || !read_sectors(c, fsinfo, 1, sector) || get32(sector) != 0x41615252 ||
       get32(sector + 484) != 0x61417272 || get32(sector + 508) != 0xAA550000)
    {
        problem(c, FS_AREA_BOOT, "", "has no valid FSInfo sector");
        return;
    }

    // Kept to compare with the free clusters once they are counted, and to repair then.
    c->fsinfo_sector = fsinfo;
    c->has_fsinfo    = true;
    c->fsinfo_free   = get32(sector + 488);
    c->fsinfo_next   = get32(sector + 492);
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
/** Where each entry of a set is on the disk, to write a repaired set back. */
typedef struct
{
    uint64_t sector[19];
    uint32_t offset[19];
} set_place;

/** Writes the entries of a set back where they came from, with @p checksum its checksum recomputed. */
static void write_set(checker *c, uint8_t *set, uint32_t count, const set_place *place, bool checksum)
{
    uint8_t *sector = c->device->allocate(c->sector_size);

    if(checksum)
    {
        uint16_t sum = set_checksum(set, count);

        set[2] = (uint8_t)sum;
        set[3] = (uint8_t)(sum >> 8);
    }

    for(uint32_t i = 0; sector && i < count; i++)
        if(read_sectors(c, place->sector[i], 1, sector))
        {
            base_memcpy(sector + place->offset[i], set + i * 32, 32);
            write_out(c, place->sector[i], 1, sector);
        }

    if(sector) c->device->free(sector);
}

static void put64(uint8_t *p, uint64_t v)
{
    put32(p, (uint32_t)v);
    put32(p + 4, (uint32_t)(v >> 32));
}

/** What the walk of one exFAT directory keeps: the names in it, for duplicates and for its short name file. */
typedef struct
{
    name_list names;
    uint8_t  *entries;  ///< Each entry's long name: its length in UTF-16 units, then the units, two bytes each.
    size_t    entries_size, entries_capacity;
    bool      has_file;  ///< The directory has a short name file, .dos64-shortnames (D016), with:
    uint8_t   file_set[19 * 32];
    uint32_t  file_count;
    set_place file_place;
    chain     file_chain;
} exfat_dir;

static const char names_file[] = ".dos64-shortnames";

/** Compares a name with the short name file's, without regard to the case of ASCII letters. */
static bool is_names_file(const char *name)
{
    for(size_t i = 0;; i++)
    {
        char a = name[i], b = names_file[i];

        if(a >= 'A' && a <= 'Z') a = (char)(a + 32);
        if(a != b) return false;
        if(!a) return true;
    }
}

/** Keeps an entry's long name, as UTF-16 units, to compare with the short name file. */
static void keep_entry(checker *c, exfat_dir *dir, const uint8_t *set, uint32_t count, uint32_t length)
{
    size_t need = 1 + 2 * (size_t)length;

    if(dir->entries_size + need > dir->entries_capacity)
    {
        size_t   capacity = (dir->entries_capacity + need) * 2;
        uint8_t *bigger   = c->device->allocate(capacity);

        if(!bigger) return;

        if(dir->entries)
        {
            base_memcpy(bigger, dir->entries, dir->entries_size);
            c->device->free(dir->entries);
        }

        dir->entries          = bigger;
        dir->entries_capacity = capacity;
    }

    uint8_t *out = dir->entries + dir->entries_size;

    out[0] = (uint8_t)length;

    for(uint32_t e = 2, done = 0; e < count && done < length; e++)
        for(int i = 0; i < 15 && done < length; i++, done++)
        {
            out[1 + 2 * done]     = set[e * 32 + 2 + i * 2];
            out[1 + 2 * done + 1] = set[e * 32 + 3 + i * 2];
        }

    dir->entries_size += need;
}

static uint16_t fold_unit(uint16_t u) { return u >= 'a' && u <= 'z' ? (uint16_t)(u - 32) : u; }

/** Whether two long names, as UTF-16 units, are the same name: ASCII letters compared without regard to case. */
static bool same_units(const uint8_t *a, const uint8_t *b, uint32_t length)
{
    for(uint32_t i = 0; i < length; i++)
        if(fold_unit(get16(a + 2 * i)) != fold_unit(get16(b + 2 * i))) return false;

    return true;
}

/**
 * Whether a long name, as UTF-16 units, is a valid short name itself, and which. Only names of ASCII characters count:
 * the short name of one with other characters depends on the code page it was given in, which may not be the active
 * one, and any valid record of it holds (D052).
 */
static bool units_short_name(const uint8_t *data, uint32_t length, const nls_codepage *codepage,
                             uint8_t out[FS_SHORT_NAME])
{
    uint16_t units[255];
    char     name[1024];

    for(uint32_t i = 0; i < length; i++)
        if((units[i] = get16(data + 2 * i)) >= 0x80) return false;

    nls_utf16_to_utf8(units, length, name, sizeof(name));

    return fs_short_name_parse(name, codepage, out);
}

/** The records the rebuilt short name file is made of, to look short names up in. */
typedef struct
{
    const uint8_t *data;
    size_t         size;
} record_set;

static bool record_taken(void *context, const uint8_t name[FS_SHORT_NAME])
{
    const record_set *r = context;

    for(size_t at = 0; at + 12 <= r->size; at += 12 + 2 * (size_t)r->data[at + 11])
        if(!base_memcmp(r->data + at, name, FS_SHORT_NAME)) return true;

    return false;
}

/** Frees the clusters of the short name file from @p from on. */
static void free_file_clusters(checker *c, exfat_dir *dir, uint32_t from, bool chained)
{
    for(uint32_t i = from; i < dir->file_chain.count; i++)
    {
        if(chained) set_fat(c, dir->file_chain.list[i], 0);

        set_bitmap(c, dir->file_chain.list[i], false);
        unown(c, dir->file_chain.list[i]);
    }

    if(chained && from) set_fat(c, dir->file_chain.list[from - 1], end_mark(c));
}

/**
 * Checks that a directory's short name file is in step with its entries: whole, a record for every entry, none for
 * entries that are gone, no short name twice, every one valid. Repaired, it is written again with the records that
 * still hold and names for the entries without one, or deleted when that does not fit, for DOS64 to make again.
 */
static void check_names_file(checker *c, exfat_dir *dir)
{
    if(!dir->has_file) return;

    uint8_t *stream  = dir->file_set + 32;
    uint64_t size    = get64(stream + 24);
    bool     chained = !(stream[1] & 2);
    uint64_t room    = (uint64_t)dir->file_chain.count * c->cluster_size;
    uint8_t *bytes   = c->device->allocate(room + 1);
    uint8_t *kept    = bytes ? c->device->allocate(room + dir->entries_size * 2 + 64) : NULL;

    if(!kept)
    {
        if(bytes) c->device->free(bytes);

        return;
    }

    for(uint32_t i = 0; i < dir->file_chain.count; i++)
        if(!read_sectors(c, cluster_sector(c, dir->file_chain.list[i]), c->cluster_sectors,
                         bytes + (size_t)i * c->cluster_size))
            size = 0;

    if(size > room) size = room;

    // The records that hold: well formed, for an entry that is there and has no other, a valid short name given once,
    // the name itself when it is a valid short name. Those come first, so that no alias takes their names.
    const nls_codepage *codepage  = codepage_of(c);
    size_t              kept_size = 0;
    uint32_t            wrong     = 0;
    bool                damaged   = size < 16 || base_memcmp(bytes, "DOS64SFN", 8) || get16(bytes + 8) != 1;
    uint32_t            records = damaged ? 0 : get32(bytes + 12), whole = 0;
    size_t              end = 16;

    for(; whole < records; whole++)
    {
        if(end + 12 > size || !bytes[end + 11] || end + 12 + 2 * (size_t)bytes[end + 11] > size) break;

        end += 12 + 2 * (size_t)bytes[end + 11];
    }

    if(whole < records || (!damaged && end != size)) damaged = true;

    for(int pass = 0; pass < 2; pass++)
    {
        size_t at = 16;

        for(uint32_t r = 0; r < whole; r++)
        {
            const uint8_t *record = bytes + at;
            uint32_t       length = record[11];
            bool           found = false, taken = false;
            record_set     so_far = {kept, kept_size};
            uint8_t        own[FS_SHORT_NAME];
            bool           exact = units_short_name(record + 12, length, codepage, own);

            at += 12 + 2 * (size_t)length;

            if(exact != !pass) continue;

            for(size_t e = 0; e < dir->entries_size && !found; e += 1 + 2 * (size_t)dir->entries[e])
                found = dir->entries[e] == length && same_units(dir->entries + e + 1, record + 12, length);

            for(size_t k = 0; k < kept_size && !taken; k += 12 + 2 * (size_t)kept[k + 11])
                taken = kept[k + 11] == length && same_units(kept + k + 12, record + 12, length);

            if(found && !taken && !bad_short_name(codepage, record) && !record_taken(&so_far, record) &&
               (!exact || !base_memcmp(own, record, FS_SHORT_NAME)))
            {
                base_memcpy(kept + kept_size, record, 12 + 2 * (size_t)length);
                kept_size += 12 + 2 * (size_t)length;
            }
            else
                wrong++;
        }
    }

    // The entries no record names.
    uint32_t missing = 0;

    for(size_t e = 0; e < dir->entries_size; e += 1 + 2 * (size_t)dir->entries[e])
    {
        bool found = false;

        for(size_t k = 0; k < kept_size && !found; k += 12 + 2 * (size_t)kept[k + 11])
            found = kept[k + 11] == dir->entries[e] && same_units(kept + k + 12, dir->entries + e + 1, dir->entries[e]);

        if(!found) missing++;
    }

    if((damaged || wrong || missing) &&
       ask(c, FS_AREA_DIRECTORIES, c->path,
           damaged ? "has a damaged short name file"
           : wrong ? "has a short name file with records of entries that are gone, or wrong"
                   : "has entries that its short name file gives no short name",
           "Bring the short name file up to date", NULL))
    {
        // A short name for each entry without one, as DOS64 gives them.
        for(size_t e = 0; e < dir->entries_size; e += 1 + 2 * (size_t)dir->entries[e])
        {
            uint32_t length = dir->entries[e];
            bool     found  = false;

            for(size_t k = 0; k < kept_size && !found; k += 12 + 2 * (size_t)kept[k + 11])
                found = kept[k + 11] == length && same_units(kept + k + 12, dir->entries + e + 1, length);

            if(found) continue;

            uint16_t   units[255];
            char       name[1024];
            uint8_t    short_name[FS_SHORT_NAME];
            record_set so_far = {kept, kept_size};

            for(uint32_t i = 0; i < length; i++) units[i] = get16(dir->entries + e + 1 + 2 * i);

            nls_utf16_to_utf8(units, length, name, sizeof(name));

            if((!fs_short_name_parse(name, codepage, short_name) || record_taken(&so_far, short_name)) &&
               !fs_alias_make(name, codepage, record_taken, &so_far, short_name))
                continue;

            base_memcpy(kept + kept_size, short_name, FS_SHORT_NAME);
            kept[kept_size + 11] = (uint8_t)length;
            base_memcpy(kept + kept_size + 12, dir->entries + e + 1, 2 * (size_t)length);
            kept_size += 12 + 2 * (size_t)length;
        }

        uint32_t count    = 0;
        uint64_t new_size = 16 + kept_size;
        uint32_t clusters = (uint32_t)((new_size + c->cluster_size - 1) / c->cluster_size);

        for(size_t k = 0; k < kept_size; k += 12 + 2 * (size_t)kept[k + 11]) count++;

        if(count && new_size <= room)
        {
            // Written again in its own clusters; those it no longer needs are freed.
            base_memset(bytes, 0, room);
            base_memcpy(bytes, "DOS64SFN", 8);
            put16(bytes + 8, 1);
            put32(bytes + 12, count);
            base_memcpy(bytes + 16, kept, kept_size);

            for(uint32_t i = 0; i < clusters; i++)
                write_out(c, cluster_sector(c, dir->file_chain.list[i]), c->cluster_sectors,
                          bytes + (size_t)i * c->cluster_size);

            free_file_clusters(c, dir, clusters, chained);
            put64(stream + 24, new_size);
            put64(stream + 8, new_size);
            write_set(c, dir->file_set, dir->file_count, &dir->file_place, true);
        }
        else
        {
            // Nothing to keep, or no room: the file goes, and DOS64 makes it again at the next listing.
            free_file_clusters(c, dir, 0, chained);

            for(uint32_t i = 0; i < dir->file_count; i++) dir->file_set[i * 32] &= 0x7F;

            write_set(c, dir->file_set, dir->file_count, &dir->file_place, false);
        }
    }

    c->device->free(kept);
    c->device->free(bytes);
}

static void exfat_file(checker *c, exfat_dir *dir, uint8_t *set, uint32_t count, const set_place *place, int depth)
{
    char name[512] = "";
    bool dirty     = false;

    if(count < 2 || set[32] != 0xC0)
    {
        if(ask(c, FS_AREA_DIRECTORIES, c->path, "has a file entry without its stream", "Delete the entry", NULL))
        {
            set[0] &= 0x7F;
            write_set(c, set, 1, place, false);
        }

        return;
    }

    uint8_t *stream = set + 32;
    uint32_t length = stream[3];
    size_t   n      = 0;

    for(uint32_t e = 2, done = 0; e < count && done < length; e++)
    {
        if(set[e * 32] != 0xC1) break;

        for(int i = 0; i < 15 && done < length; i++, done++)
            n = put_utf8(name, n, sizeof(name), get16(set + e * 32 + 2 + i * 2));
    }

    size_t back = enter(c, name);

    if(set_checksum(set, count) != get16(set + 2) &&
       ask(c, FS_AREA_DIRECTORIES, c->path, "has an entry set with a wrong checksum", "Correct the checksum", NULL))
        dirty = true;

    if(!length || count < 2 + (length + 14) / 15)
        problem(c, FS_AREA_DIRECTORIES, c->path, "has a name that does not fit its entry set");

    for(uint32_t e = 2; e < count; e++)
        if(set[e * 32] >= 0xC0 && set[e * 32] <= 0xDF && set[e * 32] != 0xC0 && set[e * 32] != 0xC1)
            problem(c, FS_AREA_DIRECTORIES, c->path, "has an entry of a critical kind exFAT does not define");

    uint16_t hash;

    if(name_hash(set, count, length, &hash) && hash != get16(stream + 4) &&
       ask(c, FS_AREA_DIRECTORIES, c->path, "has a name hash that does not match its name", "Correct the hash", NULL))
    {
        put16(stream + 4, hash);
        dirty = true;
    }

    if(!add_name(c, &dir->names, name, n))
        problem(c, FS_AREA_DIRECTORIES, c->path, "has the same name as another entry in its directory");

    // The short name file is compared with the others once they are all known; they are kept for it.
    bool names = depth >= 0 && is_names_file(name);

    if(!names) keep_entry(c, dir, set, count, length);

    uint8_t  attributes = (uint8_t)get16(set + 4);
    bool     directory  = attributes & FS_ATTR_DIRECTORY;
    uint64_t size       = get64(stream + 24);
    uint32_t first      = get32(stream + 20);

    if(get64(stream + 8) > size &&
       ask(c, FS_AREA_FILES, c->path, "has more valid data than it has data", "Make them the same", NULL))
    {
        put64(stream + 8, size);
        dirty = true;
    }

    if(!(stream[1] & 1) && first &&
       ask(c, FS_AREA_FILES, c->path, "has clusters but says it may not have any", "Let it have them", NULL))
    {
        stream[1] |= 1;
        dirty = true;
    }

    bool  contiguous = stream[1] & 2;
    chain clusters;

    follow(c, first, contiguous, (size + c->cluster_size - 1) / c->cluster_size, c->path,
           directory || c->writable || names, &clusters);

    // Clusters moved out of a contiguous run make it a FAT chain.
    if(clusters.unchained)
    {
        stream[1] &= (uint8_t)~2;
        contiguous = false;
        dirty      = true;
    }

    if(check_size(c, c->path, size, clusters.count))
    {
        size = trim(c, &clusters, size, !contiguous);
        put64(stream + 24, size);

        if(get64(stream + 8) > size) put64(stream + 8, size);

        dirty = true;
    }

    // A file left without data has no first cluster either.
    if(clusters.first_changed || (!size && first && dirty))
    {
        first = clusters.first_changed ? clusters.first : 0;
        put32(stream + 20, first);

        // An empty file has no clusters to be contiguous: fsck.exfat wants NoFatChain clear then.
        if(!first)
        {
            size = 0;
            put64(stream + 24, 0);
            put64(stream + 8, 0);
            stream[1] &= (uint8_t)~2;
        }

        dirty = true;
    }

    if(dirty) write_set(c, set, count, place, true);

    count_entry(c, attributes, clusters.count);
    visit(c, attributes, size, clusters.fragments);

    if(directory && depth < MAX_DEPTH) exfat_directory(c, &clusters, depth + 1);

    // The short name file's clusters, which a repair rewrites, stay with the directory.
    if(names && !directory && !dir->has_file && (clusters.list || !clusters.count))
    {
        dir->has_file   = true;
        dir->file_count = count;
        dir->file_place = *place;
        dir->file_chain = clusters;
        base_memcpy(dir->file_set, set, (size_t)count * 32);
        c->path[back] = '\0';
        return;
    }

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
    set_place place;
    uint32_t  wanted = 0, have = 0;
    exfat_dir dir = {.names = {.width = 256}};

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
                    if(ask(c, FS_AREA_DIRECTORIES, c->path, "has an entry set cut short", "Delete what there is of it",
                           NULL))
                    {
                        set[0] &= 0x7F;
                        write_set(c, set, 1, &place, false);
                    }

                    wanted = 0;
                }
                else
                {
                    base_memcpy(set + have * 32, e, 32);
                    place.sector[have] = cluster_sector(c, clusters->list[i]) + at / c->sector_size;
                    place.offset[have] = at % c->sector_size;

                    if(++have == wanted)
                    {
                        exfat_file(c, &dir, set, wanted, &place, depth);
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

                    c->pinned = true;
                    follow(c, first, in_heap(c, first) && fat_entry(c, first) == 0,
                           (size + c->cluster_size - 1) / c->cluster_size,
                           e[0] == 0x81 ? "Allocation bitmap" : "Up-case table", false, &ch);
                    c->pinned = false;

                    if(e[0] == 0x82) check_upcase(c, first, size, get32(e + 4));

                    break;
                }
                case 0x85:
                    wanted          = (uint32_t)e[1] + 1;
                    have            = 1;
                    place.sector[0] = cluster_sector(c, clusters->list[i]) + at / c->sector_size;
                    place.offset[0] = at % c->sector_size;
                    base_memcpy(set, e, 32);

                    if(wanted > 19 || wanted < 3)
                    {
                        if(ask(c, FS_AREA_DIRECTORIES, c->path, "has an entry set of a wrong length",
                               "Delete its file entry", NULL))
                        {
                            set[0] &= 0x7F;
                            write_set(c, set, 1, &place, false);
                        }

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

    if(wanted && ask(c, FS_AREA_DIRECTORIES, c->path, "has an entry set cut short", "Delete what there is of it", NULL))
    {
        set[0] &= 0x7F;
        write_set(c, set, 1, &place, false);
    }

    check_names_file(c, &dir);
    release(c, &dir.file_chain);
    free_names(c, &dir.names);

    if(dir.entries) c->device->free(dir.entries);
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

    if(readable && (!read_sectors(c, 11, 1, sector) || get32(sector) != sum) &&
       ask(c, FS_AREA_BOOT, "", "has a boot region with a wrong checksum", "Write the checksum again", NULL))
    {
        // Sector 11 holds the checksum over and over.
        for(uint32_t i = 0; i + 4 <= c->sector_size; i += 4) put32(sector + i, sum);

        write_out(c, 11, 1, sector);
    }
    else if(!readable)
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
            if(ask(c, FS_AREA_BOOT, "", "has a backup boot region that differs from the boot region",
                   "Copy the boot region to its backup", NULL))
                for(uint32_t copy = 0; copy < 12; copy++)
                    if(read_sectors(c, copy, 1, sector)) write_out(c, 12 + copy, 1, sector);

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

    c->bitmap         = c->device->allocate(sectors * c->sector_size);
    c->bitmap_start   = cluster_sector(c, bitmap_first);
    c->bitmap_sectors = (uint32_t)sectors;

    if(c->writable && !c->bitmap_dirty)
    {
        c->bitmap_dirty = c->device->allocate((sectors + 7) / 8);

        if(c->bitmap_dirty) base_memset(c->bitmap_dirty, 0, (sectors + 7) / 8);
    }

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

    c->pinned = true;
    follow(c, c->root_cluster, false, 0, "\\", true, &root);
    c->pinned = false;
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

    if(c->fat[0] != c->media && ask(c, FS_AREA_FAT, "", "has a FAT whose first entry does not give the media",
                                    "Give it the boot sector's media descriptor", NULL))
    {
        c->fat[0] = c->media;

        if(c->fat_dirty) c->fat_dirty[0] |= 1;
    }

    // FAT16 and FAT32 keep "unmounted cleanly" and "no disk errors" in entry 1, set when all is well.
    uint32_t one = fat_entry(c, 1);

    if(((c->bits == 16 && (one & 0xC000) != 0xC000) || (c->bits == 32 && (one & 0x0C000000) != 0x0C000000)) &&
       ask(c, FS_AREA_FAT, "", "was not unmounted cleanly, or had disk errors", "Mark it clean", NULL))
    {
        if(c->bits == 16)
            c->fat[3] |= 0xC0;
        else
            c->fat[7] |= 0x0C;

        if(c->fat_dirty) c->fat_dirty[0] |= 1;
    }

    for(uint32_t copy = 1; copy < c->fats; copy++)
        for(uint64_t s = 0; s < c->fat_sectors &&
                            progress(c, FS_AREA_FAT, (copy - 1) * c->fat_sectors + s, (c->fats - 1) * c->fat_sectors);
            s++)
        {
            if(!read_sectors(c, c->fat_start + copy * c->fat_sectors + s, 1, c->buffer)) break;

            if(base_memcmp(c->buffer, c->fat + s * c->sector_size, c->sector_size))
            {
                // The first FAT is the one followed: every copy gets it.
                if(ask(c, FS_AREA_FAT, "", "has FAT copies that differ", "Copy the first FAT to the others", NULL) &&
                   c->fat_dirty)
                    base_memset(c->fat_dirty, 0xFF, (c->fat_sectors + 7) / 8);

                return;
            }
        }
}

/** An entry for a lost chain in the root directory: FILEnnnn.CHK, with the chain's clusters as its data. */
static bool save_chain(checker *c, uint32_t first, uint32_t clusters, unsigned *number)
{
    uint8_t *data;
    uint64_t sectors, start;
    uint32_t root_cluster = c->root_cluster;

    // FAT12 and FAT16 have their root directory in one place; FAT32's is a chain, read a cluster at a time.
    for(;;)
    {
        if(c->bits != 32)
        {
            start   = c->root_start;
            sectors = c->root_sectors;
        }
        else
        {
            if(!in_heap(c, root_cluster)) return false;

            start   = cluster_sector(c, root_cluster);
            sectors = c->cluster_sectors;
        }

        data = c->device->allocate(sectors * c->sector_size);

        if(!data || !read_sectors(c, start, (uint32_t)sectors, data))
        {
            if(data) c->device->free(data);

            return false;
        }

        for(uint64_t at = 0; at < sectors * c->sector_size; at += 32)
        {
            uint8_t *e = data + at;

            if(e[0] && e[0] != 0xE5) continue;

            char     name[12];
            uint16_t date, time;

            // FILE0000.CHK on, past the names that are there; the loop's scan finds them in this directory only.
            for(;; (*number)++)
            {
                bool taken = false;

                unsigned digits = *number;

                base_memcpy(name, "FILE0000CHK", 11);

                for(int d = 7; d >= 4; d--, digits /= 10) name[d] = (char)('0' + digits % 10);

                for(uint64_t other = 0; other < sectors * c->sector_size && !taken; other += 32)
                    taken = !base_memcmp(data + other, name, 11);

                if(!taken) break;
            }

            (*number)++;
            base_memset(e, 0, 32);
            base_memcpy(e, name, 11);
            e[11] = FS_ATTR_ARCHIVE;
            now_stamp(c, &date, &time);
            put16(e + 14, time);
            put16(e + 16, date);
            put16(e + 18, date);
            put16(e + 22, time);
            put16(e + 24, date);
            set_entry_cluster(c, e, first);
            put32(e + 28, clusters * c->cluster_size);

            bool ok = write_out(c, start, (uint32_t)sectors, data);

            c->device->free(data);
            return ok;
        }

        c->device->free(data);

        if(c->bits != 32) return false;

        uint32_t next = fat_entry(c, root_cluster);

        if(end_of_chain(c, next)) return false;

        root_cluster = next;
    }
}

/**
 * Repairs the lost clusters: frees them with @p save false; else each chain becomes a file, or is freed when the
 * root directory has no room for it.
 */
static void repair_lost(checker *c, const uint8_t *pointed, bool save)
{
    unsigned number = 0;

    for(uint32_t head = 2; head < c->clusters + 2; head++)
    {
        uint32_t value = fat_entry(c, head);

        if(!value || value == bad_mark(c) || is_owned(c, head)) continue;

        // A chain starts at a lost cluster no other lost cluster points to.
        if(save && pointed[(head - 2) / 8] & 1 << (head - 2) % 8) continue;

        if(!save)
        {
            set_fat(c, head, 0);
            continue;
        }

        uint32_t length = 0, cluster = head;

        for(;;)
        {
            own(c, cluster);
            length++;

            uint32_t next = fat_entry(c, cluster);

            if(end_of_chain(c, next)) break;

            // The chain ends where it leaves the lost clusters.
            if(!in_heap(c, next) || next == bad_mark(c) || is_owned(c, next) || !fat_entry(c, next))
            {
                set_fat(c, cluster, end_mark(c));
                break;
            }

            cluster = next;
        }

        if(!save_chain(c, head, length, &number))
            for(uint32_t at = head, n = 0; n < length; n++)
            {
                uint32_t next = fat_entry(c, at);

                set_fat(c, at, 0);
                unown(c, at);
                at = next;
            }
    }

    // What a loop of lost clusters leaves, with no head, is freed.
    for(uint32_t cluster = 2; save && cluster < c->clusters + 2; cluster++)
        if(fat_entry(c, cluster) && fat_entry(c, cluster) != bad_mark(c) && !is_owned(c, cluster))
            set_fat(c, cluster, 0);
}

/** Marks the free clusters the surface scan could not read as bad, and counts those still left unmarked. */
static void mark_unreadable(checker *c)
{
    fs_check_report *report = c->report;
    bool             asked = false, mark = false;

    for(uint32_t cluster = 2; cluster < c->clusters + 2; cluster++)
    {
        if(!unreadable(c, cluster)) continue;

        bool used =
            c->exfat ? c->bitmap && c->bitmap[(cluster - 2) / 8] & 1 << (cluster - 2) % 8 : fat_entry(c, cluster) != 0;

        if(!used && !is_owned(c, cluster))
        {
            if(!asked)
            {
                asked = true;
                mark  = ask(c, FS_AREA_FREE_SPACE, "", "has free clusters the surface scan could not read",
                            "Mark them bad", NULL) != FS_FIX_SKIP;
            }

            if(mark)
            {
                set_fat(c, cluster, bad_mark(c));
                set_bitmap(c, cluster, true);
                report->marked_bad++;
                report->bad_clusters++;
                report->free_clusters--;
                continue;
            }
        }

        report->unreadable++;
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

    bool marked_free = false, mark_used = false;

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
                marked_free = true;
                mark_used   = ask(c, FS_AREA_FREE_SPACE, "", "has clusters in use that are marked free",
                                  "Mark them in use", NULL);
            }

            // In use after all: no longer counted free.
            if(is_owned(c, cluster) && mark_used)
            {
                set_bitmap(c, cluster, true);
                report->free_clusters--;
            }

            continue;
        }

        if(is_owned(c, cluster)) continue;

        report->lost_clusters++;

        if(c->exfat ? report->lost_clusters == 1 : !(pointed[(cluster - 2) / 8] & 1 << (cluster - 2) % 8))
            report->lost_chains++;
    }

    if(outside) problem(c, FS_AREA_FAT, "", "has FAT entries that point outside the volume");

    if(report->lost_clusters)
    {
        fs_fix_choice choice = ask(c, FS_AREA_FREE_SPACE, "", "has lost clusters, in use but in no file or directory",
                                   c->exfat ? "Free them" : "Save them as files", c->exfat ? NULL : "Free them");

        // exFAT's lost clusters are freed in the bitmap, and in the FAT when it chains them.
        if(choice != FS_FIX_SKIP && c->exfat)
            for(uint32_t cluster = 2; cluster < c->clusters + 2; cluster++)
                if(c->bitmap && c->bitmap[(cluster - 2) / 8] & 1 << (cluster - 2) % 8 && !is_owned(c, cluster))
                {
                    set_bitmap(c, cluster, false);

                    if(fat_entry(c, cluster) && fat_entry(c, cluster) != bad_mark(c)) set_fat(c, cluster, 0);

                    report->free_clusters++;
                }

        if(choice != FS_FIX_SKIP && !c->exfat)
        {
            repair_lost(c, pointed, choice == FS_FIX_REPAIR);

            // What is free now, after the repair.
            report->free_clusters = 0;

            for(uint32_t cluster = 2; cluster < c->clusters + 2; cluster++)
                if(!fat_entry(c, cluster)) report->free_clusters++;
        }
    }

    mark_unreadable(c);
    c->device->free(pointed);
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

    c.fat      = device->allocate(c.fat_sectors * c.sector_size);
    c.owned    = device->allocate((c.clusters + 7) / 8);
    c.buffer   = device->allocate(c.cluster_size > c.sector_size ? c.cluster_size : c.sector_size);
    c.writable = callbacks && callbacks->fix && device->write && !device->read_only;

    if(c.writable)
    {
        c.fat_dirty = device->allocate((c.fat_sectors + 7) / 8);

        if(c.fat_dirty)
            base_memset(c.fat_dirty, 0, (c.fat_sectors + 7) / 8);
        else
            c.writable = false;
    }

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
        bool repair = false;

        if(c.fsinfo_free != 0xFFFFFFFF && c.fsinfo_free != report->free_clusters)
            repair = ask(&c, FS_AREA_BOOT, "", "has a free cluster count in FSInfo that is wrong",
                         "Give FSInfo the count of free clusters", NULL);

        if(c.fsinfo_next != 0xFFFFFFFF && !in_heap(&c, c.fsinfo_next))
            repair = ask(&c, FS_AREA_BOOT, "", "has a next free cluster in FSInfo outside the volume",
                         "Let FSInfo say it does not know", NULL) ||
                     repair;

        // FSInfo with the count found, and no guess at the next free cluster.
        if(repair && read_sectors(&c, c.fsinfo_sector, 1, c.buffer))
        {
            put32(c.buffer + 488, (uint32_t)report->free_clusters);
            put32(c.buffer + 492, 0xFFFFFFFF);
            write_out(&c, c.fsinfo_sector, 1, c.buffer);
        }
    }

    if(status == FS_OK && c.writable && (!flush_fat(&c) || !flush_bitmap(&c))) status = FS_IO_ERROR;

    if(c.fat) device->free(c.fat);
    if(c.owned) device->free(c.owned);
    if(c.buffer) device->free(c.buffer);
    if(c.bitmap) device->free(c.bitmap);
    if(c.fat_dirty) device->free(c.fat_dirty);
    if(c.bitmap_dirty) device->free(c.bitmap_dirty);
    if(c.saved) device->free(c.saved);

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