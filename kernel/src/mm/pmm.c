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
 * @file pmm.c
 * @brief Physical memory manager.
 *
 * Free memory is a page run set (page_runs.c) with a fixed table of runs. The first megabyte is never handed out, so
 * page 0 stays a null pointer and low memory stays available for things like an SMP start-up trampoline.
 */

#include "mm/page_runs.h"

#include "arch/cpu.h"
#include "core/kernel.h"
#include "core/log.h"
#include "core/panic.h"
#include "mm/pmm.h"

#define LOW_MEMORY_END (1024 * 1024)
#define MAX_RUNS       4096

static page_run     storage[MAX_RUNS];
static page_run_set free_runs;
static uint64_t     total_pages;

/** Adds every region of one type, minus the first megabyte. */
static uint64_t add_regions(uint32_t type)
{
    const dos64_memory_region *map   = (const dos64_memory_region *)boot_info->memory_map_virtual;
    uint64_t                   added = 0;

    for(uint32_t i = 0; i < boot_info->memory_map_count; i++)
    {
        uint64_t base = map[i].base, pages = map[i].pages;

        if(map[i].type != type) continue;

        if(base < LOW_MEMORY_END)
        {
            uint64_t skip = (LOW_MEMORY_END - base) / PAGE_SIZE;

            if(skip >= pages) continue;

            base = LOW_MEMORY_END;
            pages -= skip;
        }

        if(!page_runs_add(&free_runs, base, pages))
            klog("mm", "cannot add %llu pages at %llx", (unsigned long long)pages, (unsigned long long)base);
        else
            added += pages;
    }

    return added;
}

void pmm_init(void)
{
    const dos64_memory_region *map = (const dos64_memory_region *)boot_info->memory_map_virtual;

    page_runs_init(&free_runs, storage, MAX_RUNS);

    for(uint32_t i = 0; i < boot_info->memory_map_count; i++)
        if(map[i].type == DOS64_MEMORY_USABLE || map[i].type == DOS64_MEMORY_RECLAIMABLE ||
           map[i].type == DOS64_MEMORY_KERNEL || map[i].type == DOS64_MEMORY_KERNEL_STACK ||
           map[i].type == DOS64_MEMORY_BOOT_INFO || map[i].type == DOS64_MEMORY_PAGE_TABLES ||
           map[i].type == DOS64_MEMORY_ACPI_RECLAIMABLE || map[i].type == DOS64_MEMORY_LOGO)
            total_pages += map[i].pages;

    add_regions(DOS64_MEMORY_USABLE);

    klog("mm", "%llu MiB of RAM, %llu MiB free", (unsigned long long)(total_pages / 256),
         (unsigned long long)(free_runs.free_pages / 256));
}

void pmm_reclaim_boot_memory(void)
{
    uint64_t flags = cpu_save_flags_and_disable();
    uint64_t pages = add_regions(DOS64_MEMORY_RECLAIMABLE);

    cpu_restore_flags(flags);
    klog("mm", "reclaimed %llu KiB of boot memory, %llu MiB free", (unsigned long long)(pages * 4),
         (unsigned long long)(free_runs.free_pages / 256));
}

uint64_t pmm_alloc_constrained(uint64_t pages, uint64_t alignment, uint64_t limit)
{
    uint64_t flags = cpu_save_flags_and_disable();
    uint64_t base  = 0;

    if(!page_runs_allocate(&free_runs, pages, alignment < PAGE_SIZE ? PAGE_SIZE : alignment, limit, &base)) base = 0;

    cpu_restore_flags(flags);

    return base;
}

uint64_t pmm_alloc(uint64_t pages) { return pmm_alloc_constrained(pages, PAGE_SIZE, 0); }

void pmm_free(uint64_t physical, uint64_t pages)
{
    uint64_t flags = cpu_save_flags_and_disable();
    bool     freed = page_runs_add(&free_runs, physical, pages);

    cpu_restore_flags(flags);

    if(!freed)
        panic("freeing %llu pages at %llx, which are already free or out of slots", (unsigned long long)pages,
              (unsigned long long)physical);
}

uint64_t pmm_free_pages(void) { return free_runs.free_pages; }

uint64_t pmm_total_pages(void) { return total_pages; }

uint64_t pmm_largest_run(void)
{
    uint64_t flags   = cpu_save_flags_and_disable();
    uint64_t largest = 0;

    for(uint32_t i = 0; i < free_runs.count; i++)
        if(free_runs.runs[i].pages > largest) largest = free_runs.runs[i].pages;

    cpu_restore_flags(flags);

    return largest;
}

bool pmm_free_run(uint32_t index, uint64_t *base, uint64_t *pages)
{
    uint64_t flags = cpu_save_flags_and_disable();
    bool     found = index < free_runs.count;

    if(found)
    {
        *base  = free_runs.runs[index].base;
        *pages = free_runs.runs[index].pages;
    }

    cpu_restore_flags(flags);

    return found;
}