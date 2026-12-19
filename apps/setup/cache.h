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
 * @brief SETUP's write cache: the sectors lib/fs writes, kept and written to the disk in long runs.
 *
 * lib/fs writes a FAT file a cluster at a time and its FAT a sector at a time, each copy apart; on DOS64 each write
 * is a system call that the kernel writes through at once. The cache keeps what is written, the FAT's sectors written
 * again and again included, and writes it when full or flushed, sorted, in runs of 1 MiB at most.
 */

#ifndef DOS64_SETUP_CACHE_H
#define DOS64_SETUP_CACHE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef bool (*cache_read_fn)(void *context, uint64_t sector, uint32_t count, void *buffer);
    typedef bool (*cache_write_fn)(void *context, uint64_t sector, uint32_t count, const void *buffer);

    typedef struct write_cache write_cache;

    /** A cache of @p bytes over the device that @p read and @p write reach; NULL without memory. */
    write_cache *cache_open(cache_read_fn read, cache_write_fn write, void *context, uint32_t sector_size,
                            size_t bytes);

    /** Reads sectors, with what the cache holds of them. */
    bool cache_read(void *cache, uint64_t sector, uint32_t count, void *buffer);

    /** Writes sectors to the cache; long writes go to the device at once. False when writing what it held failed. */
    bool cache_write(void *cache, uint64_t sector, uint32_t count, const void *buffer);

    /** Writes what the cache holds to the device. */
    bool cache_flush(write_cache *cache);

    /** Frees the cache, without writing what it holds. */
    void cache_close(write_cache *cache);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SETUP_CACHE_H