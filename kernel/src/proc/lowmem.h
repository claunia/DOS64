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
 * @file lowmem.h
 * @brief DOS memory: aliases of a program's blocks in the first 4 GiB.
 *
 * The first 4 GiB of the address space are kept for 16- and 32-bit DOS programs. The VDM maps its guest RAM there,
 * at linear address 0, as a second mapping of a block it allocated (D098), so that a DPMI client running natively
 * sees the memory at the addresses it has in the VDM. Pages of a block can be shown too, as the VDM shows the
 * emulated adapter's video memory where a client draws (D375). An alias lasts until it is removed, its pages are
 * freed, or its owner ends.
 */

#ifndef DOS64_KERNEL_PROC_LOWMEM_H
#define DOS64_KERNEL_PROC_LOWMEM_H

#include <stdint.h>

/** Registers DOS64_SYS_MAP_LOW, DOS64_SYS_UNMAP_LOW, DOS64_SYS_UNMAP_LOW_PAGES and DOS64_SYS_MAP_LOW_PAGES. */
void lowmem_syscalls_init(void);

/** Removes the aliases of any of the pages from @p start, before they are freed. */
void lowmem_release(uint64_t start, uint64_t pages);

#endif  // DOS64_KERNEL_PROC_LOWMEM_H