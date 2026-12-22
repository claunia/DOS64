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
 * @brief USB mass storage: disks, flash drives, card readers, CD drives and floppy drives.
 *
 * Each logical unit is a block device, usb0, usb1 and so on, whose partitions get drive letters as the device comes
 * and lose them when it goes (D074). Commands are SCSI's, or UFI's for floppy drives, sent one at a time through USB
 * Attached SCSI (uas.c) when the device has it, else through the Bulk-Only Transport or the older
 * Control/Bulk/Interrupt one, and waited for without running deferred work, so that a device going away cannot be torn
 * down under its own command. Floppy drives are floppies to the block layer: FORMAT formats them a track at a time
 * with UFI's FORMAT UNIT (D069). Devices that need what the specifications do not say are driven with their quirks
 * (quirks.h), found by vendor, product and release in the table made from Linux's lists of unusual devices.
 */

#include <base/format.h>
#include <base/string.h>
#include <floppy/floppy.h>
#include <usb/storage.h>

#include "arch/cpu.h"
#include "block/bcache.h"
#include "block/block.h"
#include "core/log.h"
#include "core/work.h"
#include "dev/timer.h"
#include "fs/drives.h"
#include "mm/kheap.h"
#include "msc.h"

#define MAX_TRANSFER    65536u    ///< Bytes a READ or WRITE moves at most.
#define MAX_SUPER       1048576u  ///< And on a SuperSpeed device, whose megabyte would else be 16 commands.
#define COMMAND_TIMEOUT 20000     ///< Milliseconds.

/** A logical unit: a disk, a card slot or a CD drive. */
typedef struct storage_unit
{
    block_device block;
    storage     *owner;
    uint8_t      lun;
    bool         twelve;  ///< Commands are padded to 12 bytes.
    bool         rescan;  ///< A partition scan is queued.
} unit;

void storage_delay(uint32_t milliseconds)
{
    uint64_t until = timer_ticks() + milliseconds;

    while(timer_ticks() < until) cpu_pause();
}

// ----- The Bulk-Only Transport

