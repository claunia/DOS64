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
 * @file bcache.c
 * @brief The kernel's disk buffer cache.
 */

#include <cache/cache.h>

#include "block/bcache.h"
#include "core/kernel.h"
#include "core/log.h"
#include "core/work.h"
#include "dev/timer.h"
#include "mm/kheap.h"
#include "mm/pmm.h"

#define FLUSH_DELAY 2000  ///< Milliseconds without writes before written sectors go to the disks.

static cache             sectors;
static bool              ready;
static volatile uint64_t last_write;
static volatile bool     flush_queued;

static int backend_read(void *context, void *device, uint64_t sector, void *data)
{
    (void)context;

    return block_read(device, sector, 1, data);
}

static int backend_write(void *context, void *device, uint64_t sector, const void *data)
{
    (void)context;

    return block_write(device, sector, 1, data);
}

/** The disk a device belongs to, and the sector there. */
static block_device *root_of(block_device *device, uint64_t *sector)
{
    while(device->parent)
    {
        *sector += device->first_sector;
        device = device->parent;
    }

    return device;
}

static void flush_work(void *argument)
{
    (void)argument;
    flush_queued = false;
    bcache_flush(NULL);
}

static void on_tick(uint64_t ticks)
{
    if(ticks % 100 || flush_queued || !last_write || ticks - last_write < FLUSH_DELAY) return;

    last_write   = 0;
    flush_queued = work_defer(flush_work, NULL);
}

bool bcache_init(uint32_t buffers)
{
    cache_entry *entries = kzalloc(sizeof(cache_entry) * buffers);
    uint64_t     pages   = ((uint64_t)buffers * BCACHE_SECTOR_MAX + PAGE_SIZE - 1) / PAGE_SIZE;
    uint64_t     data    = pmm_alloc(pages);

    if(!entries || !data)
    {
        kfree(entries);
        klog("block", "no memory for %u disk buffers", buffers);
        return false;
    }

    cache_init(&sectors, (cache_backend){backend_read, backend_write, NULL}, entries, phys_to_virt(data), buffers,
               BCACHE_SECTOR_MAX);
    timer_on_tick(on_tick);
    ready = true;
    klog("block", "%u disk buffers of %u bytes", buffers, BCACHE_SECTOR_MAX);

    return true;
}

/** Checks a request against the device it names, before it is moved to the disk. */
static block_status check(block_device *device, uint64_t sector, uint32_t count, bool write)
{
    if(sector >= device->sectors || count > device->sectors - sector) return BLOCK_OUT_OF_RANGE;
    if(write && device->read_only) return BLOCK_WRITE_PROTECTED;

    return BLOCK_OK;
}

block_status bcache_read(block_device *device, uint64_t sector, uint32_t count, void *buffer)
{
    if(!ready) return block_read(device, sector, count, buffer);

    block_status status = check(device, sector, count, false);

    if(status != BLOCK_OK) return status;

    block_device *disk = root_of(device, &sector);
    uint8_t      *out  = buffer;

    if(disk->sector_size > BCACHE_SECTOR_MAX) return block_read(disk, sector, count, buffer);

    for(uint32_t i = 0; i < count; i++, out += disk->sector_size)
    {
        int error = cache_read(&sectors, disk, disk->generation, sector + i, disk->sector_size, out);

        if(error) return (block_status)error;
    }

    return BLOCK_OK;
}

block_status bcache_write(block_device *device, uint64_t sector, uint32_t count, const void *buffer)
{
    if(!ready) return block_write(device, sector, count, buffer);

    block_status status = check(device, sector, count, true);

    if(status != BLOCK_OK) return status;

    block_device  *disk = root_of(device, &sector);
    const uint8_t *in   = buffer;

    if(disk->sector_size > BCACHE_SECTOR_MAX) return block_write(disk, sector, count, buffer);

    for(uint32_t i = 0; i < count; i++, in += disk->sector_size)
    {
        int error = cache_write(&sectors, disk, disk->generation, sector + i, disk->sector_size, in);

        if(error) return (block_status)error;
    }

    last_write = timer_ticks() ? timer_ticks() : 1;

    return BLOCK_OK;
}

block_status bcache_flush(block_device *device)
{
    if(!ready) return device ? block_flush(device) : BLOCK_OK;

    uint64_t      ignored = 0;
    block_device *disk    = device ? root_of(device, &ignored) : NULL;
    int           error   = cache_flush(&sectors, disk);

    // Then ask the disks to empty their own write caches.
    for(uint32_t i = 0; i < block_count(); i++)
    {
        block_device *d = block_get(i);

        if(!d->parent && (!disk || d == disk) && !d->read_only && d->media_present) block_flush(d);
    }

    return (block_status)error;
}

void bcache_invalidate(block_device *device)
{
    uint64_t ignored = 0;

    if(ready) cache_invalidate(&sectors, root_of(device, &ignored));
}