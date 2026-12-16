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
 * @file storage.c
 * @brief USB mass storage: disks, flash drives, card readers and CD drives on the Bulk-Only Transport.
 *
 * Each logical unit is a block device, usb0, usb1 and so on, whose partitions get drive letters as the device comes
 * and lose them when it goes (D074). Commands are SCSI's, wrapped for the Bulk-Only Transport one at a time, and
 * waited for without running deferred work, so that a device going away cannot be torn down under its own command.
 */

#include <base/format.h>
#include <base/string.h>
#include <usb/storage.h>

#include "arch/cpu.h"
#include "block/bcache.h"
#include "block/block.h"
#include "core.h"
#include "core/log.h"
#include "core/work.h"
#include "dev/timer.h"
#include "fs/drives.h"
#include "mm/kheap.h"

#define MAX_LUNS        16
#define MAX_TRANSFER    65536u  ///< Bytes a READ or WRITE moves at most.
#define COMMAND_TIMEOUT 20000   ///< Milliseconds.

typedef struct storage storage;

/** A logical unit: a disk, a card slot or a CD drive. */
typedef struct
{
    block_device block;
    storage     *owner;
    uint8_t      lun;
    bool         twelve;  ///< Commands are padded to 12 bytes.
    bool         rescan;  ///< A partition scan is queued.
} unit;

struct storage
{
    usb_driver_instance instance;
    usb_device         *device;
    uint8_t             interface;
    uint8_t             in, out;  ///< Bulk endpoint addresses.
    uint32_t            tag;
    volatile bool       gone;
    uint8_t             luns;
    unit               *units[MAX_LUNS];
};

/** Waits @p milliseconds without running deferred work, which could take this device away under its command. */
static void delay(uint32_t milliseconds)
{
    uint64_t until = timer_ticks() + milliseconds;

    while(timer_ticks() < until) cpu_pause();
}

// ----- The Bulk-Only Transport

/** Brings the device back to a known state after a phase error or a wrapper it did not answer properly. */
static void reset_recovery(storage *s)
{
    if(s->gone) return;

    usb_control(s->device, USB_TYPE_CLASS | USB_TYPE_INTERFACE, USB_BOT_REQUEST_RESET, 0, s->interface, NULL, 0);
    usb_clear_halt(s->device, s->in);
    usb_clear_halt(s->device, s->out);
}

/**
 * Runs one command: the wrapper out, @p length bytes of data in or out, the status back. The bytes moved go to
 * @p moved. BLOCK_OK when the command passed, BLOCK_ERROR when it failed (REQUEST SENSE says why) or the transport
 * did, BLOCK_TIMEOUT or BLOCK_NO_MEDIA (the device is gone).
 */
static block_status bot(storage *s, uint8_t lun, const uint8_t *cdb, uint8_t cdb_length, void *data, uint32_t length,
                        bool in, uint32_t timeout, uint32_t *moved, bool *failed)
{
    uint8_t  cbw[USB_BOT_CBW_LENGTH], csw[USB_BOT_CSW_LENGTH];
    uint32_t tag = ++s->tag, residue = 0;

    *moved  = 0;
    *failed = false;

    if(s->gone) return BLOCK_NO_MEDIA;

    usb_bot_cbw(cbw, tag, length, in, lun, cdb, cdb_length);

    if(usb_transfer(s->device, s->out, cbw, sizeof(cbw), 2000) != (int)sizeof(cbw))
    {
        reset_recovery(s);
        return s->gone ? BLOCK_NO_MEDIA : BLOCK_ERROR;
    }

    if(length)
    {
        uint8_t endpoint = in ? s->in : s->out;
        int     got      = usb_transfer(s->device, endpoint, data, length, timeout);

        if(got == -2)
        {
            reset_recovery(s);
            return s->gone ? BLOCK_NO_MEDIA : BLOCK_TIMEOUT;
        }

        // A stalled data stage ends early; the status still follows.
        if(got < 0)
            usb_clear_halt(s->device, endpoint);
        else
            *moved = (uint32_t)got;
    }

    int got = usb_transfer(s->device, s->in, csw, sizeof(csw), timeout);

    // A stall here is retried once, as the specification asks.
    if(got == -1)
    {
        usb_clear_halt(s->device, s->in);
        got = usb_transfer(s->device, s->in, csw, sizeof(csw), timeout);
    }

    usb_bot_status status = got < 0 ? USB_BOT_INVALID : usb_bot_csw(csw, (size_t)got, tag, &residue);

    if(s->gone) return BLOCK_NO_MEDIA;

    switch(status)
    {
        case USB_BOT_PASSED:
            return BLOCK_OK;
        case USB_BOT_FAILED:
            *failed = true;
            return BLOCK_ERROR;
        default:
            reset_recovery(s);
            return s->gone ? BLOCK_NO_MEDIA : BLOCK_ERROR;
    }
}

