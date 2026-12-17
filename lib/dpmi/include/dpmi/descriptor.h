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
 * @file descriptor.h
 * @brief Segment descriptors of DPMI clients: what they may be, and their base and limit.
 *
 * A DPMI client describes its segments with 8-byte descriptors in the LDT (D099). The host takes only what keeps the
 * client in ring 3: code and data descriptors of privilege level 3, never system descriptors such as call gates, and
 * no 64-bit code segments.
 */

#ifndef DOS64_LIB_DPMI_DESCRIPTOR_H
#define DOS64_LIB_DPMI_DESCRIPTOR_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define DPMI_LDT_ENTRIES 8192  ///< The entries an LDT can have.

    /// The kinds of segment a selector is loaded as.
    typedef enum
    {
        DPMI_SEGMENT_CODE,   ///< CS: a code segment.
        DPMI_SEGMENT_STACK,  ///< SS: a writable data segment.
        DPMI_SEGMENT_DATA,   ///< DS, ES, FS or GS: a data segment, or a readable code segment.
    } dpmi_segment_kind;

    /** True when a client may put @p descriptor in its LDT: not present, or a code or data segment of DPL 3. */
    bool dpmi_descriptor_allowed(uint64_t descriptor);

    /** True when @p descriptor, present and allowed, may be loaded as a segment of @p kind. */
    bool dpmi_descriptor_loadable(uint64_t descriptor, dpmi_segment_kind kind);

    /** The segment's base address. */
    uint32_t dpmi_descriptor_base(uint64_t descriptor);

    /** The segment's last valid offset, its granularity applied. */
    uint32_t dpmi_descriptor_limit(uint64_t descriptor);

    /** True for a 32-bit segment: its D/B bit is set. */
    bool dpmi_descriptor_32bit(uint64_t descriptor);

    /** A present, accessed, DPL 3 code (@p code) or writable data descriptor of @p base and @p limit, byte-granular
     * up to 1 MiB and page-granular above, 32-bit when @p big. */
    uint64_t dpmi_descriptor_make(uint32_t base, uint32_t limit, bool code, bool big);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_LIB_DPMI_DESCRIPTOR_H