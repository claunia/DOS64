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

#include <dos64/syscalls.h>

#include <base/string.h>

#include "block/cache.h"

#include "block/bcache.h"
#include "core/kernel.h"
#include "core/log.h"
#include "core/work.h"
#include "dev/timer.h"
#include "mm/kheap.h"
#include "mm/pmm.h"

#define MEDIA_CHECK_DELAY 1000  ///< Removable media are checked again when unused for this long, as DOS does.

/**
 * Transfers of this many sectors or more go to the device in one command, around the cache, as the sector IOCTLs'
 * do: a file's clusters, read or written a cluster at a time, would otherwise go a sector at a time (D204).
 */
#define DIRECT_SECTORS 16

static cache             sectors;
static bool              ready;
static uint32_t          buffer_count;
static cache_entry      *buffer_entries;
static uint64_t          buffer_data;  ///< Physical address of the sectors' memory.
static uint8_t          *run_buffer;   ///< CACHE_RUN_SECTORS sectors in a row, for a flush's writes.
static volatile uint64_t last_write;
static volatile bool     flush_queued;
static volatile uint32_t write_delay   = BCACHE_DEFAULT_DELAY;  ///< Milliseconds without writes before a flush.
static bool              flush_at_exit = true;

static int backend_read(void *context, void *device, uint64_t sector, void *data)
{
    (void)context;

    return block_read(device, sector, 1, data);
}

/**
 * A write to a removable disk failed: the disk is looked at now, so that one changed or taken out moves its generation
 * on and the cache drops what it kept for it instead of keeping it to write forever.
 */
static block_status write_failed(block_device *disk, block_status status)
{
    if(status != BLOCK_OK && disk->removable)
    {
        block_check_media(disk);
        disk->media_checked = timer_ticks();
    }

    return status;
}

static int backend_write(void *context, void *device, uint64_t sector, const void *data)
{
    (void)context;

    return write_failed(device, block_write(device, sector, 1, data));
}

static uint32_t backend_generation(void *context, void *device)
{
    (void)context;

    return ((block_device *)device)->generation;
}

/** The disk a device belongs to, and the sector there. */
/** The cache's sectors that follow each other, put in a row and written to the disk in one command. */
static int backend_write_run(void *context, void *device, uint64_t sector, uint32_t count, const uint8_t *const *data)
{
    (void)context;

    block_device *disk = device;

    if(!run_buffer)
    {
        // Without memory for the row, sector by sector as before.
        for(uint32_t i = 0; i < count; i++)
        {
            block_status status = block_write(disk, sector + i, 1, data[i]);

            if(status != BLOCK_OK) return write_failed(disk, status);
        }

        return BLOCK_OK;
    }

    for(uint32_t i = 0; i < count; i++)
        base_memcpy(run_buffer + (size_t)i * disk->sector_size, data[i], disk->sector_size);

    return write_failed(disk, block_write(disk, sector, count, run_buffer));
}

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
    if(ticks % 100 || flush_queued || !last_write || ticks - last_write < write_delay) return;

    last_write   = 0;
    flush_queued = work_defer(flush_work, NULL);
}

uint32_t bcache_size(void) { return buffer_count; }

uint32_t bcache_default_buffers(void)
{
    uint64_t buffers = pmm_total_pages() * PAGE_SIZE / 128 / BCACHE_SECTOR_MAX;

    return buffers < BCACHE_MIN_BUFFERS   ? BCACHE_MIN_BUFFERS
           : buffers > BCACHE_MAX_BUFFERS ? BCACHE_MAX_BUFFERS
                                          : (uint32_t)buffers;
}

void bcache_usage_of(const block_device *disk, bcache_usage *usage)
{
    *usage = (bcache_usage){.address = buffer_data};

    if(!ready) return;

    usage->hits   = sectors.hits;
    usage->misses = sectors.misses;
    usage->writes = sectors.writes;

    for(uint32_t i = 0; i < buffer_count; i++)
    {
        const cache_entry *e = &buffer_entries[i];

        if(!e->device || (disk && e->device != disk)) continue;

        usage->held++;

        if(e->dirty) usage->dirty++;
    }
}

bool bcache_grow(uint32_t buffers) { return buffers <= buffer_count || bcache_resize(buffers); }

bool bcache_resize(uint32_t buffers)
{
    if(buffers == buffer_count) return true;

    // What is cached is written, then dropped with the old buffers.
    bcache_flush(NULL);

    cache_entry *old_entries = buffer_entries;
    uint64_t     old_data    = buffer_data;
    uint64_t     old_pages   = ((uint64_t)buffer_count * BCACHE_SECTOR_MAX + PAGE_SIZE - 1) / PAGE_SIZE;

    if(!bcache_init(buffers)) return false;

    kfree(old_entries);
    pmm_free(old_data, old_pages);

    return true;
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

    if(!run_buffer) run_buffer = kmalloc((size_t)CACHE_RUN_SECTORS * BCACHE_SECTOR_MAX);

    cache_init(&sectors, (cache_backend){backend_read, backend_write, NULL, backend_write_run, backend_generation},
               entries, phys_to_virt(data), buffers, BCACHE_SECTOR_MAX);

    if(!ready) timer_on_tick(on_tick);

    ready          = true;
    buffer_count   = buffers;
    buffer_entries = entries;
    buffer_data    = data;
    klog("block", "%u disk buffers of %u bytes", buffers, BCACHE_SECTOR_MAX);

    return true;
}

/**
 * Makes sure cached sectors of removable media are still current: after a while without a check, the media is
 * checked, which moves its generation on if it was changed, so the cache drops what belonged to the old one.
 */
