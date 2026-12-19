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
 * @file bcache.h
 * @brief The kernel's disk buffer cache.
 *
 * Filesystems read and write sectors through this cache instead of calling block_read() and block_write(). Sectors
 * are cached per underlying disk, so a partition and its disk share them. Written sectors reach the disk after two
 * seconds without writes, when evicted, or when flushed, as before a restart.
 */

#ifndef DOS64_KERNEL_BLOCK_BCACHE_H
#define DOS64_KERNEL_BLOCK_BCACHE_H

#include "block/block.h"

#define BCACHE_MIN_BUFFERS 256    ///< 1 MiB: the smallest cache made at start.
#define BCACHE_MAX_BUFFERS 16384  ///< 64 MiB: the largest one made at start, or set.
#define BCACHE_SECTOR_MAX  4096

/** The cache made at start: 1/128 of the memory, from 1 to 64 MiB, so that every drive is cached as soon as it is. */
uint32_t bcache_default_buffers(void);

/** Sets up the cache with @p buffers sectors of up to BCACHE_SECTOR_MAX bytes. */
bool bcache_init(uint32_t buffers);

/** BUFFERS=: makes the cache @p buffers sectors large, writing and dropping what it holds. It only grows. */
bool bcache_grow(uint32_t buffers);

/**
 * Makes the cache @p buffers sectors large, larger or smaller, writing and dropping what it holds. False, with the
 * cache as it was, when there is not the memory for it.
 */
bool bcache_resize(uint32_t buffers);

#define BCACHE_DEFAULT_DELAY 2000  ///< Milliseconds without writes before written sectors go to the disks.

/** The write-behind delay: written sectors go to the disks after this many milliseconds without writes. */
uint32_t bcache_delay(void);
void     bcache_set_delay(uint32_t milliseconds);

/** Whether what waits to be written goes to the disks when a program ends, as MS-DOS's SMARTDRV /F did. */
bool bcache_flushes_at_exit(void);
void bcache_set_flush_at_exit(bool flush);

/** A program ended: what waits to be written goes to the disks, when the cache is set to. */
void bcache_program_ended(void);

/**
 * How the cache keeps the sectors of @p disk's disk: DOS64_CACHE_NONE, DOS64_CACHE_READ (written at once) or
 * DOS64_CACHE_WRITE (written behind). What waits to be written goes first.
 */
void bcache_set_mode(block_device *disk, uint8_t mode);

/** Writes what waits to be written, then forgets every sector, as SMARTDRV /R. */
block_status bcache_empty(void);

/** Sectors the cache holds. */
uint32_t bcache_size(void);

/** What the cache holds, for MEM /S. */
typedef struct
{
    uint64_t address;  ///< Physical address of the sectors' memory.
    uint32_t held;     ///< Buffers that hold a sector.
    uint32_t dirty;    ///< Of which written, and not on the disk yet.
    uint64_t hits;
    uint64_t misses;
    uint64_t writes;  ///< Sectors written to the disks.
} bcache_usage;

/** What the cache holds: of the disk @p disk, or of every disk when it is NULL. */
void bcache_usage_of(const block_device *disk, bcache_usage *usage);

block_status bcache_read(block_device *device, uint64_t sector, uint32_t count, void *buffer);
block_status bcache_write(block_device *device, uint64_t sector, uint32_t count, const void *buffer);

/** Writes the cached changes of @p device, or of every device when it is NULL, and flushes the disks. */
block_status bcache_flush(block_device *device);

/** Forgets the cached sectors of a device, written or not, as when its media was removed. */
void bcache_invalidate(block_device *device);

#endif  // DOS64_KERNEL_BLOCK_BCACHE_H