/** Brings the device back to a known state after a phase error or a wrapper it did not answer properly. */
static void reset_recovery(storage *s)
{
    if(s->gone) return;

    if(s->protocol == USB_STORAGE_PROTOCOL_BOT)
        usb_control(s->device, USB_TYPE_CLASS | USB_TYPE_INTERFACE, USB_BOT_REQUEST_RESET, 0, s->interface, NULL, 0);
    else
    {
        // CBI's Command Block Reset: SEND DIAGNOSTIC with the self-test bits, then 0xFF to the end.
        uint8_t reset[12] = {SCSI_SEND_DIAGNOSTIC, 0x04, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

        usb_control(s->device, USB_TYPE_CLASS | USB_TYPE_INTERFACE, USB_CBI_REQUEST_ADSC, 0, s->interface, reset,
                    sizeof(reset));
        storage_delay(50);
    }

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
    uint8_t  cbw[USB_BOT_CBW_LENGTH + 1] = {0}, csw[USB_BOT_CSW_LENGTH];
    uint32_t tag = ++s->tag, residue = 0;

    *moved  = 0;
    *failed = false;

    if(s->gone) return BLOCK_NO_MEDIA;

    usb_bot_cbw(cbw, tag, length, in, lun, cdb, cdb_length);

    // A few devices take their wrapper padded to 32 bytes.
    int wrapper = s->quirks & USB_QUIRK_CBW_32 ? USB_BOT_CBW_LENGTH + 1 : USB_BOT_CBW_LENGTH;

    if(usb_transfer(s->device, s->out, cbw, (uint32_t)wrapper, 2000) != wrapper)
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

    // A few devices answer with a tag of their own: the status is then taken as the command's.
    if(s->quirks & USB_QUIRK_ANY_TAG && got == (int)sizeof(csw))
        tag = (uint32_t)csw[4] | (uint32_t)csw[5] << 8 | (uint32_t)csw[6] << 16 | (uint32_t)csw[7] << 24;

    // The residue is not used, so a wrong one (USB_QUIRK_NO_RESIDUE) does no harm: the bytes moved are the transfer's.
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
 * Runs one command through the Control/Bulk/Interrupt transport: the command block by a control request, the data on
 * the bulk endpoints, and the status on the interrupt endpoint (CBI). Without one (CB), @p failed asks command() to
 * read the sense, which alone says how the command went. Returns as bot() does.
 */
static block_status cbi(storage *s, const uint8_t *cdb, uint8_t cdb_length, void *data, uint32_t length, bool in,
                        uint32_t timeout, uint32_t *moved, bool *failed)
{
    *moved  = 0;
    *failed = false;

    if(s->gone) return BLOCK_NO_MEDIA;

    // A command the device refuses stalls the control pipe; the sense says why.
    if(usb_control(s->device, USB_TYPE_CLASS | USB_TYPE_INTERFACE, USB_CBI_REQUEST_ADSC, 0, s->interface, (void *)cdb,
                   cdb_length) < 0)
    {
        *failed = !s->gone;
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

        if(got < 0)
        {
            usb_clear_halt(s->device, endpoint);
            *failed = !s->gone;
            return s->gone ? BLOCK_NO_MEDIA : BLOCK_ERROR;
        }

        *moved = (uint32_t)got;
    }

    // REQUEST SENSE and INQUIRY report no failure of their own.
    bool sense_command = cdb[0] == SCSI_REQUEST_SENSE || cdb[0] == SCSI_INQUIRY;

    if(!s->interrupt)
    {
        *failed = !sense_command;
        return *failed ? BLOCK_ERROR : BLOCK_OK;
    }

    uint8_t status[2] = {0};
    int     got       = usb_transfer(s->device, s->interrupt, status, sizeof(status), timeout);

    if(s->gone) return BLOCK_NO_MEDIA;

    if(got != (int)sizeof(status))
    {
        reset_recovery(s);
        return BLOCK_ERROR;
    }

    if(sense_command) return BLOCK_OK;

    // UFI's status is the additional sense code and its qualifier; others' a type of 0 and a status in two bits.
    *failed = s->ufi ? (status[0] || status[1]) : (status[1] & 3) != 0;
    return *failed ? BLOCK_ERROR : BLOCK_OK;
}

/**
 * Runs a command through the device's transport. UAS gives a failed command's sense with its status: it goes to
 * @p sense, and @p sensed says so.
 */
static block_status transport(storage *s, uint8_t lun, const uint8_t *cdb, uint8_t cdb_length, void *data,
                              uint32_t length, bool in, uint32_t timeout, uint32_t *moved, bool *failed,
                              scsi_sense *sense, bool *sensed)
{
    *sensed = false;

    // Slow devices lose a command that follows the last too closely.
    if(s->quirks & USB_QUIRK_SLOW) storage_delay(1);

    if(s->protocol == USB_STORAGE_PROTOCOL_UAS)
        return uas_command(s, lun, cdb, cdb_length, data, length, in, timeout, moved, failed, sense, sensed);

    if(s->protocol == USB_STORAGE_PROTOCOL_BOT)
        return bot(s, lun, cdb, cdb_length, data, length, in, timeout, moved, failed);

    return cbi(s, cdb, 12, data, length, in, timeout, moved, failed);
}

/**
 * Runs a SCSI command on a unit and, when it fails, reads its sense into @p sense (zeroed otherwise, and when it has
 * none): from the status, through UAS, or with REQUEST SENSE. Returns what bot() returns.
 */
static block_status command(unit *u, const uint8_t *cdb, uint8_t cdb_length, void *data, uint32_t length, bool in,
                            uint32_t timeout, uint32_t *moved, scsi_sense *sense)
{
    uint8_t  padded[16] = {0};
    uint32_t ignored;
    bool     failed, sensed;

    base_memset(sense, 0, sizeof(*sense));
    base_memcpy(padded, cdb, cdb_length);

    if(u->twelve && cdb_length < 12) cdb_length = 12;

    storage     *s = u->owner;
    block_status status =
        transport(s, u->lun, padded, cdb_length, data, length, in, timeout ? timeout : COMMAND_TIMEOUT,
                  moved ? moved : &ignored, &failed, sense, &sensed);

    if(status == BLOCK_ERROR && failed && !sensed)
    {
        uint8_t  request[6] = {SCSI_REQUEST_SENSE, 0, 0, 0, 18, 0};
        uint8_t  data_[18]  = {0};
        uint32_t got;

        base_memset(padded, 0, sizeof(padded));
        base_memcpy(padded, request, sizeof(request));

        block_status read = transport(s, u->lun, padded, u->twelve ? 12 : 6, data_, sizeof(data_), true, 2000, &got,
                                      &failed, sense, &sensed);

        if(read == BLOCK_OK) scsi_parse_sense(data_, got, sense);

        // Without a status stage (CB), a command whose sense holds nothing passed.
        if(s->protocol == USB_STORAGE_PROTOCOL_CB && read == BLOCK_OK && !sense->key && !sense->asc) status = BLOCK_OK;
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
    uint8_t       ten[10] = {SCSI_READ_CAPACITY_10}, sixteen[16] = {SCSI_SERVICE_ACTION_IN, 0x10}, data[32];
    scsi_capacity capacity;
    scsi_sense    sense;
    uint32_t      moved;
    uint32_t      quirks = u->owner->quirks;

    sixteen[13] = 32;

    // READ CAPACITY (16) first for the devices that need it, never for those that do not know it.
    bool got = (quirks & USB_QUIRK_CAPACITY_16) && !(quirks & USB_QUIRK_NO_CAPACITY_16) &&
               command(u, sixteen, 16, data, 32, true, 0, &moved, &sense) == BLOCK_OK && moved >= 12 &&
               scsi_capacity_16(data, &capacity);

    if(!got)
    {
        if(command(u, ten, 10, data, 8, true, 0, &moved, &sense) != BLOCK_OK || moved < 8) return false;

        if(!scsi_capacity_10(data, &capacity) &&
           ((quirks & (USB_QUIRK_NO_CAPACITY_16 | USB_QUIRK_CAPACITY_16)) ||
            command(u, sixteen, 16, data, 32, true, 0, &moved, &sense) != BLOCK_OK || moved < 12 ||
            !scsi_capacity_16(data, &capacity)))
            return false;
    }

    capacity.blocks = usb_quirk_capacity(quirks, capacity.blocks);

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

    // UFI and SFF-8070i devices know only MODE SENSE (10).
    uint8_t ten[10] = {SCSI_MODE_SENSE_10, 0, 0x3F, 0, 0, 0, 0, 0, 192, 0};

    if(u->block.kind == BLOCK_CDROM)
        u->block.read_only = true;
    else if(u->owner->quirks & USB_QUIRK_NO_MODE_SENSE)
        u->block.read_only = false;  // MODE SENSE hangs or upsets the device.
    else if(u->twelve)
    {
        if(command(u, ten, 10, data, sizeof(data), true, 2000, &moved, &sense) == BLOCK_OK && moved >= 8)
            u->block.read_only = data[3] & 0x80;
    }
    else if(command(u, cdb, 6, data, sizeof(data), true, 2000, &moved, &sense) == BLOCK_OK && moved >= 4)
        u->block.read_only = data[2] & 0x80;
}

/**
 * A READ (10) of the first block of new media, whose data and failure are dropped: some devices fail the first after
 * a media change, or give wrong data for it.
 */
static void first_read(unit *u)
{
    uint8_t   *buffer = kmalloc(u->block.sector_size);
    uint8_t    cdb[16];
    scsi_sense sense;
    uint32_t   moved;

    if(!buffer) return;

    uint8_t length = scsi_read_write(cdb, false, 0, 1, u->twelve ? 12 : 10);

    command(u, cdb, length, buffer, u->block.sector_size, true, 0, &moved, &sense);
    kfree(buffer);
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
            storage_delay(100);
            continue;
        }

        return status;
    }

    if(status != BLOCK_OK) return status;

    if(!device->media_present || change)
    {
        if(!read_capacity(u)) return BLOCK_ERROR;

        read_protection(u);

        if(u->owner->quirks & USB_QUIRK_FIRST_READ) first_read(u);

        bool was = device->media_present;

        device->media_present = true;
        device->generation++;

        if(was || device->media_checked) queue_rescan(u);
    }

    device->media_checked = timer_ticks();
    return BLOCK_OK;
}

/**
 * After a SYNCHRONIZE CACHE, for the devices that take one as the host being done with them and let their media go
 * unless another command follows soon: a REQUEST SENSE is that command.
 */
static void sense_after_sync(unit *u)
{
    if(!(u->owner->quirks & USB_QUIRK_SENSE_AFTER_SYNC) || u->owner->gone) return;

    uint8_t    cdb[6] = {SCSI_REQUEST_SENSE, 0, 0, 0, 18, 0}, data[18];
    scsi_sense sense;

    command(u, cdb, 6, data, sizeof(data), true, 2000, NULL, &sense);
}

/**
 * Writes what the device caches to its media with SYNCHRONIZE CACHE. Every device is asked, whether it says it caches
 * writes or not (so USB_QUIRK_WRITE_CACHE needs nothing more).
 */
static block_status synchronize(unit *u)
{
    uint8_t    cdb[10] = {SCSI_SYNCHRONIZE_CACHE};
    scsi_sense sense;

    // Devices without a cache may not know the command.
    block_status status = command(u, cdb, 10, NULL, 0, false, 0, NULL, &sense);

    sense_after_sync(u);

    if(status == BLOCK_ERROR && sense.key != SCSI_SENSE_ILLEGAL_REQUEST && sense.key != SCSI_SENSE_NONE)
        return sense_status(&sense);

    return u->owner->gone ? BLOCK_NO_MEDIA : BLOCK_OK;
}

static block_status submit(block_device *device, const block_request *request)
{
    unit *u = device->driver;

    if(u->owner->gone) return BLOCK_NO_MEDIA;

    if(request->operation == BLOCK_FLUSH) return synchronize(u);

    bool     write = request->operation == BLOCK_WRITE;
    uint32_t most =
        usb_quirk_max_transfer(u->owner->quirks, usb_speed_super(u->owner->device->speed) ? MAX_SUPER : MAX_TRANSFER,
                               device->sector_size) /
        device->sector_size;
    uint32_t done = 0;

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

    // Devices that lose what they cache unless told to write it.
    if(write && u->owner->quirks & USB_QUIRK_SYNC_WRITES) return synchronize(u);

    return BLOCK_OK;
}

static block_status scsi(block_device *device, block_scsi_request *request)
{
    unit      *u = device->driver;
    scsi_sense sense;
    uint32_t   moved;

    if(u->owner->gone) return BLOCK_NO_MEDIA;

    request->status      = 0;
    request->transferred = 0;
    base_memset(request->sense, 0, sizeof(request->sense));

    // Commands the device is known to mishandle are answered here: refused as one it does not know, or taken as done.
    bool refused;

    if(usb_quirk_answers(u->owner->quirks, request->cdb, request->cdb_length, &refused))
    {
        if(!refused) return BLOCK_OK;

        request->status    = 2;
        request->sense[0]  = 0x70;
        request->sense[2]  = SCSI_SENSE_ILLEGAL_REQUEST;
        request->sense[7]  = 10;
        request->sense[12] = 0x20;  // Invalid command operation code.
        return BLOCK_ERROR;
    }

    // A write's FUA the device does not honour: SYNCHRONIZE CACHE follows the write instead.
    uint8_t cdb[16];

    base_memcpy(cdb, request->cdb, sizeof(cdb));

    bool fua = usb_quirk_clear_fua(u->owner->quirks, cdb, request->cdb_length);

    block_status status = command(u, cdb, request->cdb_length, request->buffer, request->length,
                                  request->direction == BLOCK_SCSI_IN, request->timeout, &moved, &sense);

    request->transferred = moved;

    if(status == BLOCK_OK && fua) status = synchronize(u);
    if(cdb[0] == SCSI_SYNCHRONIZE_CACHE) sense_after_sync(u);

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

// ----- Floppy drives

/** The shape of a floppy of @p blocks blocks of @p size bytes; false when it is none DOS knows. */
static bool floppy_shape(uint32_t blocks, uint32_t size, block_geometry *geometry)
{
    // The Japanese 1.25 MB format: 77 cylinders of 8 sectors of 1024 bytes a side.
    if(size == 1024 && blocks == 1232)
    {
        *geometry = (block_geometry){77, 2, 8, 1024};
        return true;
    }

    size_t               count;
    const floppy_format *formats = floppy_formats(&count);
    const floppy_format *found   = NULL;

    // DMF shares its size with no other format, but a plain one is preferred when sizes meet.
    for(size_t i = 0; i < count && size == 512; i++)
        if(floppy_format_sectors(&formats[i]) == blocks && (!found || found->dmf)) found = &formats[i];

    if(!found) return false;

    *geometry = (block_geometry){found->cylinders, found->heads, found->sectors, 512};
    return true;
}

/** What the drive formats, from READ FORMAT CAPACITIES: its largest format first, as the drive's own. */
static block_status floppy_info(block_device *device, block_floppy_info *info)
{
    unit                *u        = device->driver;
    uint8_t              cdb[12]  = {SCSI_READ_FORMAT_CAPS, 0, 0, 0, 0, 0, 0, 0, 252}, data[252];
    scsi_format_capacity list[17] = {0};
    scsi_sense           sense;
    uint32_t             moved;

    if(device->kind != BLOCK_FLOPPY) return BLOCK_UNSUPPORTED;

    block_status status = command(u, cdb, 12, data, sizeof(data), true, 5000, &moved, &sense);

    if(status == BLOCK_ERROR && (sense.key || sense.asc)) status = sense_status(&sense);

    size_t count = status == BLOCK_OK ? scsi_parse_format_capacities(data, moved, list, 17) : 0;

    base_memset(info, 0, sizeof(*info));

    // Drives that do not know the command can format what they have.
    if(!count && status != BLOCK_NO_MEDIA && device->media_present &&
       floppy_shape((uint32_t)device->sectors, device->sector_size, &info->media))
    {
        list[0] = (scsi_format_capacity){(uint32_t)device->sectors, device->sector_size, 2};
        count   = 1;
    }

    if(!count) return status == BLOCK_OK ? BLOCK_ERROR : status;

    if(list[0].kind == 2) floppy_shape(list[0].blocks, list[0].block_size, &info->media);

    // The formattable list follows the first descriptor; a drive that gives none can format what it has.
    size_t largest = 0;

    for(size_t i = count > 1 ? 1 : 0; i < count && info->count < 16; i++)
    {
        block_geometry g;

        if(!floppy_shape(list[i].blocks, list[i].block_size, &g)) continue;

        if(list[i].blocks * list[i].block_size > list[largest].blocks * list[largest].block_size || !largest)
            largest = i;

        info->formats[info->count++] = g;
    }

    for(uint8_t i = 1; i < info->count; i++)
    {
        uint32_t size  = info->formats[i].cylinders * info->formats[i].heads * info->formats[i].sectors;
        uint32_t first = info->formats[0].cylinders * info->formats[0].heads * info->formats[0].sectors;

        if(size * info->formats[i].sector_size > first * info->formats[0].sector_size)
        {
            block_geometry swap = info->formats[0];

            info->formats[0] = info->formats[i];
            info->formats[i] = swap;
        }
    }

    info->drive_kib = (uint16_t)(list[largest].blocks * list[largest].block_size / 1024);
    return BLOCK_OK;
}

/** Formats one track with UFI's FORMAT UNIT, and verifies it when asked. */
static block_status format_track(block_device *device, const block_format_request *request)
{
    unit                 *u = device->driver;
    const block_geometry *g = &request->geometry;
    uint8_t               cdb[12], parameters[12];
    scsi_sense            sense;

    if(device->kind != BLOCK_FLOPPY || !g->sectors || request->cylinder >= g->cylinders || request->head >= g->heads ||
       request->cylinder > 0xFF)
        return BLOCK_UNSUPPORTED;

    uint32_t blocks = (uint32_t)g->cylinders * g->heads * g->sectors;

    ufi_format_track(cdb, parameters, (uint8_t)request->cylinder, request->head, blocks, g->sector_size);

    block_status status = command(u, cdb, 12, parameters, sizeof(parameters), false, 30000, NULL, &sense);

    if(status == BLOCK_ERROR && (sense.key || sense.asc)) status = sense_status(&sense);
    if(status != BLOCK_OK) return status;

    // The media takes the new format.
    if(device->sectors != blocks || device->sector_size != g->sector_size || !device->media_present)
    {
        device->sectors       = blocks;
        device->sector_size   = g->sector_size;
        device->media_present = true;
        device->generation++;
    }

    if(!request->verify) return BLOCK_OK;

    uint32_t lba        = ((uint32_t)request->cylinder * g->heads + request->head) * g->sectors;
    uint8_t  verify[12] = {
        SCSI_VERIFY_10, 0, (uint8_t)(lba >> 24), (uint8_t)(lba >> 16), (uint8_t)(lba >> 8), (uint8_t)lba, 0, 0,
        g->sectors};

    status = command(u, verify, 12, NULL, 0, false, 30000, NULL, &sense);

    if(status == BLOCK_ERROR && (sense.key || sense.asc)) status = sense_status(&sense);

    return status;
}

static const block_operations operations = {.submit       = submit,
                                            .check_media  = check_media,
                                            .scsi         = scsi,
                                            .floppy_info  = floppy_info,
                                            .format_track = format_track};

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

static const char *kind_name(block_kind kind)
{ return kind == BLOCK_CDROM ? "CD drive" : kind == BLOCK_FLOPPY ? "floppy drive" : "disk"; }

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

    // A device whose INQUIRY hangs or gives nonsense is taken to be a removable disk.
    if(s->quirks & USB_QUIRK_NO_INQUIRY)
        inquiry = (scsi_inquiry){SCSI_TYPE_DISK, true, "USB", "Disk"};
    else if(command(u, cdb, 6, data, sizeof(data), true, 5000, &moved, &sense) != BLOCK_OK ||
            !scsi_parse_inquiry(data, moved, &inquiry))
    {
        kfree(u);
        return;
    }

    if(s->ufi)
        u->block.kind = BLOCK_FLOPPY;
    else if(inquiry.type == SCSI_TYPE_CDROM)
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

    u->block.removable   = inquiry.removable || inquiry.type == SCSI_TYPE_CDROM || s->ufi;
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
             kind_name(u->block.kind), u->block.removable ? ", removable" : "",
             (unsigned long long)(u->block.sectors * u->block.sector_size >> 20), u->block.sector_size,
             u->block.read_only ? ", write protected" : "");
    else
        klog("usb", "%s: %s %s, %s, %s", u->block.name, inquiry.vendor, inquiry.product, kind_name(u->block.kind),
             block_status_text(media));

    if(u->block.kind == BLOCK_DISK && u->block.media_present) block_scan_partitions(&u->block);

    // After start-up, the letters come at the next safe point; before it, drives_init() gives them.
    if(!work_defer_safe(unit_arrived, &u->block)) klog("usb", "%s: no drive letter: queue full", u->block.name);
}

