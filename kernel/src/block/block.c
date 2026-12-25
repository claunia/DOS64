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
 * @file block.c
 * @brief Block devices: disks, CD-ROMs, RAM disks and partitions.
 */

#include <dos64/syscalls.h>

#include <base/format.h>
#include <base/string.h>

#include "block/block.h"
#include "core/log.h"
#include "core/work.h"
#include "dev/timer.h"
#include "mm/kheap.h"

static block_device *devices[BLOCK_MAX_DEVICES];
static uint32_t      device_count;

const char *block_status_text(block_status status)
{
    switch(status)
    {
        case BLOCK_OK:
            return "success";
        case BLOCK_ERROR:
            return "device error";
        case BLOCK_NO_MEDIA:
            return "no media";
        case BLOCK_MEDIA_CHANGED:
            return "media changed";
        case BLOCK_WRITE_PROTECTED:
            return "write protected";
        case BLOCK_OUT_OF_RANGE:
            return "sector out of range";
        case BLOCK_TIMEOUT:
            return "timeout";
        case BLOCK_UNSUPPORTED:
            return "not supported";
    }

    return "unknown error";
}

uint16_t block_status_error(block_status status)
{
    switch(status)
    {
        case BLOCK_OK:
            return 0;
        case BLOCK_NO_MEDIA:
        case BLOCK_TIMEOUT:
            return DOS64_E_NOT_READY;
        case BLOCK_WRITE_PROTECTED:
            return DOS64_E_WRITE_PROTECT;
        case BLOCK_OUT_OF_RANGE:
            return DOS64_E_SEEK;
        case BLOCK_UNSUPPORTED:
            return DOS64_E_NOT_SUPPORTED;
        default:
            return DOS64_E_GENERAL_FAILURE;
    }
}

bool block_register(block_device *device)
{
    if(device_count == BLOCK_MAX_DEVICES || block_find(device->name)) return false;

    // Written sectors of a removable disk go to it at once, as MS-DOS's SMARTDRV did, as it may be taken out.
    if(!device->parent) device->cache_mode = device->removable ? DOS64_CACHE_READ : DOS64_CACHE_WRITE;

    devices[device_count++] = device;

    return true;
}

void block_unregister(block_device *device)
{
    for(uint32_t i = 0; i < device_count;)
    {
        if(devices[i] == device || devices[i]->parent == device)
        {
            base_memmove(&devices[i], &devices[i + 1], (device_count - i - 1) * sizeof(devices[0]));
            device_count--;
        }
        else
            i++;
    }
}

uint32_t block_count(void) { return device_count; }

block_device *block_get(uint32_t index) { return index < device_count ? devices[index] : NULL; }

uint8_t block_disk_number(const block_device *disk)
{
    uint32_t n = 0;

    for(uint32_t i = 0; i < device_count; i++)
    {
        if(devices[i] == disk) break;

        if(!devices[i]->parent) n++;
    }

    return (uint8_t)(DOS64_DISK_FIRST + n);
}

block_device *block_find(const char *name)
{
    for(uint32_t i = 0; i < device_count; i++)
        if(!base_strcmp(devices[i]->name, name)) return devices[i];

    return NULL;
}

block_status block_submit(block_device *device, const block_request *request)
{
    // Without media there is nothing to check sectors against.
    block_device *disk = device;

    while(disk->parent) disk = disk->parent;

    if(disk->removable && !disk->media_present) return BLOCK_NO_MEDIA;

    if(request->operation != BLOCK_FLUSH)
    {
        if(!request->count) return BLOCK_OK;

        if(request->sector >= device->sectors || request->count > device->sectors - request->sector)
            return BLOCK_OUT_OF_RANGE;
    }

    if(request->operation == BLOCK_WRITE && device->read_only) return BLOCK_WRITE_PROTECTED;

    if(device->parent)
    {
        block_request on_parent = *request;

        on_parent.sector += device->first_sector;

        return block_submit(device->parent, &on_parent);
    }

    // A disk on standby has written its cache: a flush has nothing to write, and would only spin it up.
    if(request->operation == BLOCK_FLUSH && device->standing_by) return BLOCK_OK;

    work_busy_enter();

    block_status status = device->operations->submit(device, request);

    work_busy_leave();

    if(request->operation != BLOCK_FLUSH)
    {
        device->last_transfer  = timer_ticks();
        device->standing_by    = false;
        device->standby_failed = false;

        if(block_on_transfer) block_on_transfer(device->last_transfer);
    }

    return status;
}

void (*block_on_transfer)(uint64_t tick);

