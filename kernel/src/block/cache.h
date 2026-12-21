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
 * @file cache.h
 * @brief Sector cache with LRU replacement and write-back.
 *
 * The cache holds whole sectors of any devices, each tagged with its device's media generation. Reads fill it from
 * the backend; writes only mark sectors dirty, and dirty sectors reach the backend when they are evicted or flushed.
 * Sectors of an older media generation are dropped, dirty or not, so nothing meant for a removed disk is written to
 * its replacement. A dirty sector that cannot be written back stays dirty but never stops another sector's transfer:
 * making room skips it and takes the next oldest, and when no room can be made the transfer goes to the backend
 * around the cache, so a failure is always its own device's.
 */

#ifndef DOS64_CACHE_CACHE_H
#define DOS64_CACHE_CACHE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define CACHE_HASH_BUCKETS 4096  ///< Short chains for the largest cache the kernel makes, 16384 sectors.
#define CACHE_RUN_SECTORS  64    ///< The most sectors that follow each other a flush writes at once.

    /** Where sectors come from and go to. Both return 0 on success and an error code otherwise. */
    typedef struct
    {
        int (*read)(void *context, void *device, uint64_t sector, void *data);
        int (*write)(void *context, void *device, uint64_t sector, const void *data);
        void *context;
        /**
         * Optional: writes @p count sectors that follow each other, CACHE_RUN_SECTORS at most, each from its own
         * buffer, in one transfer. Without it a flush writes sector by sector.
         */
        int (*write_run)(void *context, void *device, uint64_t sector, uint32_t count, const uint8_t *const *data);
        /**
         * Optional: the media generation @p device is at now. A dirty sector of an older one, whose disk was changed
         * or taken out, is dropped and counted lost instead of written back.
         */
        uint32_t (*generation)(void *context, void *device);
    } cache_backend;

    typedef struct cache_entry cache_entry;

    struct cache_entry
    {
        void        *device;  ///< NULL when the entry is free.
        uint32_t     generation;
        uint64_t     sector;
        bool         dirty;
        uint8_t     *data;
        cache_entry *newer;  ///< LRU list: towards the most recently used.
        cache_entry *older;
        cache_entry *next_in_bucket;
    };

    typedef struct
    {
        cache_backend backend;
        cache_entry  *entries;
        uint32_t      count;
        uint32_t      sector_size;  ///< Largest sector the entries can hold.
        cache_entry  *newest;
        cache_entry  *oldest;
        cache_entry  *buckets[CACHE_HASH_BUCKETS];
        uint64_t      hits;
        uint64_t      misses;
        uint64_t      writes;  ///< Sectors written to the backend.
        uint64_t      lost;    ///< Dirty sectors dropped because their media changed.
        uint32_t      dirty;   ///< Dirty sectors held.
    } cache;

    /**
     * Sets up a cache of @p count entries in @p entries, with their data in @p data (@p count * @p sector_size bytes).
     */
    void cache_init(cache *c, cache_backend backend, cache_entry *entries, uint8_t *data, uint32_t count,
                    uint32_t sector_size);

    /**
     * Reads one sector of @p size bytes, the device's sector size, through the cache: from the backend straight into
     * @p out when no room can be made.
     */
    int cache_read(cache *c, void *device, uint32_t generation, uint64_t sector, uint32_t size, void *out);

    /**
     * Writes one sector of @p size bytes, the device's sector size, into the cache; it reaches the backend later. When
     * no room can be made it goes to the backend now.
     */
    int cache_write(cache *c, void *device, uint32_t generation, uint64_t sector, uint32_t size, const void *in);

    /**
     * Copies a sector into @p out when the cache holds it, without reading the backend or changing the LRU order:
     * for a transfer that went around the cache, whose cached sectors are newer than the disk's. False when it does
     * not.
     */
    bool cache_peek(cache *c, void *device, uint32_t generation, uint64_t sector, uint32_t size, void *out);

    /** Copies a sector into @p out when the cache holds it, as a read that found it does. False when it does not. */
    bool cache_get(cache *c, void *device, uint32_t generation, uint64_t sector, uint32_t size, void *out);

    /**
     * Keeps a sector that was read from the backend around the cache, in a transfer of several, unless the cache
     * holds it already: its copy is the newer one. Making room may write a dirty sector to the backend, so the
     * caller takes what the cache holds of the transfer (cache_peek) before it fills.
     */
    int cache_fill(cache *c, void *device, uint32_t generation, uint64_t sector, uint32_t size, const void *in);

    /**
     * After @p in was written to the backend around the cache: the cached copy of the sector, if any, takes it and
     * is no longer dirty.
     */
    void cache_written(cache *c, void *device, uint32_t generation, uint64_t sector, uint32_t size, const void *in);

    /**
     * Writes the dirty sectors of @p device, or of every device when it is NULL, to the backend: those that follow
     * each other on a device together, when the backend can.
     */
    int cache_flush(cache *c, void *device);

    /** Forgets every sector of @p device, dirty or not, without writing them. */
    void cache_invalidate(cache *c, void *device);

    /** Number of dirty sectors held. */
    uint32_t cache_dirty_count(const cache *c);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_CACHE_CACHE_H