/** Whether a setting of a mass storage interface is one Bulk-Only or Control/Bulk(/Interrupt) drives. */
static bool classic_setting(const usb_interface *setting)
{
    uint8_t protocol = setting->protocol, subclass = setting->subclass;

    // Bulk-Only for every command set; Control/Bulk(/Interrupt) for the floppy and SFF-8070i drives that used it.
    if(protocol == USB_STORAGE_PROTOCOL_BOT)
        return subclass == USB_STORAGE_SUBCLASS_SCSI || subclass == USB_STORAGE_SUBCLASS_MMC ||
               subclass == USB_STORAGE_SUBCLASS_SFF8070 || subclass == USB_STORAGE_SUBCLASS_RBC ||
               subclass == USB_STORAGE_SUBCLASS_UFI;

    return (protocol == USB_STORAGE_PROTOCOL_CBI || protocol == USB_STORAGE_PROTOCOL_CB) &&
           (subclass == USB_STORAGE_SUBCLASS_UFI || subclass == USB_STORAGE_SUBCLASS_SFF8070 ||
            subclass == USB_STORAGE_SUBCLASS_SCSI);
}

/**
 * Finds the settings of interface @p number: the first that is USB Attached SCSI with its four pipes, and the first
 * that Bulk-Only or Control/Bulk(/Interrupt) drives. A UAS disk has Bulk-Only in setting 0 and UAS in setting 1.
 */
