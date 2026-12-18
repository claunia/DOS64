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
 * @file firmware.c
 * @brief Checks and runs Realtek's firmware programs from linux-firmware's rtl_nic files (D134).
 *
 * The new format starts with a zero, a 32-character version, where the program starts and how many operations it has,
 * and a checksum byte that makes the bytes of the whole file add up to 0. A file without the zero is all program, as
 * the first ones were. Each operation has its code in the top 4 bits, a register or a count in the next 12, and a
 * value in the low 16. Jumps and skips are checked to stay in the program before it runs.
 */

#include "firmware.h"

#include <linux/delay.h>
#include <linux/kernel.h>

#define HEADER_BYTES 45  ///< magic (4), version (32), start (4), length (4), checksum (1).

enum
{
    OP_READ            = 0x0,  ///< previous = read(reg); count++
    OP_OR              = 0x1,  ///< previous |= value
    OP_AND             = 0x2,  ///< previous &= value
    OP_JUMP_BACK       = 0x3,  ///< back reg operations
    OP_SWITCH          = 0x4,  ///< value 0: the PHY's registers; 1: the MAC's
    OP_CLEAR_COUNT     = 0x7,  ///< count = 0
    OP_WRITE           = 0x8,  ///< write(reg, value)
    OP_SKIP_IF_COUNT   = 0x9,  ///< skip one when count == value
    OP_SKIP_IF_EQUAL   = 0xA,  ///< skip reg when previous == value
    OP_SKIP_IF_UNEQUAL = 0xB,  ///< skip reg when previous != value
    OP_WRITE_PREVIOUS  = 0xC,  ///< write(reg, previous)
    OP_SKIP            = 0xD,  ///< skip reg
    OP_DELAY           = 0xE,  ///< wait value milliseconds
};

static u32 le32_at(const u8 *p) { return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }

/** True when every jump and skip of the program stays in it and every operation is known. */
static bool valid(const rtl_fw *fw, bool has_mac)
{
    for(size_t i = 0; i < fw->length; i++)
    {
        u32    op  = le32_to_cpu(fw->code[i]);
        size_t reg = (op >> 16) & 0x0FFF;

        switch(op >> 28)
        {
            case OP_READ:
            case OP_OR:
            case OP_AND:
            case OP_CLEAR_COUNT:
            case OP_WRITE:
            case OP_WRITE_PREVIOUS:
            case OP_DELAY:
                break;
            case OP_SWITCH:
                if((op & 0xFFFF) > 1 || ((op & 0xFFFF) == 1 && !has_mac)) return false;
                break;
            case OP_JUMP_BACK:
                if(reg > i) return false;
                break;
            case OP_SKIP_IF_COUNT:
                if(i + 2 > fw->length) return false;
                break;
            case OP_SKIP_IF_EQUAL:
            case OP_SKIP_IF_UNEQUAL:
            case OP_SKIP:
                if(i + 1 + reg > fw->length) return false;
                break;
            default:
                return false;
        }
    }

    return true;
}

int rtl_fw_load(rtl_fw *fw, const char *name, struct device *device)
{
    *fw = (rtl_fw){0};

    int r = request_firmware(&fw->file, name, device);

    if(r) return r;

    const u8 *data = fw->file->data;
    size_t    size = fw->file->size;

    if(size < 4) goto bad;

    if(le32_at(data) == 0)
    {
        if(size < HEADER_BYTES) goto bad;

        u8 sum = 0;

        for(size_t i = 0; i < size; i++) sum = (u8)(sum + data[i]);

        size_t start  = le32_at(data + 36);
        size_t length = le32_at(data + 40);

        if(sum || start % 4 || start < HEADER_BYTES || start > size || length > (size - start) / 4) goto bad;

        memcpy(fw->version, data + 4, 32);
        fw->code   = (const __le32 *)(data + start);
        fw->length = length;
    }
    else
    {
        if(size % 4) goto bad;

        strscpy(fw->version, name, sizeof(fw->version));
        fw->code   = (const __le32 *)data;
        fw->length = size / 4;
    }

    // Whether the MAC may be switched to is the driver's; checked again with its access when the program runs.
    if(!valid(fw, true)) goto bad;

    return 0;

bad:
    dev_err(device, "firmware %s is not valid", name);
    rtl_fw_release(fw);
    return -EINVAL;
}

void rtl_fw_run(const rtl_fw *fw, const rtl_fw_access *access)
{
    u16 (*read)(void *, unsigned)        = access->phy_read;
    void (*write)(void *, unsigned, u16) = access->phy_write;
    u32 previous                         = 0;
    u32 count                            = 0;

    if(!fw->code || !valid(fw, access->mac_read != NULL)) return;

    for(size_t i = 0; i < fw->length; i++)
    {
        u32      op    = le32_to_cpu(fw->code[i]);
        unsigned reg   = (op >> 16) & 0x0FFF;
        u16      value = (u16)op;

        switch(op >> 28)
        {
            case OP_READ:
                previous = read(access->context, reg);
                count++;
                break;
            case OP_OR:
                previous |= value;
                break;
            case OP_AND:
                previous &= value;
                break;
            case OP_JUMP_BACK:
                i -= reg + 1;  // The loop's increment brings it to i - reg.
                break;
            case OP_SWITCH:
                read  = value ? access->mac_read : access->phy_read;
                write = value ? access->mac_write : access->phy_write;
                break;
            case OP_CLEAR_COUNT:
                count = 0;
                break;
            case OP_WRITE:
                write(access->context, reg, value);
                break;
            case OP_SKIP_IF_COUNT:
                if(count == value) i++;
                break;
            case OP_SKIP_IF_EQUAL:
                if(previous == value) i += reg;
                break;
            case OP_SKIP_IF_UNEQUAL:
                if(previous != value) i += reg;
                break;
            case OP_WRITE_PREVIOUS:
                write(access->context, reg, (u16)previous);
                break;
            case OP_SKIP:
                i += reg;
                break;
            case OP_DELAY:
                mdelay(value);
                break;
        }
    }
}

void rtl_fw_release(rtl_fw *fw)
{
    release_firmware(fw->file);
    *fw = (rtl_fw){0};
}