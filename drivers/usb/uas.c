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
 * @file uas.c
 * @brief USB Attached SCSI: the transport of the mass storage driver for disks that have it.
 *
 * A command goes out as a command IU on the command pipe, its data moves on the data-in or data-out pipe, and a sense
 * IU, or a response IU when the IU itself was refused, comes back on the status pipe. On USB 3 the status and the data
 * go in the stream of the command's tag, and are queued with the command IU so that the device can move them as it
 * wants; on USB 2, where there are no streams, the device says with a read ready or write ready IU when the data is
 * to move. A command that does not end in time is aborted with ABORT TASK, and its unit reset with LOGICAL UNIT RESET
 * when that fails. The SCSI layer above, in storage.c, is the one Bulk-Only Transport has.
 */

#include <base/string.h>

#include "core/log.h"
#include "msc.h"

#define IU_TIMEOUT   2000  ///< Milliseconds a command IU takes to go out on USB 2.
#define TASK_TIMEOUT 5000  ///< And a task management function to be answered.
#define UAS_STREAMS  16    ///< Streams asked for each pipe of USB 3; the tags are as many.
#define UAS_TAGS     32    ///< Tags on USB 2.

/**
 * USB 2: reads the status pipe until an IU of @p tag comes, skipping a few of other tags (a late one of a command that
 * was aborted). The bytes of the IU, or -1 on an error, -2 on a timeout.
 */
static int read_status(storage *s, uint16_t tag, uint8_t *buffer, uint32_t timeout, uas_status *status)
{
    for(int skipped = 0; skipped < 4; skipped++)
    {
        int got = usb_transfer(s->device, s->pipes.status, buffer, UAS_STATUS_LENGTH, timeout);

        if(got == -1) usb_clear_halt(s->device, s->pipes.status);
        if(got < 0) return got;
        if(!uas_parse_status(buffer, (size_t)got, status)) return -1;
        if(status->tag == tag) return got;
    }

    return -1;
}

/**
 * Sends a task management function for the task of @p task_tag (none for a logical unit reset) and waits for its
 * response IU: true when the device did it.
 */
static bool task(storage *s, uint8_t function, uint16_t task_tag, uint8_t lun)
{
    uint16_t tag = uas_tag_get(&s->tags);

    if(!tag || s->gone) return false;

    uint8_t    iu[UAS_TASK_IU_LENGTH], buffer[UAS_STATUS_LENGTH];
    uas_status status;
    int        got;

    uas_task_iu(iu, tag, function, task_tag, lun);

    if(s->streams)
    {
        usb_bulk list[2] = {
            { s->pipes.status, tag, buffer, UAS_STATUS_LENGTH, 0},
            {s->pipes.command,   0,     iu,        sizeof(iu), 0}
        };

        got = usb_transfers(s->device, list, 2, TASK_TIMEOUT);

        if(got >= 0 && (!uas_parse_status(buffer, (size_t)got, &status) || status.tag != tag)) got = -1;
    }
    else if(usb_transfer(s->device, s->pipes.command, iu, sizeof(iu), IU_TIMEOUT) != (int)sizeof(iu))
        got = -1;
    else
        got = read_status(s, tag, buffer, TASK_TIMEOUT, &status);

    uas_tag_put(&s->tags, tag);

    return got >= 0 && status.id == UAS_IU_RESPONSE &&
           (status.response == UAS_RESPONSE_COMPLETE || status.response == UAS_RESPONSE_SUCCEEDED);
}

/**
 * A command that did not end in time: ABORT TASK, then LOGICAL UNIT RESET when the device does not abort it, then the
 * pipes' halts cleared when it does neither, so that the next command finds them working.
 */
static void abort_command(storage *s, uint16_t tag, uint8_t lun)
{
    if(s->gone) return;

    klog("usb", "%s: UAS command %u timed out, aborted", s->device->name, tag);

    if(task(s, UAS_TASK_ABORT, tag, lun) || task(s, UAS_TASK_LUN_RESET, 0, lun)) return;

    klog("usb", "%s: UAS task management failed, pipes reset", s->device->name);
    usb_clear_halt(s->device, s->pipes.command);
    usb_clear_halt(s->device, s->pipes.status);
    usb_clear_halt(s->device, s->pipes.in);
    usb_clear_halt(s->device, s->pipes.out);
}

/**
 * USB 3: the status, the data and the command IU queued together, the first two in the stream of the command's tag,
 * and waited for until the status comes. The status IU's bytes, or -1, or -2 on a timeout.
 */
static int run_streams(storage *s, uint16_t tag, const uint8_t *iu, uint8_t *buffer, void *data, uint32_t length,
                       bool in, uint32_t timeout, uint32_t *moved)
{
    uint8_t  pipe = in ? s->pipes.in : s->pipes.out;
    usb_bulk list[3];
    unsigned n = 0;

    list[n++] = (usb_bulk){s->pipes.status, tag, buffer, UAS_STATUS_LENGTH, 0};

    if(length) list[n++] = (usb_bulk){pipe, tag, data, length, 0};

    list[n++] = (usb_bulk){s->pipes.command, 0, (void *)iu, UAS_COMMAND_IU_LENGTH, 0};

    int got = usb_transfers(s->device, list, n, timeout);

    if(length && list[1].moved > 0) *moved = (uint32_t)list[1].moved;

    // A stalled pipe is cleared; the status still says how the command went.
    if(length && list[1].moved == -1 && got >= 0) usb_clear_halt(s->device, pipe);
    if(list[n - 1].moved == -1) usb_clear_halt(s->device, s->pipes.command);
    if(got == -1) usb_clear_halt(s->device, s->pipes.status);

    return got;
}

