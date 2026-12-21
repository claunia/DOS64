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
 * @file vmm.h
 * @brief Virtual memory manager: the kernel's page tables.
 */

#ifndef DOS64_KERNEL_MM_VMM_H
#define DOS64_KERNEL_MM_VMM_H

#include <stdbool.h>
#include <stdint.h>

/// Mapping flags. Without VMM_EXECUTE a page cannot be executed; without VMM_WRITE it is read only.
#define VMM_WRITE           0x01
#define VMM_USER            0x02
#define VMM_EXECUTE         0x04
#define VMM_UNCACHED        0x08  ///< For device registers.
#define VMM_WRITE_COMBINING 0x10  ///< For framebuffers.

/**
 * Takes over the loader's page tables: enables no-execute pages, sets up the page attribute table for write
 * combining, and removes the identity map of the lower half.
 */
void vmm_init(void);

/** Maps @p pages pages at @p virtual_ to @p physical. Fails, changing nothing, if any of them is already mapped. */
bool vmm_map(uint64_t virtual_, uint64_t physical, uint64_t pages, unsigned flags);

/** Unmaps pages. Pages that are not mapped are skipped. */
void vmm_unmap(uint64_t virtual_, uint64_t pages);

/** Changes the flags of mapped pages. Fails if any of them is not mapped. */
bool vmm_protect(uint64_t virtual_, uint64_t pages, unsigned flags);

/** True when ring 3 may read the page holding @p virtual_, and write it if @p write. */
bool vmm_user_access(uint64_t virtual_, bool write);

/** Finds the physical address @p virtual_ maps to. */
bool vmm_translate(uint64_t virtual_, uint64_t *physical);

/**
 * Maps device memory, such as a PCI BAR or a framebuffer outside the direct map, into the device window.
 * @return The virtual address of @p physical, or NULL for 0 bytes, when the window is full, or when there is no
 *         memory for page tables.
 */
void *vmm_map_device(uint64_t physical, uint64_t bytes, unsigned flags);

#endif  // DOS64_KERNEL_MM_VMM_H