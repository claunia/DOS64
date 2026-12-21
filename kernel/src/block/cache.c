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
 * @file cache.c
 * @brief Sector cache with LRU replacement and write-back.
 */

#include <base/string.h>

#include "block/cache.h"

static uint32_t bucket_of(const void *device, uint64_t sector)
{
    uint64_t h = (uint64_t)(uintptr_t)device * 0x9E3779B97F4A7C15ULL ^ sector * 0xC2B2AE3D27D4EB4FULL;

    // The high half: a multiplication mixes the low bits into the high ones, not the other way round.
    return (uint32_t)(h >> 32) % CACHE_HASH_BUCKETS;
}

static void unlink_lru(cache *c, cache_entry *e)
{
    if(e->newer)
        e->newer->older = e->older;
    else
        c->newest = e->older;

    if(e->older)
        e->older->newer = e->newer;
    else
        c->oldest = e->newer;

    e->newer = e->older = NULL;
}

static void make_newest(cache *c, cache_entry *e)
{
    if(c->newest == e) return;

    unlink_lru(c, e);
    e->older = c->newest;
    e->newer = NULL;

    if(c->newest) c->newest->newer = e;

    c->newest = e;

    if(!c->oldest) c->oldest = e;
}

static void unhash(cache *c, cache_entry *e)
{
    cache_entry **link = &c->buckets[bucket_of(e->device, e->sector)];

    while(*link && *link != e) link = &(*link)->next_in_bucket;

    if(*link) *link = e->next_in_bucket;

    e->next_in_bucket = NULL;
}

static void hash(cache *c, cache_entry *e)
{
    uint32_t b        = bucket_of(e->device, e->sector);
    e->next_in_bucket = c->buckets[b];
    c->buckets[b]     = e;
}

/** Empties an entry, dropping its data. */
static void set_dirty(cache *c, cache_entry *e, bool dirty)
{
    if(e->dirty != dirty) c->dirty += dirty ? 1 : -1;

    e->dirty = dirty;
}

static void forget(cache *c, cache_entry *e)
{
    if(!e->device) return;

    if(e->dirty) c->lost++;

    set_dirty(c, e, false);
    unhash(c, e);
    e->device = NULL;
}

void cache_init(cache *c, cache_backend backend, cache_entry *entries, uint8_t *data, uint32_t count,
                uint32_t sector_size)
{
    base_memset(c, 0, sizeof(*c));
    c->backend     = backend;
    c->entries     = entries;
    c->count       = count;
    c->sector_size = sector_size;

    // All entries start free, in one LRU list.
    for(uint32_t i = 0; i < count; i++)
    {
        cache_entry *e = &entries[i];

        base_memset(e, 0, sizeof(*e));
        e->data  = data + (size_t)i * sector_size;
        e->older = c->newest;

        if(c->newest) c->newest->newer = e;

        c->newest = e;

        if(!c->oldest) c->oldest = e;
    }
}

/** Finds a sector, dropping it if it belongs to an older media generation. */
static cache_entry *lookup(cache *c, void *device, uint32_t generation, uint64_t sector)
{
    for(cache_entry *e = c->buckets[bucket_of(device, sector)]; e; e = e->next_in_bucket)
    {
        if(e->device != device || e->sector != sector) continue;

        if(e->generation == generation) return e;

        forget(c, e);
        return NULL;
    }

    return NULL;
}

/** Whether an entry's media generation is one its device has left: its disk was changed or taken out. */
static bool stale(const cache *c, const cache_entry *e)
{ return c->backend.generation && c->backend.generation(c->backend.context, e->device) != e->generation; }

/**
 * Writes a dirty entry to the backend. One of a disk that was changed or taken out, before or as it failed, is
 * dropped instead, and counted lost: there is nowhere left to write it.
 */
static int write_back(cache *c, cache_entry *e)
{
    if(stale(c, e))
    {
        forget(c, e);
        return 0;
    }

    int error = c->backend.write(c->backend.context, e->device, e->sector, e->data);

    if(!error)
    {
        c->writes++;
        set_dirty(c, e, false);
    }
    else if(stale(c, e))
    {
        forget(c, e);
        return 0;
    }

    return error;
}

/**
 * Takes the least recently used entry, writing it back first if dirty. A dirty entry that cannot be written stays
 * dirty, made the newest so it is not tried again at once, and the next oldest is taken: one device's failing sector
 * never stops another device's transfer. Returns NULL, with the first error, when no entry can be freed.
 */
static cache_entry *take_oldest(cache *c, int *error)
{
    *error = 0;

    for(uint32_t tried = 0; tried < c->count && c->oldest; tried++)
    {
        cache_entry *e = c->oldest;

        if(e->device && e->dirty)
        {
            int failed = write_back(c, e);

            if(failed)
            {
                if(!*error) *error = failed;

                make_newest(c, e);
                continue;
            }
        }

        forget(c, e);
        *error = 0;

        return e;
    }

    return NULL;
}

