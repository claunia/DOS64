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
 * @file quirks.c
 * @brief USB mass storage quirks: the table of the devices that need them, and what touches no device of each.
 *
 * The table, usb_quirks.inc, is generated when the kernel is built from Linux's lists of unusual devices by
 * tools/usb/mkquirks.py; the meanings of the quirks are DOS64's, in quirks.h.
 */

#include <base/format.h>
#include <base/string.h>

#include "quirks.h"

#include "usb_quirks.inc"

/// The SCSI commands the quirks are about, beside lib/usb's.
#define PREVENT_ALLOW  0x1E
#define WRITE_SAME_10  0x41
#define READ_DISC_INFO 0x51
#define ATA_PASS_16    0x85
#define WRITE_SAME_16  0x93
#define ATA_PASS_12    0xA1
#define MAINTENANCE_IN 0xA3
#define REPORT_OPCODES 0x0C  ///< MAINTENANCE IN's service action.
#define WRITE_10       0x2A
#define WRITE_12       0xAA
#define WRITE_16       0x8A
#define FUA            0x08  ///< In byte 1 of a WRITE.

const usb_quirk_entry *usb_quirk_table(size_t *count)
{
    *count = sizeof(quirk_table) / sizeof(quirk_table[0]);
    return quirk_table;
}

#ifdef USB_QUIRK_STATISTICS
const usb_quirk_statistic *usb_quirk_statistics(size_t *count, usb_quirk_counts *counts)
{
    *counts = (usb_quirk_counts){USB_QUIRK_COUNT_ENTRIES,
                                 USB_QUIRK_COUNT_KEPT,
                                 USB_QUIRK_COUNT_UAS,
                                 USB_QUIRK_COUNT_CLASS,
                                 USB_QUIRK_COUNT_SKIPPED_INIT,
                                 USB_QUIRK_COUNT_SKIPPED_SUBCLASS,
                                 USB_QUIRK_COUNT_SKIPPED_TRANSPORT};
    *count  = sizeof(quirk_statistics) / sizeof(quirk_statistics[0]);
    return quirk_statistics;
}
#endif

bool usb_quirk_find(uint16_t vendor, uint16_t product, uint16_t release, bool uas, usb_quirk *quirk)
{
    quirk->flags    = 0;
    quirk->subclass = quirk->protocol = USB_QUIRK_OWN;

    for(size_t i = 0; i < sizeof(quirk_table) / sizeof(quirk_table[0]); i++)
    {
        const usb_quirk_entry *e = &quirk_table[i];

        if(e->vendor != vendor || e->product != product || release < e->release_min || release > e->release_max ||
           (uas && !e->uas))
            continue;

        quirk->flags    = e->flags;
        quirk->subclass = e->subclass;
        quirk->protocol = e->protocol;
        return true;
    }

    return false;
}

bool usb_quirk_no_uas(uint16_t vendor, uint16_t product, uint16_t release)
{
    usb_quirk all, uas;

    usb_quirk_find(vendor, product, release, false, &all);
    usb_quirk_find(vendor, product, release, true, &uas);

    return (all.flags | uas.flags) & USB_QUIRK_NO_UAS;
}

void usb_quirk_names(uint32_t flags, char *buffer, size_t size)
{
    static const char *const names[] = {"NO_UAS",         "IGNORE",        "SINGLE_LUN",       "NO_REPORT_LUNS",
                                        "SLOW",           "CBW_32",        "ANY_TAG",          "NO_RESIDUE",
                                        "CAPACITY_COUNT", "CAPACITY_ODD",  "CAPACITY_OK",      "NO_CAPACITY_16",
                                        "CAPACITY_16",    "NO_MODE_SENSE", "FIRST_READ",       "NO_INQUIRY",
                                        "SYNC_WRITES",    "WRITE_CACHE",   "SENSE_AFTER_SYNC", "SENSE_ANY",
                                        "SENSE_18",       "MAX_64",        "MAX_240",          "MAX_PAGE",
                                        "NO_LOCK",        "NO_FUA",        "NO_ATA_PASS",      "NO_REPORT_OPCODES",
                                        "NO_WRITE_SAME",  "NO_DISC_INFO",  "OVERRIDE"};
    size_t                   used    = 0;

    if(!size) return;

    buffer[0] = 0;

    for(unsigned bit = 0; bit < sizeof(names) / sizeof(names[0]); bit++)
    {
        if(!(flags & 1u << bit)) continue;

        int n = base_snprintf(buffer + used, size - used, "%s%s", used ? ", " : "", names[bit]);

        if(n < 0 || (size_t)n >= size - used)
        {
            buffer[used] = 0;
            return;
        }

        used += (size_t)n;
    }

    if(!used) base_snprintf(buffer, size, "none");
}

bool usb_quirk_answers(uint32_t flags, const uint8_t *cdb, uint8_t length, bool *refused)
{
    *refused = false;

    if(!length) return false;

    switch(cdb[0])
    {
        case PREVENT_ALLOW:
            // The device cannot lock its media: the lock is taken as done.
            return flags & USB_QUIRK_NO_LOCK;
        case ATA_PASS_12:
        case ATA_PASS_16:
            *refused = flags & USB_QUIRK_NO_ATA_PASS;
            break;
        case MAINTENANCE_IN:
            *refused = (flags & USB_QUIRK_NO_REPORT_OPCODES) && length > 1 && (cdb[1] & 0x1F) == REPORT_OPCODES;
            break;
        case WRITE_SAME_10:
        case WRITE_SAME_16:
            *refused = flags & USB_QUIRK_NO_WRITE_SAME;
            break;
        case READ_DISC_INFO:
            *refused = flags & USB_QUIRK_NO_DISC_INFO;
            break;
        default:
            break;
    }

    return *refused;
}

bool usb_quirk_clear_fua(uint32_t flags, uint8_t *cdb, uint8_t length)
{
    if(!(flags & USB_QUIRK_NO_FUA) || length < 2) return false;
    if(cdb[0] != WRITE_10 && cdb[0] != WRITE_12 && cdb[0] != WRITE_16) return false;
    if(!(cdb[1] & FUA)) return false;

    cdb[1] &= (uint8_t)~FUA;
    return true;
}

uint64_t usb_quirk_capacity(uint32_t flags, uint64_t blocks)
{
    // READ CAPACITY gives the last block; a device that gives the count instead has one block too many here.
    if(blocks > 1 && (flags & USB_QUIRK_CAPACITY_COUNT || (flags & USB_QUIRK_CAPACITY_ODD && blocks & 1))) blocks--;

    return blocks;
}

uint32_t usb_quirk_max_transfer(uint32_t flags, uint32_t most, uint32_t block_size)
{
    uint32_t cap = most;

    if(flags & USB_QUIRK_MAX_64 && 64 * block_size < cap) cap = 64 * block_size;
    if(flags & USB_QUIRK_MAX_240 && 240 * block_size < cap) cap = 240 * block_size;
    if(flags & USB_QUIRK_MAX_PAGE && 4096 < cap) cap = 4096;

    return cap < block_size ? block_size : cap;
}