static void find_settings(usb_device *d, uint8_t number, const usb_quirk *quirk, usb_interface *uas, bool *has_uas,
                          usb_interface *classic, bool *has_classic)
{
    usb_interface setting;
    uas_pipes     pipes;

    *has_uas = *has_classic = false;

    for(unsigned alternate = 0; alternate < 256; alternate++)
    {
        if(!usb_config_setting(d->config, d->config_length, number, (uint8_t)alternate, &setting))
        {
            if(alternate) break;

            continue;
        }

        // A listed device's transport, and its command set, can be other than its interface says, whose class may
        // then be its vendor's own.
        if(quirk->protocol != USB_QUIRK_OWN && setting.protocol != USB_STORAGE_PROTOCOL_UAS)
        {
            setting.interface_class = USB_CLASS_STORAGE;
            setting.protocol        = quirk->protocol;
        }

        if(quirk->subclass != USB_QUIRK_OWN && setting.protocol != USB_STORAGE_PROTOCOL_UAS)
            setting.subclass = quirk->subclass;

        if(setting.interface_class != USB_CLASS_STORAGE) continue;

        if(!*has_uas && setting.protocol == USB_STORAGE_PROTOCOL_UAS && uas_find_pipes(&setting, &pipes))
        {
            *uas     = setting;
            *has_uas = true;
        }
        else if(!*has_classic && classic_setting(&setting))
        {
            *classic     = setting;
            *has_classic = true;
        }
    }
}