/**
 * USB 2: the command IU, then the status pipe read until the status comes; a read ready or write ready IU on the way
 * moves the data. The status IU's bytes, or -1, or -2 on a timeout.
 */
static int run_usb2(storage *s, uint16_t tag, const uint8_t *iu, uint8_t *buffer, void *data, uint32_t length, bool in,
                    uint32_t timeout, uint32_t *moved, uas_status *status)
{
    if(usb_transfer(s->device, s->pipes.command, (void *)iu, UAS_COMMAND_IU_LENGTH, IU_TIMEOUT) !=
       UAS_COMMAND_IU_LENGTH)
    {
        usb_clear_halt(s->device, s->pipes.command);
        return -1;
    }

    for(bool moving = false;;)
    {
        int got = read_status(s, tag, buffer, timeout, status);

        if(got < 0) return got;
        if(status->id != UAS_IU_READ_READY && status->id != UAS_IU_WRITE_READY) return got;

        // The data, once, in the direction the command has.
        if(moving || !length || (status->id == UAS_IU_READ_READY) != in) return -1;

        uint8_t pipe = in ? s->pipes.in : s->pipes.out;
        int     n    = usb_transfer(s->device, pipe, data, length, timeout);

        if(n == -2) return -2;

        if(n < 0)
            usb_clear_halt(s->device, pipe);
        else
            *moved = (uint32_t)n;

        moving = true;
    }
}

block_status uas_command(storage *s, uint8_t lun, const uint8_t *cdb, uint8_t cdb_length, void *data, uint32_t length,
                         bool in, uint32_t timeout, uint32_t *moved, bool *failed, scsi_sense *sense, bool *sensed)
{
    *moved  = 0;
    *failed = false;
    *sensed = false;

    if(s->gone) return BLOCK_NO_MEDIA;

    uint16_t tag = uas_tag_get(&s->tags);

    if(!tag) return BLOCK_ERROR;

    uint8_t    iu[UAS_COMMAND_IU_LENGTH], buffer[UAS_STATUS_LENGTH];
    uas_status status;
    int        got;

    uas_command_iu(iu, tag, lun, cdb, cdb_length);

    if(s->streams)
    {
        got = run_streams(s, tag, iu, buffer, data, length, in, timeout, moved);

        if(got >= 0 && !uas_parse_status(buffer, (size_t)got, &status)) got = -1;
    }
    else
        got = run_usb2(s, tag, iu, buffer, data, length, in, timeout, moved, &status);

    if(got == -2) abort_command(s, tag, lun);

    uas_tag_put(&s->tags, tag);

    if(s->gone) return BLOCK_NO_MEDIA;
    if(got == -2) return BLOCK_TIMEOUT;
    if(got < 0 || status.tag != tag) return BLOCK_ERROR;

    if(status.id == UAS_IU_SENSE)
    {
        if(!status.status) return BLOCK_OK;

        *failed = true;
        *sensed = status.sense_length && scsi_parse_sense(status.sense, status.sense_length, sense);
        return BLOCK_ERROR;
    }

    // A response IU: the command IU itself was refused.
    if(status.id == UAS_IU_RESPONSE)
        klog("usb", "%s: UAS command %02x refused (response %02x)", s->device->name, cdb[0], status.response);

    return BLOCK_ERROR;
}

bool uas_start(storage *s, const usb_interface *setting)
{
    usb_device *d     = s->device;
    bool        super = usb_speed_super(d->speed);

    if(!uas_find_pipes(setting, &s->pipes)) return false;

    // USB 3's status and data pipes have streams, one for each tag.
    for(int i = 0; i < setting->endpoint_count; i++)
    {
        usb_endpoint e = setting->endpoints[i];

        if(e.type != USB_ENDPOINT_BULK || !e.pipe || e.pipe > UAS_PIPE_DATA_OUT) continue;

        e.streams = super && e.pipe != UAS_PIPE_COMMAND ? UAS_STREAMS : 0;

        if(!usb_configure_endpoint(d, &e)) return false;
    }

    uint16_t streams = 0;

    if(super)
    {
        streams = usb_streams(d, s->pipes.status);

        uint16_t in = usb_streams(d, s->pipes.in), out = usb_streams(d, s->pipes.out);

        if(in < streams) streams = in;
        if(out < streams) streams = out;

        // UAS on USB 3 has its data in streams.
        if(!streams)
        {
            klog("usb", "%s: no streams for UAS", d->name);
            return false;
        }
    }

    s->streams = super;
    uas_tags_init(&s->tags, super ? streams : UAS_TAGS);

    // The setting, after its endpoints, as Linux selects one.
    if(setting->alternate &&
       usb_control(d, USB_TYPE_INTERFACE, USB_REQUEST_SET_INTERFACE, setting->alternate, setting->number, NULL, 0) < 0)
        return false;

    s->protocol = USB_STORAGE_PROTOCOL_UAS;
    klog("usb", "%s: USB Attached SCSI%s", d->name, super ? ", streams" : "");
    return true;
}