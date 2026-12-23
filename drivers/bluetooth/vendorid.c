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
 * @file vendorid.c
 * @brief The USB Bluetooth controllers that need their vendor's setup, and whether one already had it (D377).
 *
 * The lists of IDs and of Realtek's ROM subversions are FreeBSD's (sys/netgraph/bluetooth/drivers/ubt/ng_ubt_intel.c
 * and ng_ubt_rtl.c, BSD-2-Clause), as is the way an Intel controller's state is read: the image type of Intel Read
 * Version's TLVs, or the firmware variant of the version older ones answer with.
 */

#include "vendorid.h"

#define INTEL   0x8087
#define REALTEK 0x0BDA

typedef struct
{
    uint16_t vendor, product;
} usb_id;

/// Intel's controllers of a bootloader, which loads their firmware: those of the 8260 and its successors.
static const usb_id intel_ids[] = {
    {INTEL, 0x0A2B},
    {INTEL, 0x0AAA},
    {INTEL, 0x0025},
    {INTEL, 0x0026},
    {INTEL, 0x0029},
    {INTEL, 0x0032},
    {INTEL, 0x0033},
    {INTEL, 0x0035},
    {INTEL, 0x0036},
};

/// Realtek's chips under other vendors' IDs; Realtek's own are every one of its vendor ID.
static const usb_id realtek_ids[] = {
    {0x13D3, 0x3529},
    {0x13D3, 0x3600},
    {0x04C5, 0x165C},
    {0x04CA, 0x4006},
    {0x0CB8, 0xC549},
    {0x04CA, 0x4007},
    {0x04C5, 0x1675},
    {0x0CB8, 0xC558},
    {0x13D3, 0x3587},
    {0x13D3, 0x3586},
    {0x13D3, 0x3592},
    {0x13D3, 0x3612},
    {0x0489, 0xE122},
    {0x0CB8, 0xC559},
    {0x13D3, 0x3570},
    {0x13D3, 0x3571},
    {0x13D3, 0x3572},
    {0x13D3, 0x3591},
    {0x0489, 0xE123},
    {0x0489, 0xE125},
    {0x13D3, 0x3617},
    {0x13D3, 0x3616},
    {0x0489, 0xE130},
    {0x0930, 0x021D},
    {0x13D3, 0x3394},
    {0x0489, 0xE085},
    {0x0489, 0xE08B},
    {0x04F2, 0xB49F},
    {0x13D3, 0x3410},
    {0x13D3, 0x3416},
    {0x13D3, 0x3459},
    {0x13D3, 0x3494},
    {0x7392, 0xA611},
    {0x2FF8, 0xB011},
    {0x2C4E, 0x0115},
    {0x2357, 0x0604},
    {0x0B05, 0x190E},
    {0x2550, 0x8761},
    {0x6655, 0x8771},
    {0x7392, 0xC611},
    {0x2B89, 0x8761},
    {0x0B05, 0x17DC},
    {0x13D3, 0x3414},
    {0x13D3, 0x3458},
    {0x13D3, 0x3461},
    {0x13D3, 0x3462},
    {0x13D3, 0x3526},
    {0x0B05, 0x185C},
    {0x04CA, 0x4005},
    {0x04C5, 0x161F},
    {0x0B05, 0x18EF},
    {0x13D3, 0x3548},
    {0x13D3, 0x3549},
    {0x13D3, 0x3553},
    {0x13D3, 0x3555},
    {0x2FF8, 0x3051},
    {0x1358, 0xC123},
    {0x0CB5, 0xC547},
};

/// The LMP subversions of Realtek's ROMs, which a patch changes: the chips' project numbers.
static const uint16_t realtek_roms[] = {0x8703, 0x1200, 0x8723, 0x8821, 0x8761, 0x8822, 0x8852, 0x8851, 0x8922};

static bool listed(const usb_id *ids, size_t count, uint16_t vendor, uint16_t product)
{
    for(size_t i = 0; i < count; i++)
        if(ids[i].vendor == vendor && ids[i].product == product) return true;

    return false;
}

bt_vendor_kind bt_vendor_kind_of(uint16_t vendor, uint16_t product)
{
    if(listed(intel_ids, sizeof(intel_ids) / sizeof(intel_ids[0]), vendor, product)) return BT_VENDOR_INTEL;

    if(vendor == REALTEK || listed(realtek_ids, sizeof(realtek_ids) / sizeof(realtek_ids[0]), vendor, product))
        return BT_VENDOR_REALTEK;

    return BT_VENDOR_NONE;
}

const char *bt_vendor_driver(bt_vendor_kind kind)
{
    switch(kind)
    {
        case BT_VENDOR_INTEL:
            return "BTINTEL.SYS";
        case BT_VENDOR_REALTEK:
            return "BTRTL.SYS";
        default:
            return NULL;
    }
}

int bt_vendor_intel_operational(const uint8_t *reply, size_t length)
{
    if(length < 1 || reply[0] != 0) return -1;

    // The version of before the TLVs: status, platform 37h, variant, revision, firmware variant...
    if(length == 10 && reply[1] == 0x37) return reply[4] == 0x23 ? 1 : reply[4] == 0x06 ? 0 : -1;

    for(size_t at = 1; at + 2 <= length;)
    {
        uint8_t type = reply[at], size = reply[at + 1];

        if(at + 2 + size > length) break;

        if(type == BT_VENDOR_INTEL_TLV_IMAGE && size == 1)
            return reply[at + 2] == 0x03 ? 1 : reply[at + 2] == 0x01 ? 0 : -1;

        at += 2 + (size_t)size;
    }

    return -1;
}

bool bt_vendor_realtek_rom(const uint8_t *reply, size_t length)
{
    if(length < 9 || reply[0] != 0) return false;

    uint16_t subversion = (uint16_t)(reply[7] | reply[8] << 8);

    for(size_t i = 0; i < sizeof(realtek_roms) / sizeof(realtek_roms[0]); i++)
        if(realtek_roms[i] == subversion) return true;

    return false;
}