block_status block_standby(block_device *disk)
{
    if(disk->parent || disk->kind != BLOCK_DISK || (disk->removable && !disk->media_present)) return BLOCK_UNSUPPORTED;

    if(!disk->operations->standby && !disk->operations->scsi) return BLOCK_UNSUPPORTED;

    block_flush(disk);
    work_busy_enter();

    block_status status;

    if(disk->operations->standby)
        status = disk->operations->standby(disk);
    else
    {
        // START STOP UNIT, POWER CONDITION 3 (STANDBY): commands that reach the media make it active again (SBC-3).
        block_scsi_request scsi = {
            .cdb = {0x1B, 0, 0, 0, 0x30},
              .cdb_length = 6, .direction = BLOCK_SCSI_NONE
        };

        status = disk->operations->scsi(disk, &scsi);

        if(status == BLOCK_OK && scsi.status) status = BLOCK_ERROR;
    }

    work_busy_leave();

    if(status == BLOCK_OK)
        disk->standing_by = true;
    else
        disk->standby_failed = true;

    return status;
}

block_status block_read(block_device *device, uint64_t sector, uint32_t count, void *buffer)
{
    block_request request = {BLOCK_READ, sector, count, buffer};

    return block_submit(device, &request);
}

block_status block_write(block_device *device, uint64_t sector, uint32_t count, const void *buffer)
{
    block_request request = {BLOCK_WRITE, sector, count, (void *)buffer};

    return block_submit(device, &request);
}

block_status block_flush(block_device *device)
{
    block_request request = {BLOCK_FLUSH, 0, 0, NULL};

    return block_submit(device, &request);
}

block_status block_check_media(block_device *device)
{
    while(device->parent) device = device->parent;

    if(!device->removable || !device->operations->check_media) return BLOCK_OK;

    work_busy_enter();

    block_status status = device->operations->check_media(device);

    work_busy_leave();
    return status;
}

block_status block_get_floppy_info(block_device *device, block_floppy_info *info)
{
    if(device->parent || !device->operations->floppy_info) return BLOCK_UNSUPPORTED;

    return device->operations->floppy_info(device, info);
}

block_status block_format_track(block_device *device, const block_format_request *request)
{
    if(device->parent || !device->operations->format_track) return BLOCK_UNSUPPORTED;

    if(device->read_only && !device->removable) return BLOCK_WRITE_PROTECTED;

    // The media's size may change, and its sectors with it.
    device->media_checked = 0;

    work_busy_enter();

    block_status status = device->operations->format_track(device, request);

    work_busy_leave();
    return status;
}

block_status block_raw_sector_io(block_device *device, const block_raw_sector *request, bool write)
{
    if(device->parent || !device->operations->raw_sector) return BLOCK_UNSUPPORTED;

    // What the disk holds may change: it is looked at again.
    if(write) device->media_checked = 0;

    work_busy_enter();

    block_status status = device->operations->raw_sector(device, request, write);

    work_busy_leave();
    return status;
}

block_status block_raw_format_track(block_device *device, const block_raw_format *request)
{
    if(device->parent || !device->operations->raw_format) return BLOCK_UNSUPPORTED;

    device->media_checked = 0;

    work_busy_enter();

    block_status status = device->operations->raw_format(device, request);

    work_busy_leave();
    return status;
}

block_status block_scsi(block_device *device, block_scsi_request *request)
{
    while(device->parent) device = device->parent;

    if(!device->operations->scsi) return BLOCK_UNSUPPORTED;

    if(request->cdb_length == 0 || request->cdb_length > sizeof(request->cdb)) return BLOCK_ERROR;

    work_busy_enter();

    block_status status = device->operations->scsi(device, request);

    work_busy_leave();

    // The command may have ejected or changed the media: the next use looks again.
    device->media_checked = 0;

    return status;
}

block_device *block_add_partition(block_device *parent, uint32_t number, uint64_t first_sector, uint64_t sectors)
{
    if(!sectors || first_sector >= parent->sectors || sectors > parent->sectors - first_sector) return NULL;

    block_device *p = kzalloc(sizeof(*p));

    if(!p) return NULL;

    base_snprintf(p->name, sizeof(p->name), "%sp%u", parent->name, number);
    p->kind             = BLOCK_PARTITION;
    p->sector_size      = parent->sector_size;
    p->sectors          = sectors;
    p->removable        = parent->removable;
    p->read_only        = parent->read_only;
    p->media_present    = true;
    p->parent           = parent;
    p->first_sector     = first_sector;
    p->partition_number = number;

    if(!block_register(p))
    {
        kfree(p);
        return NULL;
    }

    return p;
}