/**
 * Runs a SCSI command on a unit and, when it fails, reads its sense into @p sense (zeroed otherwise, and when it has
 * none). Returns what bot() returns.
 */
static block_status command(unit *u, const uint8_t *cdb, uint8_t cdb_length, void *data, uint32_t length, bool in,
                            uint32_t timeout, uint32_t *moved, scsi_sense *sense)
{
    uint8_t  padded[16] = {0};
    uint32_t ignored;
    bool     failed;

    base_memset(sense, 0, sizeof(*sense));
    base_memcpy(padded, cdb, cdb_length);

    if(u->twelve && cdb_length < 12) cdb_length = 12;

    block_status status = bot(u->owner, u->lun, padded, cdb_length, data, length, in,
                              timeout ? timeout : COMMAND_TIMEOUT, moved ? moved : &ignored, &failed);

    if(status == BLOCK_ERROR && failed)
    {
        uint8_t  request[6] = {SCSI_REQUEST_SENSE, 0, 0, 0, 18, 0};
        uint8_t  data_[18]  = {0};
        uint32_t got;

        base_memcpy(padded, request, sizeof(request));

        if(bot(u->owner, u->lun, padded, u->twelve ? 12 : 6, data_, sizeof(data_), true, 2000, &got, &failed) ==
           BLOCK_OK)
            scsi_parse_sense(data_, got, sense);
    }

    return status;
}

/** What a failed command's sense means to the block layer. */
static block_status sense_status(const scsi_sense *sense)
{
    switch(sense->key)
    {
        case SCSI_SENSE_NOT_READY:
            return sense->asc == 0x3A ? BLOCK_NO_MEDIA : BLOCK_ERROR;
        case SCSI_SENSE_UNIT_ATTENTION:
            return BLOCK_MEDIA_CHANGED;
        case SCSI_SENSE_DATA_PROTECT:
            return BLOCK_WRITE_PROTECTED;
        default:
            return BLOCK_ERROR;
    }
}

// ----- Units as block devices

/** Scans the unit's partitions anew and gives their letters, at a safe point: its media came or changed. */
static void rescan(void *argument)
{
    unit *u = argument;

    u->rescan = false;

    if(u->owner->gone) return;

    drives_detach(&u->block);
    bcache_invalidate(&u->block);

    // The old partitions stay in memory: volumes retired with files open on them still point at them.
    for(uint32_t i = 0; i < block_count();)
        if(block_get(i)->parent == &u->block)
            block_unregister(block_get(i));
        else
            i++;

    u->block.whole_volume = false;

    if(u->block.media_present) block_scan_partitions(&u->block);

    drives_attach(&u->block);
}

static void queue_rescan(unit *u)
{
    if(u->block.kind == BLOCK_DISK && !u->rescan) u->rescan = work_defer_safe(rescan, u);
}

