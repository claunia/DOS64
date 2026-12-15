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
 * @file page_runs.h
 * @brief Allocator of physical page runs.
 *
 * Free memory is kept as a sorted array of runs of 4 KiB pages, merged whenever they touch. Allocation is first fit
 * from the lowest address, so memory below a limit (for devices that cannot reach higher addresses) is found without a
 * separate pool. The caller provides the array; splitting a run needs one free slot.
 */

#ifndef DOS64_MM_PAGE_RUNS_H
#define DOS64_MM_PAGE_RUNS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define PAGE_RUNS_PAGE_SIZE 4096ULL

    /** A run of free pages. */
    typedef struct
    {
        uint64_t base;   ///< Address of the first page, page aligned.
        uint64_t pages;  ///< Number of pages, never zero.
    } page_run;

    /** The free runs, sorted by address, never touching each other. */
    typedef struct
    {
        page_run *runs;
        uint32_t  count;
        uint32_t  capacity;
        uint64_t  free_pages;
    } page_run_set;

    /** Starts an empty set that keeps its runs in @p storage. */
    void page_runs_init(page_run_set *set, page_run *storage, uint32_t capacity);

    /**
     * Adds free pages, merging with neighbouring runs.
     * @return false, changing nothing, when the pages overlap pages already free, are not page aligned, or no slot is
     * left.
     */
    bool page_runs_add(page_run_set *set, uint64_t base, uint64_t pages);

    /**
     * Allocates @p pages contiguous pages starting at a multiple of @p alignment (a power of two, at least the page
     * size) and ending at or below @p limit (0 for no limit). The lowest fitting address is used.
     * @return false when no run fits, or when the run would have to be split and no slot is left.
     */
    bool page_runs_allocate(page_run_set *set, uint64_t pages, uint64_t alignment, uint64_t limit, uint64_t *base);

    /**
     * Removes the pages in [base, base + pages * page size) from the free runs, wherever they are free. Pages that are
     * not free are ignored.
     * @return false, changing nothing, when a run would have to be split and no slot is left.
     */
    bool page_runs_remove(page_run_set *set, uint64_t base, uint64_t pages);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_MM_PAGE_RUNS_H