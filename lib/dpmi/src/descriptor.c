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
 * @file descriptor.c
 * @brief Segment descriptors of DPMI clients: what they may be, and their base and limit.
 */

#include <dpmi/descriptor.h>

#define ACCESS_ACCESSED 0x01
#define ACCESS_RW       0x02  ///< Writable for data, readable for code.
#define ACCESS_CODE     0x08
#define ACCESS_S        0x10  ///< A code or data segment, not a system one.
#define ACCESS_DPL3     0x60
#define ACCESS_PRESENT  0x80
#define FLAG_LONG       0x2  ///< L: a 64-bit code segment.
#define FLAG_BIG        0x4  ///< D/B: 32-bit.
#define FLAG_GRANULAR   0x8  ///< G: the limit counts 4 KiB pages.

static uint8_t access(uint64_t descriptor) { return (uint8_t)(descriptor >> 40); }

static uint8_t flags(uint64_t descriptor) { return (uint8_t)(descriptor >> 52) & 0xF; }

bool dpmi_descriptor_allowed(uint64_t descriptor)
{
    uint8_t a = access(descriptor);

    // A descriptor that is not present cannot be loaded, whatever else it says; DPMI clients keep free ones so.
    if(!(a & ACCESS_PRESENT)) return true;

    if(!(a & ACCESS_S) || (a & ACCESS_DPL3) != ACCESS_DPL3) return false;

    return !((a & ACCESS_CODE) && (flags(descriptor) & FLAG_LONG));
}

bool dpmi_descriptor_loadable(uint64_t descriptor, dpmi_segment_kind kind)
{
    uint8_t a = access(descriptor);

    if(!(a & ACCESS_PRESENT) || !dpmi_descriptor_allowed(descriptor)) return false;

    switch(kind)
    {
        case DPMI_SEGMENT_CODE:
            return a & ACCESS_CODE;
        case DPMI_SEGMENT_STACK:
            return !(a & ACCESS_CODE) && (a & ACCESS_RW);
        case DPMI_SEGMENT_DATA:
        default:
            return !(a & ACCESS_CODE) || (a & ACCESS_RW);
    }
}

uint32_t dpmi_descriptor_base(uint64_t descriptor)
{ return (uint32_t)((descriptor >> 16) & 0xFFFFFF) | (uint32_t)((descriptor >> 56) & 0xFF) << 24; }

uint32_t dpmi_descriptor_limit(uint64_t descriptor)
{
    uint32_t limit = (uint32_t)(descriptor & 0xFFFF) | (uint32_t)((descriptor >> 48) & 0xF) << 16;

    return flags(descriptor) & FLAG_GRANULAR ? limit << 12 | 0xFFF : limit;
}

bool dpmi_descriptor_32bit(uint64_t descriptor) { return flags(descriptor) & FLAG_BIG; }

uint64_t dpmi_descriptor_make(uint32_t base, uint32_t limit, bool code, bool big)
{
    unsigned f = big ? FLAG_BIG : 0;

    if(limit > 0xFFFFF)
    {
        f |= FLAG_GRANULAR;
        limit >>= 12;
    }

    uint8_t a = ACCESS_PRESENT | ACCESS_DPL3 | ACCESS_S | ACCESS_RW | ACCESS_ACCESSED | (code ? ACCESS_CODE : 0);

    return (uint64_t)(limit & 0xFFFF) | (uint64_t)(base & 0xFFFFFF) << 16 | (uint64_t)a << 40 |
           (uint64_t)((limit >> 16) & 0xF) << 48 | (uint64_t)f << 52 | (uint64_t)(base >> 24) << 56;
}