/** Reads the capacity of the unit's media: false when it cannot be read. */
static bool read_capacity(unit *u)
{
    uint8_t       cdb[16] = {SCSI_READ_CAPACITY_10}, data[32];
    scsi_capacity capacity;
    scsi_sense    sense;
    uint32_t      moved;

    if(command(u, cdb, 10, data, 8, true, 0, &moved, &sense) != BLOCK_OK || moved < 8) return false;

    if(!scsi_capacity_10(data, &capacity))
    {
        base_memset(cdb, 0, sizeof(cdb));
        cdb[0]  = SCSI_SERVICE_ACTION_IN;
        cdb[1]  = 0x10;
        cdb[13] = 32;

        if(command(u, cdb, 16, data, 32, true, 0, &moved, &sense) != BLOCK_OK || moved < 12 ||
           !scsi_capacity_16(data, &capacity))
            return false;
    }

    // CD drives read data in 2048 byte sectors whatever the disc says.
    u->block.sector_size = u->block.kind == BLOCK_CDROM ? 2048 : capacity.block_size;
    u->block.sectors = u->block.kind == BLOCK_CDROM ? capacity.blocks * capacity.block_size / 2048 : capacity.blocks;

    return true;
}

/** Asks whether the media is write protected; writable when the device does not say. */
static void read_protection(unit *u)
{
    uint8_t    cdb[6] = {SCSI_MODE_SENSE_6, 0, 0x3F, 0, 192, 0}, data[192];
    scsi_sense sense;
    uint32_t   moved;

    if(u->block.kind == BLOCK_CDROM)
        u->block.read_only = true;
    else if(command(u, cdb, 6, data, sizeof(data), true, 2000, &moved, &sense) == BLOCK_OK && moved >= 4)
        u->block.read_only = data[2] & 0x80;
}

/**
 * Waits for the unit to be ready, reading the capacity of its media. BLOCK_OK, BLOCK_NO_MEDIA, or an error. A media
 * that came or changed counts a new generation and, for disks, has its partitions scanned anew at a safe point.
 */
static block_status check_media(block_device *device)
{
    unit        *u      = device->driver;
    block_status status = BLOCK_ERROR;
    bool         change = false;

    if(u->owner->gone) return BLOCK_NO_MEDIA;

    // Up to a few seconds while a unit is becoming ready; a media change is reported once.
    for(int attempt = 0; attempt < 40; attempt++)
    {
        uint8_t    cdb[6] = {SCSI_TEST_UNIT_READY};
        scsi_sense sense;

        status = command(u, cdb, 6, NULL, 0, false, 2000, NULL, &sense);

        if(status == BLOCK_OK) break;
        if(status != BLOCK_ERROR) return status;

        status = sense_status(&sense);

        if(status == BLOCK_MEDIA_CHANGED)
        {
            change = true;
            continue;
        }

        if(status == BLOCK_NO_MEDIA)
        {
            if(device->media_present)
            {
                device->media_present = false;
                device->generation++;
                queue_rescan(u);
            }

            return BLOCK_NO_MEDIA;
        }

        // Becoming ready.
        if(sense.key == SCSI_SENSE_NOT_READY && sense.asc == 0x04)
        {
            delay(100);
            continue;
        }

        return status;
    }

    if(status != BLOCK_OK) return status;

    if(!device->media_present || change)
    {
        if(!read_capacity(u)) return BLOCK_ERROR;

        read_protection(u);

        bool was = device->media_present;

        device->media_present = true;
        device->generation++;

        if(was || device->media_checked) queue_rescan(u);
    }

    device->media_checked = timer_ticks();
    return BLOCK_OK;
}

