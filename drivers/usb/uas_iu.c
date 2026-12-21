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
 * @file uas_iu.c
 * @brief USB Attached SCSI's information units, pipes, tags and quirks: what touches no device.
 *
 * Written from T10's UAS-2 and the USB-IF's USB Attached SCSI Protocol. The multi-byte fields of the IUs are big
 * endian.
 */

#include <base/string.h>

#include "uas.h"

/**
 * The devices whose UAS is known not to work, by vendor and product: they are driven through Bulk-Only Transport,
 * which they offer in another alternate setting. Linux keeps such a list too (its unusual_uas.h and the
 * US_FL_IGNORE_UAS quirk); a device goes here once it is seen to fail with DOS64.
 */
static const struct
{
    uint16_t vendor, product;
} broken[] = {
    {0, 0}, // The end of the list.
};

void uas_command_iu(uint8_t iu[UAS_COMMAND_IU_LENGTH], uint16_t tag, uint8_t lun, const uint8_t *cdb,
                    uint8_t cdb_length)
{
    if(cdb_length > 16) cdb_length = 16;

    base_memset(iu, 0, UAS_COMMAND_IU_LENGTH);
    iu[0] = UAS_IU_COMMAND;
    iu[2] = (uint8_t)(tag >> 8);
    iu[3] = (uint8_t)tag;
    iu[4] = 0;    // Priority 0, simple task attribute.
    iu[6] = 0;    // No additional CDB bytes.
    iu[9] = lun;  // A single level LUN, peripheral device addressing.
    base_memcpy(iu + 16, cdb, cdb_length);
}

void uas_task_iu(uint8_t iu[UAS_TASK_IU_LENGTH], uint16_t tag, uint8_t function, uint16_t task_tag, uint8_t lun)
{
    base_memset(iu, 0, UAS_TASK_IU_LENGTH);
    iu[0] = UAS_IU_TASK;
    iu[2] = (uint8_t)(tag >> 8);
    iu[3] = (uint8_t)tag;
    iu[4] = function;
    iu[6] = (uint8_t)(task_tag >> 8);
    iu[7] = (uint8_t)task_tag;
    iu[9] = lun;
}

bool uas_parse_status(const uint8_t *iu, size_t length, uas_status *out)
{
    base_memset(out, 0, sizeof(*out));

    if(length < 4) return false;

    out->id  = iu[0];
    out->tag = (uint16_t)(iu[2] << 8 | iu[3]);

    switch(iu[0])
    {
        case UAS_IU_SENSE:
        {
            if(length < 16) return false;

            uint16_t sense = (uint16_t)(iu[14] << 8 | iu[15]);

            out->status       = iu[6];
            out->sense        = iu + 16;
            out->sense_length = sense < length - 16 ? sense : (uint16_t)(length - 16);
            return true;
        }
        case UAS_IU_RESPONSE:
            if(length < 8) return false;

            out->response = iu[7];
            return true;
        case UAS_IU_READ_READY:
        case UAS_IU_WRITE_READY:
            return true;
        default:
            return false;
    }
}

bool uas_find_pipes(const usb_interface *setting, uas_pipes *pipes)
{
    base_memset(pipes, 0, sizeof(*pipes));

    for(int i = 0; i < setting->endpoint_count; i++)
    {
        const usb_endpoint *e  = &setting->endpoints[i];
        bool                in = e->address & 0x80;

        if(e->type != USB_ENDPOINT_BULK) continue;

        if(e->pipe == UAS_PIPE_COMMAND && !in)
            pipes->command = e->address;
        else if(e->pipe == UAS_PIPE_STATUS && in)
            pipes->status = e->address;
        else if(e->pipe == UAS_PIPE_DATA_IN && in)
            pipes->in = e->address;
        else if(e->pipe == UAS_PIPE_DATA_OUT && !in)
            pipes->out = e->address;
    }

    return pipes->command && pipes->status && pipes->in && pipes->out;
}

void uas_tags_init(uas_tags *tags, uint16_t count)
{
    tags->count = count > UAS_MAX_TAGS ? UAS_MAX_TAGS : count;
    tags->next  = 1;
    tags->used  = 0;
}

uint16_t uas_tag_get(uas_tags *tags)
{
    for(uint16_t i = 0; i < tags->count; i++)
    {
        uint16_t tag = tags->next;

        tags->next = tag == tags->count ? 1 : (uint16_t)(tag + 1);

        if(!(tags->used & 1ULL << (tag - 1)))
        {
            tags->used |= 1ULL << (tag - 1);
            return tag;
        }
    }

    return 0;
}

void uas_tag_put(uas_tags *tags, uint16_t tag)
{
    if(tag && tag <= tags->count) tags->used &= ~(1ULL << (tag - 1));
}

size_t uas_parse_report_luns(const uint8_t *data, size_t length, uint8_t *luns, size_t max)
{
    if(length < 8) return 0;

    size_t listed = (size_t)data[0] << 24 | (size_t)data[1] << 16 | (size_t)data[2] << 8 | data[3];
    size_t count  = 0;

    for(size_t at = 8; at + 8 <= length && at < 8 + listed && count < max; at += 8)
    {
        const uint8_t *l = data + at;

        // Peripheral device addressing (method 0, bus 0) or flat space (method 1); the levels below must be empty.
        bool     flat = (l[0] & 0xC0) == 0x40;
        uint16_t lun  = flat ? (uint16_t)((l[0] & 0x3F) << 8 | l[1]) : l[1];

        if(((l[0] & 0xC0) != 0 && !flat) || (!flat && l[0]) || lun >= 16) continue;

        bool rest = false;

        for(int i = 2; i < 8; i++) rest |= l[i] != 0;

        if(!rest) luns[count++] = (uint8_t)lun;
    }

    return count;
}

bool uas_broken(uint16_t vendor, uint16_t product)
{
    for(size_t i = 0; broken[i].vendor; i++)
        if(broken[i].vendor == vendor && broken[i].product == product) return true;

    return false;
}