/** Sets up Bulk-Only or Control/Bulk(/Interrupt) on @p setting: its endpoints and how many units the device has. */
static bool start_classic(storage *s, const usb_interface *setting)
{
    usb_device         *d        = s->device;
    uint8_t             protocol = setting->protocol;
    const usb_endpoint *in = NULL, *out = NULL, *status = NULL;

    for(int i = 0; i < setting->endpoint_count; i++)
    {
        const usb_endpoint *e = &setting->endpoints[i];

        if(e->type == USB_ENDPOINT_BULK && e->address & 0x80)
            in = in ? in : e;
        else if(e->type == USB_ENDPOINT_BULK)
            out = out ? out : e;
        else if(e->type == USB_ENDPOINT_INTERRUPT && e->address & 0x80)
            status = status ? status : e;
    }

    // CBI's status comes on its interrupt endpoint; CB has none, or ignores it.
    if(protocol != USB_STORAGE_PROTOCOL_CBI) status = NULL;

    if(!in || !out || (protocol == USB_STORAGE_PROTOCOL_CBI && !status) || !usb_configure_endpoint(d, in) ||
       !usb_configure_endpoint(d, out) || (status && !usb_configure_endpoint(d, status)))
        return false;

    s->in        = in->address;
    s->out       = out->address;
    s->interrupt = status ? status->address : 0;
    s->protocol  = protocol;

    // Devices with one unit may stall GET MAX LUN, which only Bulk-Only has.
    uint8_t max_lun = 0;

    if(protocol == USB_STORAGE_PROTOCOL_BOT && !(s->quirks & USB_QUIRK_SINGLE_LUN) &&
       (usb_control(d, USB_TYPE_IN | USB_TYPE_CLASS | USB_TYPE_INTERFACE, USB_BOT_REQUEST_MAX_LUN, 0, s->interface,
                    &max_lun, 1) != 1 ||
        max_lun >= STORAGE_MAX_LUNS))
        max_lun = 0;

    s->luns = (uint8_t)(max_lun + 1);
    return true;
}