static block_status submit(block_device *device, const block_request *request)
{
    unit *u = device->driver;

    if(u->owner->gone) return BLOCK_NO_MEDIA;

    if(request->operation == BLOCK_FLUSH)
    {
        uint8_t    cdb[10] = {SCSI_SYNCHRONIZE_CACHE};
        scsi_sense sense;

        // Devices without a cache may not know the command.
        if(command(u, cdb, 10, NULL, 0, false, 0, NULL, &sense) == BLOCK_ERROR &&
           sense.key != SCSI_SENSE_ILLEGAL_REQUEST && sense.key != SCSI_SENSE_NONE)
            return sense_status(&sense);

        return u->owner->gone ? BLOCK_NO_MEDIA : BLOCK_OK;
    }

    bool     write = request->operation == BLOCK_WRITE;
    uint32_t most  = MAX_TRANSFER / device->sector_size;
    uint32_t done  = 0;

    // CD drives have 2048 byte blocks; their own block size is the same here (read_capacity).
    while(done < request->count)
    {
        uint32_t   count = request->count - done < most ? request->count - done : most;
        uint32_t   bytes = count * device->sector_size, moved;
        uint8_t    cdb[16];
        uint8_t    length = scsi_read_write(cdb, write, request->sector + done, count, 0);
        scsi_sense sense;

        block_status status = command(u, cdb, length, (uint8_t *)request->buffer + (size_t)done * device->sector_size,
                                      bytes, !write, 0, &moved, &sense);

        if(status == BLOCK_ERROR && (sense.key || sense.asc)) status = sense_status(&sense);

        if(status == BLOCK_MEDIA_CHANGED || status == BLOCK_NO_MEDIA) check_media(device);

        if(status != BLOCK_OK) return status;
        if(moved != bytes) return BLOCK_ERROR;

        done += count;
    }

    return BLOCK_OK;
}

static block_status scsi(block_device *device, block_scsi_request *request)
{
    unit      *u = device->driver;
    scsi_sense sense;
    uint32_t   moved;

    if(u->owner->gone) return BLOCK_NO_MEDIA;

    request->status = 0;
    base_memset(request->sense, 0, sizeof(request->sense));

    block_status status = command(u, request->cdb, request->cdb_length, request->buffer, request->length,
                                  request->direction == BLOCK_SCSI_IN, request->timeout, &moved, &sense);

    request->transferred = moved;

    if(status == BLOCK_ERROR && (sense.key || sense.asc))
    {
        request->status    = 2;
        request->sense[0]  = 0x70;
        request->sense[2]  = sense.key;
        request->sense[7]  = 10;
        request->sense[12] = sense.asc;
        request->sense[13] = sense.ascq;
    }

    return status;
}

static const block_operations operations = {.submit = submit, .check_media = check_media, .scsi = scsi};

// ----- Attaching and going away

/** The unit is gone: its letters go at a safe point, and its device keeps answering "no media" meanwhile. */
static void unit_gone(void *argument)
{
    unit *u = argument;

    drives_detach(&u->block);
    bcache_invalidate(&u->block);
    block_unregister(&u->block);
    klog("usb", "%s: removed", u->block.name);
}

static void unit_arrived(void *argument) { drives_attach(argument); }

static void detach(usb_driver_instance *instance)
{
    storage *s = (storage *)instance;

    s->gone = true;

    // Its memory stays: volumes retired with files open on them still point at its block devices.
    for(int i = 0; i < s->luns; i++)
        if(s->units[i])
        {
            s->units[i]->block.media_present = false;
            s->units[i]->block.generation++;

            if(!work_defer_safe(unit_gone, s->units[i])) unit_gone(s->units[i]);
        }
}