static block_status current_media(block_device *disk)
{
    if(!disk->removable) return BLOCK_OK;

    uint64_t now = timer_ticks();

    if(disk->media_checked && now - disk->media_checked < MEDIA_CHECK_DELAY)
        return disk->media_present ? BLOCK_OK : BLOCK_NO_MEDIA;

    block_status status = block_check_media(disk);
    disk->media_checked = now;

    return status == BLOCK_MEDIA_CHANGED ? BLOCK_OK : status;
}

/** Checks a request against the device it names, before it is moved to the disk. */
static block_status check(block_device *device, uint64_t sector, uint32_t count, bool write)
{
    if(sector >= device->sectors || count > device->sectors - sector) return BLOCK_OUT_OF_RANGE;
    if(write && device->read_only) return BLOCK_WRITE_PROTECTED;

    return BLOCK_OK;
}

uint32_t bcache_delay(void) { return write_delay; }

void bcache_set_delay(uint32_t milliseconds) { write_delay = milliseconds; }

bool bcache_flushes_at_exit(void) { return flush_at_exit; }

void bcache_set_flush_at_exit(bool flush) { flush_at_exit = flush; }

void bcache_program_ended(void)
{
    if(ready && flush_at_exit && cache_dirty_count(&sectors)) bcache_flush(NULL);
}

void bcache_set_mode(block_device *disk, uint8_t mode)
{
    uint64_t ignored = 0;

    disk = root_of(disk, &ignored);

    // What it waits to write goes first; with no caching, nothing of it is kept.
    if(mode != DOS64_CACHE_WRITE && ready) cache_flush(&sectors, disk);

    if(mode == DOS64_CACHE_NONE && ready) cache_invalidate(&sectors, disk);

    disk->cache_mode = mode;
}

block_status bcache_empty(void)
{
    block_status status = bcache_flush(NULL);

    for(uint32_t i = 0; ready && i < block_count(); i++)
    {
        block_device *d = block_get(i);

        if(!d->parent) cache_invalidate(&sectors, d);
    }

    return status;
}

block_status bcache_read(block_device *device, uint64_t sector, uint32_t count, void *buffer)
{
    if(!ready) return block_read(device, sector, count, buffer);

    // The media first: a changed disc can have another size.
    uint64_t      first  = sector;
    block_device *disk   = root_of(device, &sector);
    uint8_t      *out    = buffer;
    block_status  status = current_media(disk);

    if(status != BLOCK_OK || (status = check(device, first, count, false)) != BLOCK_OK) return status;

    if(disk->sector_size > BCACHE_SECTOR_MAX || disk->cache_mode == DOS64_CACHE_NONE)
        return block_read(disk, sector, count, buffer);

    // Long reads from the device, with what the cache holds of them over them, as it is newer.
    if(count >= DIRECT_SECTORS)
    {
        if((status = block_read(disk, sector, count, buffer)) != BLOCK_OK) return status;

        // Only sectors that wait to be written differ from the disk's.
        for(uint32_t i = 0; cache_dirty_count(&sectors) && i < count; i++, out += disk->sector_size)
            cache_peek(&sectors, disk, disk->generation, sector + i, disk->sector_size, out);

        return BLOCK_OK;
    }

    // Short reads from the cache, as far as it holds them.
    uint32_t held = 0;

    while(held < count && cache_get(&sectors, disk, disk->generation, sector + held, disk->sector_size, out))
    {
        held++;
        out += disk->sector_size;
    }

    if(held == count) return BLOCK_OK;

    // The rest from the device in one command, not a sector at a time: what the cache holds of it goes over it, and
    // the cache keeps the others. The cache's own are taken first, as keeping a sector may write another of them.
    uint8_t *rest = out;

    sector += held;
    count -= held;

    if((status = block_read(disk, sector, count, rest)) != BLOCK_OK) return status;

    for(uint32_t i = 0; i < count; i++)
        cache_peek(&sectors, disk, disk->generation, sector + i, disk->sector_size,
                   rest + (size_t)i * disk->sector_size);

    // A sector that cannot be kept, as when the one it would replace cannot be written, is still read.
    for(uint32_t i = 0; i < count; i++)
        if(cache_fill(&sectors, disk, disk->generation, sector + i, disk->sector_size,
                      rest + (size_t)i * disk->sector_size))
            break;

    return BLOCK_OK;
}

block_status bcache_write(block_device *device, uint64_t sector, uint32_t count, const void *buffer)
{
    if(!ready) return block_write(device, sector, count, buffer);

    uint64_t       first  = sector;
    block_device  *disk   = root_of(device, &sector);
    const uint8_t *in     = buffer;
    block_status   status = current_media(disk);

    if(status != BLOCK_OK || (status = check(device, first, count, true)) != BLOCK_OK) return status;

    if(disk->sector_size > BCACHE_SECTOR_MAX || disk->cache_mode == DOS64_CACHE_NONE)
        return block_write(disk, sector, count, buffer);

    // Long writes, and every write with read caching only, go to the device first; the cached copies of their
    // sectors take the new data only when it got there, so a sector that cannot be written never waits in the cache.
    if(count >= DIRECT_SECTORS || disk->cache_mode == DOS64_CACHE_READ)
    {
        if((status = block_write(disk, sector, count, buffer)) != BLOCK_OK) return status;

        for(uint32_t i = 0; i < count; i++, in += disk->sector_size)
        {
            cache_written(&sectors, disk, disk->generation, sector + i, disk->sector_size, in);

            // Read caching keeps what was written, as a read would have.
            if(disk->cache_mode == DOS64_CACHE_READ && count < DIRECT_SECTORS)
                cache_fill(&sectors, disk, disk->generation, sector + i, disk->sector_size, in);
        }

        return BLOCK_OK;
    }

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