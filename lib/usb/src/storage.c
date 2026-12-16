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
 * @brief USB mass storage: Bulk-Only Transport wrappers, and the SCSI commands its disks understand.
 */

#include <base/string.h>
#include <usb/storage.h>

#define CBW_SIGNATURE 0x43425355u  // "USBC"
#define CSW_SIGNATURE 0x53425355u  // "USBS"

static void put32le(uint8_t *p, uint32_t v)
{
    for(int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i));
}

static uint32_t get32le(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static void put32be(uint8_t *p, uint32_t v)
{
    for(int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (24 - 8 * i));
}

static uint32_t get32be(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

void usb_bot_cbw(uint8_t cbw[USB_BOT_CBW_LENGTH], uint32_t tag, uint32_t length, bool in, uint8_t lun,
                 const uint8_t *cdb, uint8_t cdb_length)
{
    if(cdb_length > 16) cdb_length = 16;

    base_memset(cbw, 0, USB_BOT_CBW_LENGTH);
    put32le(cbw, CBW_SIGNATURE);
    put32le(cbw + 4, tag);
    put32le(cbw + 8, length);
    cbw[12] = in ? 0x80 : 0;
    cbw[13] = lun & 15;
    cbw[14] = cdb_length;
    base_memcpy(cbw + 15, cdb, cdb_length);
}

usb_bot_status usb_bot_csw(const uint8_t *csw, size_t got, uint32_t tag, uint32_t *residue)
{
    if(got != USB_BOT_CSW_LENGTH || get32le(csw) != CSW_SIGNATURE || get32le(csw + 4) != tag) return USB_BOT_INVALID;

    *residue = get32le(csw + 8);

    switch(csw[12])
    {
        case 0:
            return USB_BOT_PASSED;
        case 1:
            return USB_BOT_FAILED;
        case 2:
            return USB_BOT_PHASE_ERROR;
        default:
            return USB_BOT_INVALID;
    }
}

uint8_t scsi_read_write(uint8_t cdb[16], bool write, uint64_t lba, uint32_t count, uint8_t min_length)
{
    uint8_t length;

    base_memset(cdb, 0, 16);

    if(lba + count <= 0x100000000ULL && count <= 0xFFFF)
    {
        cdb[0] = write ? SCSI_WRITE_10 : SCSI_READ_10;
        put32be(cdb + 2, (uint32_t)lba);
        cdb[7] = (uint8_t)(count >> 8);
        cdb[8] = (uint8_t)count;
        length = 10;
    }
    else
    {
        cdb[0] = write ? SCSI_WRITE_16 : SCSI_READ_16;
        put32be(cdb + 2, (uint32_t)(lba >> 32));
        put32be(cdb + 6, (uint32_t)lba);
        put32be(cdb + 10, count);
        length = 16;
    }

    return length < min_length ? min_length : length;
}

static bool block_size_valid(uint32_t size) { return size >= 512 && size <= 65536 && !(size & (size - 1)); }

bool scsi_capacity_10(const uint8_t data[8], scsi_capacity *capacity)
{
    uint32_t last = get32be(data);

    if(last == 0xFFFFFFFFu) return false;

    capacity->blocks     = (uint64_t)last + 1;
    capacity->block_size = get32be(data + 4);

    return block_size_valid(capacity->block_size);
}

bool scsi_capacity_16(const uint8_t data[12], scsi_capacity *capacity)
{
    uint64_t last = (uint64_t)get32be(data) << 32 | get32be(data + 4);

    if(last == UINT64_MAX) return false;

    capacity->blocks     = last + 1;
    capacity->block_size = get32be(data + 8);

    return block_size_valid(capacity->block_size);
}

/** Copies @p length bytes of an ASCII field, trimmed of trailing blanks. */
static void field(char *out, const uint8_t *in, size_t length)
{
    for(size_t i = 0; i < length; i++) out[i] = in[i] >= 0x20 && in[i] < 0x7F ? (char)in[i] : ' ';

    while(length && out[length - 1] == ' ') length--;

    out[length] = '\0';
}

bool scsi_parse_inquiry(const uint8_t *data, size_t length, scsi_inquiry *inquiry)
{
    // Qualifier 3: no unit there.
    if(length < 36 || (data[0] >> 5) == 3) return false;

    inquiry->type      = data[0] & 0x1F;
    inquiry->removable = data[1] & 0x80;
    field(inquiry->vendor, data + 8, 8);
    field(inquiry->product, data + 16, 16);

    return inquiry->type != 0x1F;
}

bool scsi_parse_sense(const uint8_t *data, size_t length, scsi_sense *sense)
{
    if(length < 1) return false;

    switch(data[0] & 0x7F)
    {
        case 0x70:
        case 0x71:
            if(length < 3) return false;

            sense->key  = data[2] & 15;
            sense->asc  = length > 12 ? data[12] : 0;
            sense->ascq = length > 13 ? data[13] : 0;
            return true;
        case 0x72:
        case 0x73:
            if(length < 4) return false;

            sense->key  = data[1] & 15;
            sense->asc  = data[2];
            sense->ascq = data[3];
            return true;
        default:
            return false;
    }
}

size_t scsi_parse_format_capacities(const uint8_t *data, size_t length, scsi_format_capacity *out, size_t max)
{
    if(length < 4) return 0;

    size_t list = data[3], count = 0;

    for(size_t at = 4; at + 8 <= length && at + 8 <= 4 + list && count < max; at += 8)
    {
        const uint8_t *d = data + at;

        out[count] = (scsi_format_capacity){.blocks     = get32be(d),
                                            .block_size = (uint32_t)d[5] << 16 | d[6] << 8 | d[7],
                                            .kind       = count ? 0 : (uint8_t)(d[4] & 3)};
        count++;
    }

    return count;
}

void ufi_format_track(uint8_t cdb[12], uint8_t parameters[12], uint8_t track, uint8_t head, uint32_t blocks,
                      uint32_t block_size)
{
    base_memset(cdb, 0, 12);
    base_memset(parameters, 0, 12);

    // FmtData, and the defect list in the format UFI defines (7).
    cdb[0] = SCSI_FORMAT_UNIT;
    cdb[1] = 0x17;
    cdb[2] = track;
    cdb[8] = 12;

    // FOV, DCRT (no certification), SingleTrack, and the side.
    parameters[1] = (uint8_t)(0xA0 | 0x10 | (head & 1));
    parameters[3] = 8;
    put32be(parameters + 4, blocks);
    parameters[9]  = (uint8_t)(block_size >> 16);
    parameters[10] = (uint8_t)(block_size >> 8);
    parameters[11] = (uint8_t)block_size;
}