/**
 * UAS: the logical units that REPORT LUNS lists, into @p luns, or LUN 0 alone when the device refuses the command.
 * 0 when the command does not go through, which is UAS failing to start.
 */
static size_t report_luns(storage *s, uint8_t *luns)
{
    uint8_t    cdb[12] = {SCSI_REPORT_LUNS, 0, 0, 0, 0, 0, 0, 0, 1, 8}, data[264];
    uint32_t   moved;
    bool       failed, sensed;
    scsi_sense sense;

    // Devices that do not know the command, or have one unit, are not asked.
    if(s->quirks & (USB_QUIRK_NO_REPORT_LUNS | USB_QUIRK_SINGLE_LUN))
    {
        luns[0] = 0;
        return 1;
    }

    block_status status =
        transport(s, 0, cdb, sizeof(cdb), data, sizeof(data), true, 5000, &moved, &failed, &sense, &sensed);

    if(status == BLOCK_OK)
    {
        size_t count = uas_parse_report_luns(data, moved, luns, STORAGE_MAX_LUNS);

        if(count) return count;
    }

    if(status != BLOCK_OK && !failed) return 0;

    luns[0] = 0;
    return 1;
}

/** Logs the quirks a device is driven with, when it has any, or when the user's took the table's away. */
static void log_quirks(storage *s)
{
    char names[160];

    if(!s->quirks && !s->user_quirks) return;

    usb_quirk_names(s->quirks, names, sizeof(names));
    klog("usb", "%s: %04x:%04x quirks%s: %s", s->device->name, s->device->descriptor.vendor,
         s->device->descriptor.product, s->user_quirks ? ", as LOADER.INI says" : "", names);
}