int cache_read(cache *c, void *device, uint32_t generation, uint64_t sector, uint32_t size, void *out)
{
    if(size > c->sector_size || !c->count) return -1;

    cache_entry *e = lookup(c, device, generation, sector);

    if(e)
    {
        c->hits++;
        make_newest(c, e);
        base_memcpy(out, e->data, size);
        return 0;
    }

    c->misses++;

    int error = 0;

    e = take_oldest(c, &error);

    // Without room, straight from the backend: what kept the cache full is not this read's failure.
    if(!e) return c->backend.read(c->backend.context, device, sector, out);

    // A failed read leaves the free entry where it is, the oldest, to be used first next time.
    error = c->backend.read(c->backend.context, device, sector, e->data);

    if(error) return error;

    e->device     = device;
    e->generation = generation;
    e->sector     = sector;
    hash(c, e);
    make_newest(c, e);
    base_memcpy(out, e->data, size);

    return 0;
}

int cache_write(cache *c, void *device, uint32_t generation, uint64_t sector, uint32_t size, const void *in)
{
    if(size > c->sector_size || !c->count) return -1;

    cache_entry *e = lookup(c, device, generation, sector);

    if(!e)
    {
        int error = 0;

        e = take_oldest(c, &error);

        // Without room, straight to the backend: what kept the cache full is not this write's failure.
        if(!e)
        {
            error = c->backend.write(c->backend.context, device, sector, in);

            if(!error) c->writes++;

            return error;
        }

        e->device     = device;
        e->generation = generation;
        e->sector     = sector;
        hash(c, e);
    }

    base_memcpy(e->data, in, size);
    set_dirty(c, e, true);
    make_newest(c, e);

    return 0;
}

bool cache_peek(cache *c, void *device, uint32_t generation, uint64_t sector, uint32_t size, void *out)
{
    cache_entry *e = size <= c->sector_size ? lookup(c, device, generation, sector) : NULL;

    if(!e) return false;

    base_memcpy(out, e->data, size);
    return true;
}

bool cache_get(cache *c, void *device, uint32_t generation, uint64_t sector, uint32_t size, void *out)
{
    cache_entry *e = size <= c->sector_size ? lookup(c, device, generation, sector) : NULL;

    if(!e) return false;

    c->hits++;
    make_newest(c, e);
    base_memcpy(out, e->data, size);
    return true;
}

int cache_fill(cache *c, void *device, uint32_t generation, uint64_t sector, uint32_t size, const void *in)
{
    if(size > c->sector_size || !c->count) return -1;

    if(lookup(c, device, generation, sector)) return 0;

    c->misses++;

    int          error = 0;
    cache_entry *e     = take_oldest(c, &error);

    if(!e) return error ? error : -1;

    e->device     = device;
    e->generation = generation;
    e->sector     = sector;
    hash(c, e);
    make_newest(c, e);
    base_memcpy(e->data, in, size);

    return 0;
}

void cache_written(cache *c, void *device, uint32_t generation, uint64_t sector, uint32_t size, const void *in)
{
    cache_entry *e = size <= c->sector_size ? lookup(c, device, generation, sector) : NULL;

    if(!e) return;

    base_memcpy(e->data, in, size);
    set_dirty(c, e, false);
}

/** The entry of a sector, without forgetting one of another media generation as lookup() does. */
static cache_entry *find(cache *c, void *device, uint32_t generation, uint64_t sector)
{
    for(cache_entry *e = c->buckets[bucket_of(device, sector)]; e; e = e->next_in_bucket)
        if(e->device == device && e->sector == sector) return e->generation == generation ? e : NULL;

    return NULL;
}

/** Writes the dirty sectors that follow each other from @p first on, CACHE_RUN_SECTORS in a transfer. */
static int flush_run(cache *c, cache_entry *first)
{
    void    *device     = first->device;
    uint32_t generation = first->generation;
    uint64_t sector     = first->sector;

    for(cache_entry *e = first; e && e->dirty;)
    {
        cache_entry   *run[CACHE_RUN_SECTORS];
        const uint8_t *data[CACHE_RUN_SECTORS];
        uint32_t       count = 0;

        for(; e && e->dirty && count < CACHE_RUN_SECTORS; e = find(c, device, generation, sector + count))
        {
            run[count]  = e;
            data[count] = e->data;
            count++;
        }

        int error = count == 1 ? c->backend.write(c->backend.context, device, sector, data[0])
                               : c->backend.write_run(c->backend.context, device, sector, count, data);

        if(error) return error;

        for(uint32_t i = 0; i < count; i++) set_dirty(c, run[i], false);

        c->writes += count;
        sector += count;
    }

    return 0;
}

int cache_flush(cache *c, void *device)
{
    int first_error = 0;

    for(uint32_t i = 0; i < c->count; i++)
    {
        cache_entry *e = &c->entries[i];

        if(!e->device || !e->dirty || (device && e->device != device)) continue;

        int error = 0;

        // What was meant for a disk that was changed or taken out is dropped.
        if(stale(c, e))
            forget(c, e);
        else if(c->backend.write_run)
        {
            // A sector whose neighbour before it waits too is written with it, from the first of their run.
            cache_entry *before = e->sector ? find(c, e->device, e->generation, e->sector - 1) : NULL;

            if(before && before->dirty) continue;

            error = flush_run(c, e);

            // A run of a disk that went as it was written is dropped too; its other sectors with the next flush.
            if(error && stale(c, e))
            {
                forget(c, e);
                error = 0;
            }
        }
        else
            error = write_back(c, e);

        if(error && !first_error) first_error = error;
    }

    return first_error;
}

void cache_invalidate(cache *c, void *device)
{
    for(uint32_t i = 0; i < c->count; i++)
        if(c->entries[i].device == device) forget(c, &c->entries[i]);
}

uint32_t cache_dirty_count(const cache *c) { return c->dirty; }