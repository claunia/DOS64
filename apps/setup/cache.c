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
 * @brief SETUP's write cache: the sectors lib/fs writes, kept in a hash table and written in sorted runs.
 */

#include <stdlib.h>
#include <string.h>

#include "cache.h"

/// Writes this long or longer go to the device at once.
#define LONG_WRITE (256u * 1024u)

/// The most one write to the device carries: what one sector IOCTL takes.
#define RUN_BYTES (1024u * 1024u)

#define EMPTY UINT32_MAX

struct write_cache
{
    cache_read_fn  read;
    cache_write_fn write;
    void          *context;
    uint32_t       sector_size;
    uint32_t       slots, used;  ///< Sectors it holds at most, and holds.
    uint32_t       mask;         ///< Of the table, twice as large as slots, a power of two.
    uint32_t      *table;        ///< Slot of each hashed sector, or EMPTY.
    uint64_t      *sectors;      ///< The sector in each slot.
    uint8_t       *data;         ///< The slots' contents.
    uint32_t      *order;        ///< For flushing: the slots by sector.
    uint8_t       *run;          ///< For flushing: a run's sectors together.
};

static uint32_t hash(const write_cache *c, uint64_t sector)
{ return (uint32_t)((sector * 0x9E3779B97F4A7C15ull) >> 32) & c->mask; }

/** The slot holding @p sector, or EMPTY. */
static uint32_t find(const write_cache *c, uint64_t sector)
{
    for(uint32_t at = hash(c, sector);; at = (at + 1) & c->mask)
    {
        uint32_t slot = c->table[at];

        if(slot == EMPTY || c->sectors[slot] == sector) return slot;
    }
}

write_cache *cache_open(cache_read_fn read, cache_write_fn write, void *context, uint32_t sector_size, size_t bytes)
{
    write_cache *c = calloc(1, sizeof(*c));

    if(!c) return NULL;

    c->read        = read;
    c->write       = write;
    c->context     = context;
    c->sector_size = sector_size;
    c->slots       = (uint32_t)(bytes / sector_size);

    if(c->slots < 2) c->slots = 2;

    uint32_t size = 1;

    while(size < c->slots * 2) size *= 2;

    c->mask    = size - 1;
    c->table   = malloc(size * sizeof(uint32_t));
    c->sectors = malloc(c->slots * sizeof(uint64_t));
    c->order   = malloc(c->slots * sizeof(uint32_t));
    c->data    = malloc((size_t)c->slots * sector_size);
    c->run     = malloc(RUN_BYTES > sector_size ? RUN_BYTES : sector_size);

    if(!c->table || !c->sectors || !c->order || !c->data || !c->run)
    {
        cache_close(c);
        return NULL;
    }

    memset(c->table, 0xFF, size * sizeof(uint32_t));
    return c;
}

void cache_close(write_cache *c)
{
    if(!c) return;

    free(c->table);
    free(c->sectors);
    free(c->order);
    free(c->data);
    free(c->run);
    free(c);
}

static write_cache *sorting;

static int by_sector(const void *a, const void *b)
{
    uint64_t x = sorting->sectors[*(const uint32_t *)a], y = sorting->sectors[*(const uint32_t *)b];

    return x < y ? -1 : x > y;
}

bool cache_flush(write_cache *c)
{
    if(!c->used) return true;

    for(uint32_t i = 0; i < c->used; i++) c->order[i] = i;

    sorting = c;
    qsort(c->order, c->used, sizeof(uint32_t), by_sector);

    // Runs of consecutive sectors, each written at once.
    uint32_t most = (RUN_BYTES > c->sector_size ? RUN_BYTES : c->sector_size) / c->sector_size;
    bool     ok   = true;

    for(uint32_t i = 0; i < c->used && ok;)
    {
        uint64_t first = c->sectors[c->order[i]];
        uint32_t count = 0;

        while(i < c->used && count < most && c->sectors[c->order[i]] == first + count)
        {
            memcpy(c->run + (size_t)count * c->sector_size, c->data + (size_t)c->order[i] * c->sector_size,
                   c->sector_size);
            count++;
            i++;
        }

        ok = c->write(c->context, first, count, c->run);
    }

    // Written or not, the cache starts again empty: a sector that failed fails again, and the caller hears of it.
    c->used = 0;
    memset(c->table, 0xFF, ((size_t)c->mask + 1) * sizeof(uint32_t));
    return ok;
}

bool cache_read(void *cache, uint64_t sector, uint32_t count, void *buffer)
{
    write_cache *c = cache;

    if(!c->read(c->context, sector, count, buffer)) return false;

    // What the cache holds is newer than what the device has.
    for(uint32_t i = 0; i < count && c->used; i++)
    {
        uint32_t slot = find(c, sector + i);

        if(slot != EMPTY)
            memcpy((uint8_t *)buffer + (size_t)i * c->sector_size, c->data + (size_t)slot * c->sector_size,
                   c->sector_size);
    }

    return true;
}

bool cache_write(void *cache, uint64_t sector, uint32_t count, const void *buffer)
{
    write_cache   *c  = cache;
    const uint8_t *in = buffer;

    // A long write goes straight to the device; the sectors the cache holds of it take its data, to stay current.
    if((uint64_t)count * c->sector_size >= LONG_WRITE)
    {
        for(uint32_t i = 0; i < count && c->used; i++)
        {
            uint32_t slot = find(c, sector + i);

            if(slot != EMPTY)
                memcpy(c->data + (size_t)slot * c->sector_size, in + (size_t)i * c->sector_size, c->sector_size);
        }

        return c->write(c->context, sector, count, buffer);
    }

    for(uint32_t i = 0; i < count; i++)
    {
        uint32_t slot = find(c, sector + i);

        if(slot == EMPTY)
        {
            if(c->used == c->slots && !cache_flush(c)) return false;

            slot             = c->used++;
            c->sectors[slot] = sector + i;

            uint32_t at = hash(c, sector + i);

            while(c->table[at] != EMPTY) at = (at + 1) & c->mask;

            c->table[at] = slot;
        }

        memcpy(c->data + (size_t)slot * c->sector_size, in + (size_t)i * c->sector_size, c->sector_size);
    }

    return true;
}