void usb_storage_user_quirks(const char *setting)
{
    usb_quirk_user entries[USB_QUIRK_USER_MAX];
    char           error[96], names[160];
    size_t         count = usb_quirk_parse(setting, entries, USB_QUIRK_USER_MAX, error, sizeof(error));

    if(error[0]) klog("usb", "LOADER.INI's usb-storage.quirks=: %s, left out", error);

    for(size_t i = 0; i < count; i++)
    {
        usb_quirk_names(entries[i].flags, names, sizeof(names));
        klog("usb", "LOADER.INI gives %04x:%04x %s: %s", entries[i].vendor, entries[i].product,
             entries[i].add ? "these quirks besides its own" : "its quirks", names);
    }

    usb_quirk_set_user(entries, count);
}

bool usb_storage_probe(usb_device *d, const usb_interface *interface)
{
    usb_interface uas, classic;
    bool          has_uas, has_classic;
    usb_quirk     quirk, uas_quirk;
    uint16_t      vendor = d->descriptor.vendor, product = d->descriptor.product, release = d->descriptor.release;

    // The device's quirks when it is driven through Bulk-Only or Control/Bulk(/Interrupt), and through UAS.
    usb_quirk_find(vendor, product, release, false, &quirk);
    usb_quirk_find(vendor, product, release, true, &uas_quirk);

    if(interface->interface_class != USB_CLASS_STORAGE && quirk.protocol == USB_QUIRK_OWN) return false;

    // Who says so, in what is logged: the lists, or the user.
    const char *says = quirk.user ? "LOADER.INI says" : "a quirk says";

    if(quirk.flags & USB_QUIRK_IGNORE)
    {
        klog("usb", "%s: %04x:%04x not driven: %s it is no disk", d->name, vendor, product, says);
        return false;
    }

    find_settings(d, interface->number, &quirk, &uas, &has_uas, &classic, &has_classic);

    // UAS is preferred, as Linux and Windows prefer it, except on the devices whose UAS is known not to work.
    if(has_uas && usb_quirk_no_uas(vendor, product, release))
    {
        if(has_classic)
            klog("usb", "%s: %04x:%04x UAS set aside for Bulk-Only: %s it does not work", d->name, vendor, product,
                 says);
        else
            klog("usb", "%s: %04x:%04x UAS used though %s it does not work: the device has no Bulk-Only", d->name,
                 vendor, product, says);

        has_uas = !has_classic;
    }

    if(!has_uas && !has_classic) return false;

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
    s->quirks          = has_uas ? uas_quirk.flags : quirk.flags;
    s->user_quirks     = has_uas ? uas_quirk.user : quirk.user;
    d->drivers[slot]   = &s->instance;

    uint8_t luns[STORAGE_MAX_LUNS];
    size_t  count   = 0;
    bool    started = has_uas && uas_start(s, &uas) && (count = report_luns(s, luns)) != 0;

    // Bulk-Only when UAS does not start, in its own setting.
    if(has_uas && !started && !s->gone)
    {
        klog("usb", "%s: USB Attached SCSI does not start%s", d->name, has_classic ? ", Bulk-Only used" : "");

        if(has_classic)
            usb_control(d, USB_TYPE_INTERFACE, USB_REQUEST_SET_INTERFACE, classic.alternate, classic.number, NULL, 0);

        s->quirks      = quirk.flags;
        s->user_quirks = quirk.user;
    }

    if(!started && (!has_classic || s->gone || !start_classic(s, &classic)))
    {
        d->drivers[slot] = NULL;
        kfree(s);
        return false;
    }

    if(!started)
        for(count = 0; count < s->luns; count++) luns[count] = (uint8_t)count;

    log_quirks(s);

    s->ufi = s->protocol != USB_STORAGE_PROTOCOL_UAS && classic.subclass == USB_STORAGE_SUBCLASS_UFI;

    for(size_t i = 0; i < count; i++)
        if(luns[i] + 1 > s->luns) s->luns = (uint8_t)(luns[i] + 1);

    // UFI and SFF-8070i devices take 12 byte commands.
    bool twelve =
        s->protocol != USB_STORAGE_PROTOCOL_UAS && (s->ufi || classic.subclass == USB_STORAGE_SUBCLASS_SFF8070);

    for(size_t i = 0; i < count && !s->gone; i++) add_unit(s, luns[i], twelve);

    return true;
}