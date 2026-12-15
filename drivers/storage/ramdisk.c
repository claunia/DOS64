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
 * @file ramdisk.c
 * @brief RAM disks: block devices in memory, like RAMDRIVE.SYS.
 *
 * Each RAM disk is one run of physical pages, used through the direct map.
 */

#include <base/format.h>
#include <base/string.h>

#include "core/kernel.h"
#include "mm/kheap.h"
#include "mm/pmm.h"
#include "ramdisk.h"

#define SECTOR_SIZE 512

typedef struct
{
    block_device device;
    uint8_t     *memory;
    uint64_t     pages;
} ramdisk;

static uint32_t next_number;

static block_status submit(block_device *device, const block_request *request)
{
    ramdisk *disk   = device->driver;
    uint8_t *at     = disk->memory + request->sector * SECTOR_SIZE;
    uint64_t length = (uint64_t)request->count * SECTOR_SIZE;

    switch(request->operation)
    {
        case BLOCK_READ:
            base_memcpy(request->buffer, at, length);
            return BLOCK_OK;
        case BLOCK_WRITE:
            base_memcpy(at, request->buffer, length);
            return BLOCK_OK;
        case BLOCK_FLUSH:
            return BLOCK_OK;
    }

    return BLOCK_UNSUPPORTED;
}

static const block_operations operations = {.submit = submit};

block_device *ramdisk_create(uint64_t bytes)
{
    uint64_t sectors = (bytes + SECTOR_SIZE - 1) / SECTOR_SIZE;
    uint64_t pages   = (sectors * SECTOR_SIZE + PAGE_SIZE - 1) / PAGE_SIZE;
    ramdisk *disk    = kzalloc(sizeof(*disk));

    if(!disk || !sectors) return NULL;

    uint64_t physical = pmm_alloc(pages);

    if(!physical)
    {
        kfree(disk);
        return NULL;
    }

    disk->memory = phys_to_virt(physical);
    disk->pages  = pages;
    base_memset(disk->memory, 0, pages * PAGE_SIZE);

    block_device *d = &disk->device;

    base_snprintf(d->name, sizeof(d->name), "ram%u", next_number++);
    d->kind          = BLOCK_RAM;
    d->sector_size   = SECTOR_SIZE;
    d->sectors       = sectors;
    d->media_present = true;
    d->operations    = &operations;
    d->driver        = disk;

    if(!block_register(d))
    {
        pmm_free(physical, pages);
        kfree(disk);
        return NULL;
    }

    return d;
}