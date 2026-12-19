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
 * @file move.c
 * @brief DEFRAG's moves: a run of a file's or directory's clusters copied to free space, safely.
 *
 * A move never leaves a file pointing at clusters that are not its own. The copy is written to free clusters and
 * read back; the new clusters are chained in the FAT, and marked in exFAT's bitmap, while nothing points at them yet;
 * the file is relinked, by the cluster before the run or by its entry; and the old clusters are freed last. A power
 * cut at any point leaves the file whole, with lost clusters at worst, which CHKDSK reclaims.
 *
 * exFAT keeps a file in one piece without a FAT chain (NoFatChain). Moving part of such a file chains it first; moving
 * the whole of a file or directory leaves it in one piece, so it loses its chain again.
 */

#include "move.h"

#include <stdlib.h>
#include <string.h>

#define CHUNK_BYTES (1u << 20)  ///< Copied at a time, at most.

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static void put16(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

static void put32(uint8_t *p, uint32_t value)
{
    put16(p, value);
    put16(p + 2, value >> 16);
}

static bool read_sectors(const volume *v, uint64_t sector, uint32_t count, void *buffer)
{ return v->device->read(v->device->context, sector, count, buffer); }

static bool write_sectors(const volume *v, uint64_t sector, uint32_t count, const void *buffer)
{ return v->device->write(v->device->context, sector, count, buffer); }

static uint64_t cluster_sector(const volume *v, uint32_t cluster)
{ return v->data_start + (uint64_t)(cluster - 2) * v->cluster_sectors; }

/** The value the FAT holds for @p cluster, from next[] and owner[]. */
static uint32_t fat_value(const volume *v, uint32_t cluster)
{
    uint32_t mask = v->type == 12 ? 0xFFF : v->type == 16 ? 0xFFFF : v->type == 32 ? 0x0FFFFFFF : 0xFFFFFFFF;

    if(v->owner[cluster] == CLUSTER_BAD) return 0xFFFFFFF7 & mask;

    return v->next[cluster] == CLUSTER_END ? mask : v->next[cluster];
}

/** Writes the FAT entries of the clusters @p first to @p first + @p count - 1 from next[], in every FAT. */
static bool fat_store(volume *v, uint32_t first, uint32_t count)
{
    uint32_t last  = first + count - 1;
    uint32_t width = v->type == 16 ? 2 : 4;
    uint64_t start = v->type == 12 ? first + first / 2 : (uint64_t)first * width;
    uint64_t end   = v->type == 12 ? last + last / 2 + 2 : ((uint64_t)last + 1) * width;
    uint32_t s0 = (uint32_t)(start / v->sector_size), sectors = (uint32_t)((end - 1) / v->sector_size) - s0 + 1;
    uint8_t *fat = malloc((size_t)sectors * v->sector_size);
    bool     ok  = fat && read_sectors(v, v->fat_start + s0, sectors, fat);

    for(uint32_t c = first; ok && c <= last; c++)
    {
        uint32_t value = fat_value(v, c);
        uint8_t *p;

        if(v->type == 12)
        {
            p = fat + (c + c / 2 - (uint64_t)s0 * v->sector_size);

            if(c & 1)
            {
                p[0] = (uint8_t)((p[0] & 0x0F) | (value << 4 & 0xF0));
                p[1] = (uint8_t)(value >> 4);
            }
            else
            {
                p[0] = (uint8_t)value;
                p[1] = (uint8_t)((p[1] & 0xF0) | (value >> 8 & 0x0F));
            }
        }
        else if(v->type == 16)
            put16(fat + ((uint64_t)c * 2 - (uint64_t)s0 * v->sector_size), value);
        else
        {
            p = fat + ((uint64_t)c * 4 - (uint64_t)s0 * v->sector_size);
            put32(p, v->type == 32 ? (get32(p) & 0xF0000000) | value : value);
        }
    }

    for(uint32_t i = 0; ok && i < v->fats; i++)
        ok = write_sectors(v, v->fat_start + (uint64_t)i * v->fat_sectors + s0, sectors, fat);

    free(fat);
    return ok;
}

/** fat_store for the clusters of a list, a run of consecutive ones at a time. */
static bool fat_store_list(volume *v, const uint32_t *clusters, uint32_t count)
{
    for(uint32_t i = 0; i < count;)
    {
        uint32_t n = 1;

        while(i + n < count && clusters[i + n] == clusters[i] + n) n++;

        if(!fat_store(v, clusters[i], n)) return false;

        i += n;
    }

    return true;
}

/** Marks clusters used or free in exFAT's allocation bitmap. */
static bool bitmap_store(volume *v, const uint32_t *clusters, uint32_t count, bool used)
{
    const object *bitmap  = &v->objects[v->owner[v->bitmap_first] - 1];
    uint8_t      *sector  = malloc(v->sector_size);
    uint64_t      current = 0;
    bool          ok      = sector != NULL;

    for(uint32_t i = 0; ok && i < count; i++)
    {
        uint64_t byte  = (clusters[i] - 2) / 8;
        uint32_t index = (uint32_t)(byte / v->cluster_bytes);

        if(index >= bitmap->count)
        {
            ok = false;
            break;
        }

        uint64_t at = cluster_sector(v, bitmap->clusters[index]) + byte % v->cluster_bytes / v->sector_size;

        if(at != current)
        {
            if(current) ok = write_sectors(v, current, 1, sector);

            ok      = ok && read_sectors(v, at, 1, sector);
            current = at;
        }

        uint8_t *p   = sector + byte % v->sector_size;
        uint8_t  bit = (uint8_t)(1u << ((clusters[i] - 2) & 7));

        *p = used ? *p | bit : *p & ~bit;
    }

    if(ok && current) ok = write_sectors(v, current, 1, sector);

    free(sector);
    return ok;
}

/** The sector holding byte @p offset of directory @p index, and where in it the byte is. */
static bool directory_sector(const volume *v, uint32_t index, uint64_t offset, uint64_t *sector, uint32_t *within)
{
    const object *d = &v->objects[index];

    if(d->kind == OBJECT_ROOT && (v->type == 12 || v->type == 16))
    {
        if(offset >= (uint64_t)v->root_sectors * v->sector_size) return false;

        *sector = v->root_start + offset / v->sector_size;
    }
    else
    {
        if(offset / v->cluster_bytes >= d->count) return false;

        *sector =
            cluster_sector(v, d->clusters[offset / v->cluster_bytes]) + offset % v->cluster_bytes / v->sector_size;
    }

    *within = (uint32_t)(offset % v->sector_size);
    return true;
}

/** Reads or writes one 32-byte entry of a directory. */
static bool entry_io(volume *v, uint32_t directory, uint64_t offset, uint8_t *entry, bool write)
{
    uint64_t sector;
    uint32_t within;
    uint8_t *data = malloc(v->sector_size);
    bool     ok = data && directory_sector(v, directory, offset, &sector, &within) && read_sectors(v, sector, 1, data);

    if(ok && write)
    {
        memcpy(data + within, entry, 32);
        ok = write_sectors(v, sector, 1, data);
    }
    else if(ok)
        memcpy(entry, data + within, 32);

    free(data);
    return ok;
}

/**
 * Writes @p count entries one after another, those that share a sector in one write: an exFAT set's checksum and the
 * entries it covers change together, unless the set crosses a sector.
 */
static bool entries_write(volume *v, uint32_t directory, uint64_t offset, const uint8_t *entries, uint32_t count)
{
    uint8_t *data = malloc(v->sector_size);
    bool     ok   = data != NULL;

    for(uint32_t i = 0; ok && i < count;)
    {
        uint64_t sector, next;
        uint32_t within, at, n = 1;

        ok = directory_sector(v, directory, offset + i * 32, &sector, &within) && read_sectors(v, sector, 1, data);

        while(ok && i + n < count && directory_sector(v, directory, offset + (i + n) * 32, &next, &at) &&
              next == sector)
            n++;

        if(ok)
        {
            memcpy(data + within, entries + i * 32, n * 32);
            ok = write_sectors(v, sector, 1, data);
        }

        i += n;
    }

    free(data);
    return ok;
}

/** Sets the first cluster in a FAT entry: its high half only on FAT32. */
static void put_first(const volume *v, uint8_t *entry, uint32_t first)
{
    put16(entry + 26, first);

    if(v->type == 32) put16(entry + 20, first >> 16);
}

static uint16_t set_checksum(const uint8_t *set, uint32_t bytes)
{
    uint16_t sum = 0;

    for(uint32_t i = 0; i < bytes; i++)
        if(i != 2 && i != 3) sum = (uint16_t)(((sum & 1) ? 0x8000 : 0) + (sum >> 1) + set[i]);

    return sum;
}

/** exFAT's boot region: the root's first cluster in its boot sector, and its checksum sector, rewritten. */
static bool exfat_boot_root(volume *v, uint64_t region, uint32_t first)
{
    uint32_t bytes = 12 * v->sector_size, sum = 0;
    uint8_t *boot = malloc(bytes);
    bool     ok   = boot && read_sectors(v, region, 12, boot);

    if(ok)
    {
        put32(boot + 96, first);

        for(uint32_t i = 0; i < 11 * v->sector_size; i++)
            if(i != 106 && i != 107 && i != 112) sum = ((sum & 1) ? 0x80000000u : 0) + (sum >> 1) + boot[i];

        for(uint32_t i = 0; i < v->sector_size; i += 4) put32(boot + 11 * v->sector_size + i, sum);

        // In one write, so that the sector and its checksum never disagree.
        ok = write_sectors(v, region, 12, boot);
    }

    free(boot);
    return ok;
}

/** FAT32's root cluster, in the boot sector and its backup. */
static bool fat32_boot_root(volume *v, uint32_t first)
{
    uint8_t *boot   = malloc(v->sector_size);
    bool     ok     = boot && read_sectors(v, 0, 1, boot);
    uint32_t backup = ok ? get16(boot + 50) : 0;

    if(ok)
    {
        put32(boot + 44, first);
        ok = write_sectors(v, 0, 1, boot);
    }

    if(ok && backup && backup != 0xFFFF && backup < v->fat_start)
    {
        ok = read_sectors(v, backup, 1, boot);

        if(ok && get16(boot + 510) == 0xAA55)
        {
            put32(boot + 44, first);
            ok = write_sectors(v, backup, 1, boot);
        }
    }

    free(boot);
    return ok;
}

/** Points the object's entry, or the boot sector for a root, at @p first; on exFAT, sets its NoFatChain too. */
static bool set_first(volume *v, uint32_t index, uint32_t first, bool no_chain)
{
    object *o = &v->objects[index];

    if(o->kind == OBJECT_ROOT)
    {
        // exFAT's backup region first: should the main one be cut short, the backup is whole.
        bool ok = v->type == VOLUME_EXFAT ? exfat_boot_root(v, 12, first) && exfat_boot_root(v, 0, first)
                                          : fat32_boot_root(v, first);

        if(ok) v->root_cluster = first;

        return ok;
    }

    uint8_t entry[32];

    if(v->type != VOLUME_EXFAT)
    {
        if(!entry_io(v, o->parent, o->entry, entry, false)) return false;

        put_first(v, entry, first);
        return entry_io(v, o->parent, o->entry, entry, true);
    }

    // The set: its file entry, its stream entry with the first cluster, and its names; the checksum covers them all.
    uint8_t set[32 * 19];

    if(!entry_io(v, o->parent, o->entry, set, false) || set[1] < 1 || set[1] > 18) return false;

    uint32_t entries = 1u + set[1];

    for(uint32_t i = 1; i < entries; i++)
        if(!entry_io(v, o->parent, o->entry + i * 32, set + i * 32, false)) return false;

    if(set[32] != 0xC0) return false;

    put32(set + 32 + 20, first);
    set[33] = (uint8_t)(no_chain ? set[33] | 0x02 : set[33] & ~0x02);
    put16(set + 2, set_checksum(set, entries * 32));

    return entries_write(v, o->parent, o->entry, set, 2);
}

/** A FAT subdirectory's ".." pointed at @p first: 0 for the root. */
static bool set_dot_dot(volume *v, const object *child, uint32_t first)
{
    uint8_t *data = malloc(v->sector_size);
    uint64_t at   = cluster_sector(v, child->clusters[0]);
    bool     ok   = data && read_sectors(v, at, 1, data);

    if(ok && !memcmp(data + 32, "..         ", 11))
    {
        put_first(v, data + 32, first);
        ok = write_sectors(v, at, 1, data);
    }

    free(data);
    return ok;
}

/**
 * Copies the run to the destination, a piece at a time, and reads each piece back when asked. With @p replacement,
 * writes that instead of the run's data.
 */
static move_status copy(volume *v, const object *o, uint32_t from, uint32_t count, uint32_t destination, bool verify,
                        const uint8_t *replacement)
{
    uint32_t chunk = CHUNK_BYTES / v->cluster_bytes ? CHUNK_BYTES / v->cluster_bytes : 1;
    uint8_t *data  = malloc((size_t)chunk * v->cluster_bytes);
    uint8_t *check = verify ? malloc((size_t)chunk * v->cluster_bytes) : NULL;

    if(!data || (verify && !check))
    {
        free(data);
        free(check);
        return MOVE_NO_MEMORY;
    }

    move_status status = MOVE_OK;

    for(uint32_t k = 0; status == MOVE_OK && k < count;)
    {
        uint32_t source = o->clusters[from + k], n = 1;
        size_t   bytes;

        while(k + n < count && n < chunk && o->clusters[from + k + n] == source + n) n++;

        bytes = (size_t)n * v->cluster_bytes;

        if(replacement)
            memcpy(data, replacement + (size_t)k * v->cluster_bytes, bytes);
        else if(!read_sectors(v, cluster_sector(v, source), n * v->cluster_sectors, data))
        {
            status = MOVE_READ;
            break;
        }

        // A FAT directory's "." names its own first cluster.
        if(k == 0 && from == 0 && o->kind == OBJECT_DIRECTORY && v->type != VOLUME_EXFAT &&
           !memcmp(data, ".          ", 11))
            put_first(v, data, destination);

        if(!write_sectors(v, cluster_sector(v, destination + k), n * v->cluster_sectors, data))
            status = MOVE_WRITE;
        else if(verify && (!read_sectors(v, cluster_sector(v, destination + k), n * v->cluster_sectors, check) ||
                           memcmp(data, check, bytes)))
            status = MOVE_VERIFY;

        k += n;
    }

    free(data);
    free(check);
    return status;
}

bool move_possible(const volume *v, uint32_t index)
{
    const object *o = &v->objects[index];

    return o->count && o->kind != OBJECT_SYSTEM && (o->kind != OBJECT_ROOT || v->type == 32 || v->type == VOLUME_EXFAT);
}

static move_status move(volume *v, uint32_t index, uint32_t from, uint32_t count, uint32_t destination, bool verify,
                        const uint8_t *replacement)
{
    if(index >= v->object_count || !move_possible(v, index)) return MOVE_INVALID;

    object *o     = &v->objects[index];
    bool    exfat = v->type == VOLUME_EXFAT;
    bool    whole = from == 0 && count == o->count;

    if(!count || from >= o->count || count > o->count - from || destination < 2 ||
       (uint64_t)destination - 2 + count > v->clusters)
        return MOVE_INVALID;

    for(uint32_t k = 0; k < count; k++)
        if(v->owner[destination + k] != CLUSTER_FREE) return MOVE_NOT_FREE;

    uint32_t *old = malloc(count * sizeof(uint32_t)), *fresh = malloc(count * sizeof(uint32_t));

    if(!old || !fresh)
    {
        free(old);
        free(fresh);
        return MOVE_NO_MEMORY;
    }

    memcpy(old, o->clusters + from, count * sizeof(uint32_t));

    for(uint32_t k = 0; k < count; k++) fresh[k] = destination + k;

    move_status status = copy(v, o, from, count, destination, verify, replacement);

    // Part of an exFAT file without a FAT chain: chained first, as it will be in pieces.
    if(status == MOVE_OK && exfat && o->no_chain && !whole)
    {
        for(uint32_t i = 0; i < o->count; i++)
            v->next[o->clusters[i]] = i + 1 < o->count ? o->clusters[i + 1] : CLUSTER_END;

        if(!fat_store_list(v, o->clusters, o->count) || !set_first(v, index, o->clusters[0], false))
            status = MOVE_WRITE;
        else
            o->no_chain = false;
    }

    // The new clusters, chained into what follows the run, while nothing points at them.
    bool allocated = false, linked = false;

    if(status == MOVE_OK)
    {
        uint32_t after = from + count < o->count ? o->clusters[from + count] : CLUSTER_END;

        for(uint32_t k = 0; k < count; k++)
        {
            v->next[destination + k]  = k + 1 < count ? destination + k + 1 : after;
            v->owner[destination + k] = index + 1;
        }

        allocated = true;

        if(!fat_store(v, destination, count) || (exfat && !bitmap_store(v, fresh, count, true))) status = MOVE_WRITE;
    }

    // The file relinked to them: from here on the move is done, whatever fails after.
    if(status == MOVE_OK && from == 0)
    {
        bool no_chain = exfat && whole && o->kind != OBJECT_ROOT;

        if(!set_first(v, index, destination, no_chain))
            status = MOVE_WRITE;
        else
        {
            linked      = true;
            o->no_chain = no_chain;

            // A FAT directory's subdirectories name it in their "..".
            for(uint32_t i = 0; !exfat && i < v->object_count; i++)
            {
                const object *child = &v->objects[i];

                if(child->parent == index && child->kind == OBJECT_DIRECTORY && i != index && child->count &&
                   !set_dot_dot(v, child, o->kind == OBJECT_ROOT ? 0 : destination))
                    status = MOVE_WRITE;
            }
        }
    }
    else if(status == MOVE_OK)
    {
        uint32_t previous = o->clusters[from - 1];

        v->next[previous] = destination;

        if(fat_store(v, previous, 1))
            linked = true;
        else
        {
            v->next[previous] = old[0];
            status            = MOVE_WRITE;
        }
    }

    // The old clusters freed last; a move that failed before the relink gives the new ones back instead.
    if(linked || allocated)
    {
        uint32_t *drop = linked ? old : fresh;

        if(linked)
            for(uint32_t k = 0; k < count; k++) o->clusters[from + k] = destination + k;

        for(uint32_t k = 0; k < count; k++)
        {
            v->next[drop[k]]  = 0;
            v->owner[drop[k]] = CLUSTER_FREE;
        }

        if((!fat_store_list(v, drop, count) || (exfat && !bitmap_store(v, drop, count, false))) && status == MOVE_OK)
            status = MOVE_WRITE;
    }

    o->fragments = o->count ? 1 : 0;

    for(uint32_t i = 1; i < o->count; i++)
        if(o->clusters[i] != o->clusters[i - 1] + 1) o->fragments++;

    free(old);
    free(fresh);
    return status;
}

move_status move_clusters(volume *v, uint32_t index, uint32_t from, uint32_t count, uint32_t destination, bool verify)
{ return move(v, index, from, count, destination, verify, NULL); }

move_status move_rewrite(volume *v, uint32_t index, const uint8_t *data, uint32_t destination, bool verify)
{
    if(index >= v->object_count || !v->objects[index].count) return MOVE_INVALID;

    return move(v, index, 0, v->objects[index].count, destination, verify, data);
}