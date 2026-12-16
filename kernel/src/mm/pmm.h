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
 * @file pmm.h
 * @brief Physical memory manager.
 */

#ifndef DOS64_KERNEL_MM_PMM_H
#define DOS64_KERNEL_MM_PMM_H

#include <stdbool.h>
#include <stdint.h>

#define PAGE_SIZE 4096ULL

/** Takes the usable RAM above 1 MiB from the memory map. */
void pmm_init(void);

/**
 * Adds the memory the firmware's boot services and the loader used. Call once nothing from that memory is needed:
 * after the kernel has its own descriptor tables and has read the firmware tables it wants.
 */
void pmm_reclaim_boot_memory(void);

/** Allocates contiguous pages anywhere. Returns their physical address, or 0 when there is not enough memory. */
uint64_t pmm_alloc(uint64_t pages);

/**
 * Allocates contiguous pages starting at a multiple of @p alignment and ending at or below @p limit, for devices that
 * need it. Returns their physical address, or 0.
 */
uint64_t pmm_alloc_constrained(uint64_t pages, uint64_t alignment, uint64_t limit);

/** Frees pages from pmm_alloc() or pmm_alloc_constrained(). Freeing pages that are already free panics. */
void pmm_free(uint64_t physical, uint64_t pages);

/** Pages currently free. */
uint64_t pmm_free_pages(void);

/** Pages of RAM the firmware reported, free or not. */
uint64_t pmm_total_pages(void);

/** Pages of the largest run of contiguous free pages. */
uint64_t pmm_largest_run(void);

/**
 * The free run @p index, in address order, for MEM /FREE.
 * @return false past the last one.
 */
bool pmm_free_run(uint32_t index, uint64_t *base, uint64_t *pages);

#endif  // DOS64_KERNEL_MM_PMM_H