/** Looks at a logical unit and makes it a block device when it is a disk or a CD drive. */
static void add_unit(storage *s, uint8_t lun, bool twelve)
{
    unit *u = kzalloc(sizeof(*u));

    if(!u) return;

    u->owner  = s;
    u->lun    = lun;
    u->twelve = twelve;

    uint8_t      cdb[6] = {SCSI_INQUIRY, 0, 0, 0, 36, 0}, data[36] = {0};
    scsi_inquiry inquiry;
    scsi_sense   sense;
    uint32_t     moved;

    if(command(u, cdb, 6, data, sizeof(data), true, 5000, &moved, &sense) != BLOCK_OK ||
       !scsi_parse_inquiry(data, moved, &inquiry))
    {
        kfree(u);
        return;
    }

    if(inquiry.type == SCSI_TYPE_CDROM)
        u->block.kind = BLOCK_CDROM;
    else if(inquiry.type == SCSI_TYPE_DISK || inquiry.type == SCSI_TYPE_OPTICAL || inquiry.type == SCSI_TYPE_RBC)
        u->block.kind = BLOCK_DISK;
    else
    {
        klog("usb", "%s: LUN %u is a %s %s of type %02x, not a disk", s->device->name, lun, inquiry.vendor,
             inquiry.product, inquiry.type);
        kfree(u);
        return;
    }

    // The first free name: usb0, usb1...
    for(unsigned n = 0; n < 100; n++)
    {
        base_snprintf(u->block.name, sizeof(u->block.name), "usb%u", n);

        if(!block_find(u->block.name)) break;
    }

    u->block.removable   = inquiry.removable || inquiry.type == SCSI_TYPE_CDROM;
    u->block.sector_size = 512;
    u->block.operations  = &operations;
    u->block.driver      = u;

    block_status media = check_media(&u->block);

    if(!block_register(&u->block))
    {
        klog("usb", "%s: too many block devices", u->block.name);
        kfree(u);
        return;
    }

    s->units[lun] = u;

    if(media == BLOCK_OK)
        klog("usb", "%s: %s %s, %s%s, %llu MiB in %u byte sectors%s", u->block.name, inquiry.vendor, inquiry.product,
             u->block.kind == BLOCK_CDROM ? "CD drive" : "disk", u->block.removable ? ", removable" : "",
             (unsigned long long)(u->block.sectors * u->block.sector_size >> 20), u->block.sector_size,
             u->block.read_only ? ", write protected" : "");
    else
        klog("usb", "%s: %s %s, %s, %s", u->block.name, inquiry.vendor, inquiry.product,
             u->block.kind == BLOCK_CDROM ? "CD drive" : "disk", block_status_text(media));

    if(u->block.kind == BLOCK_DISK && u->block.media_present) block_scan_partitions(&u->block);

    // After start-up, the letters come at the next safe point; before it, drives_init() gives them.
    if(!work_defer_safe(unit_arrived, &u->block)) klog("usb", "%s: no drive letter: queue full", u->block.name);
}

bool usb_storage_probe(usb_device *d, const usb_interface *interface)
{
    if(interface->interface_class != USB_CLASS_STORAGE || interface->protocol != USB_STORAGE_PROTOCOL_BOT) return false;

    if(interface->subclass != USB_STORAGE_SUBCLASS_SCSI && interface->subclass != USB_STORAGE_SUBCLASS_MMC &&
       interface->subclass != USB_STORAGE_SUBCLASS_SFF8070 && interface->subclass != USB_STORAGE_SUBCLASS_RBC)
        return false;

    const usb_endpoint *in = NULL, *out = NULL;

    for(int i = 0; i < interface->endpoint_count; i++)
        if(interface->endpoints[i].type == USB_ENDPOINT_BULK)
        {
            if(interface->endpoints[i].address & 0x80)
                in = in ? in : &interface->endpoints[i];
            else
                out = out ? out : &interface->endpoints[i];
        }

    if(!in || !out || !usb_configure_endpoint(d, in) || !usb_configure_endpoint(d, out)) return false;

    storage *s = kzalloc(sizeof(*s));
    int      slot;

    for(slot = 0; slot < 8 && d->drivers[slot]; slot++) {}

    if(!s || slot == 8)
    {
        kfree(s);
        return false;
    }

    s->instance.detach = detach;
    s->device          = d;
    s->interface       = interface->number;
    s->in              = in->address;
    s->out             = out->address;
    d->drivers[slot]   = &s->instance;

    // Devices with one unit may stall GET MAX LUN.
    uint8_t max_lun = 0;

    if(usb_control(d, USB_TYPE_IN | USB_TYPE_CLASS | USB_TYPE_INTERFACE, USB_BOT_REQUEST_MAX_LUN, 0, s->interface,
                   &max_lun, 1) != 1 ||
       max_lun >= MAX_LUNS)
        max_lun = 0;

    s->luns = (uint8_t)(max_lun + 1);

    // SFF-8070i devices take 12 byte commands, as UFI ones do.
    for(uint8_t lun = 0; lun < s->luns && !s->gone; lun++)
        add_unit(s, lun, interface->subclass == USB_STORAGE_SUBCLASS_SFF8070);

    return true;
}