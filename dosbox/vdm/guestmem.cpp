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
 * @file guestmem.cpp
 * @brief The emulated PC's RAM, which DOS64 also shows at linear address 0 (D098).
 *
 * DOSBox keeps its guest RAM in a vector of pages; on DOS64 the vector's storage comes from here (DOSBox patch 0016):
 * one page-aligned block of DOS64 memory, shown a second time at linear address 0 with DOS64_SYS_MAP_LOW. DOSBox
 * reads and writes it where it allocated it, and a DPMI client running natively on the CPU sees the same memory at
 * the linear addresses it has in the emulated PC. The alias goes with the block.
 */

#include <dos64/dos64.h>

#include <cstddef>
#include <cstdint>

void *VDM_GuestMemoryAllocate(size_t bytes)
{
    void *block = dos64_allocate(bytes, DOS64_MEMORY_ZERO);

    if(DOS64_FAILED(block)) return nullptr;

    // Without the alias the VDM still runs every program emulated; only the native DPMI host needs it.
    if(dos64_map_low(block, 0) < 0)
        dos64_log("vdm", "the guest RAM cannot be shown at linear address 0");
    else if(bytes > 0xC0000)
        // The VGA's memory is the emulated card's, not these RAM pages: a DPMI client reaches it through the emulated
        // CPU, which the faults there make the DPMI host use (D101).
        dos64_unmap_low_pages(0xA0000, 0x20);

    return block;
}

void VDM_GuestMemoryFree(void *memory) { dos64_free(memory); }