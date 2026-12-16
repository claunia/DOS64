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
 * @file paging.c
 * @brief Building the kernel's initial page tables.
 *
 * Four-level paging. The identity map keeps the loader running while CR3 changes; the kernel removes it once it no
 * longer needs it.
 */

#include <base/string.h>

#include "loader.h"
#include "log.h"

#define PTE_PRESENT  0x001ULL
#define PTE_WRITABLE 0x002ULL
#define PTE_LARGE    0x080ULL  // 2 MiB page in a page directory
#define PTE_ADDRESS  0x000FFFFFFFFFF000ULL

#define GIB (1ULL << 30)
#define MIB (1ULL << 20)

/** Hands out zeroed table pages from one allocation. */
typedef struct
{
    uint64_t base;
    uint64_t pages;
    uint64_t used;
} table_pool;

static uint64_t *new_table(table_pool *pool)
{
    // The pool is sized exactly in paging_build(), so running out is a loader bug.
    if(pool->used == pool->pages) return NULL;

    uint64_t *table = (uint64_t *)(pool->base + pool->used++ * PAGE_SIZE);

    base_memset(table, 0, PAGE_SIZE);

    return table;
}

/** Returns the table an entry points to, creating it when the entry is empty. */
static uint64_t *next_level(table_pool *pool, uint64_t *entry)
{
    if(*entry & PTE_PRESENT) return (uint64_t *)(*entry & PTE_ADDRESS);

    uint64_t *table = new_table(pool);

    if(table) *entry = (uint64_t)table | PTE_PRESENT | PTE_WRITABLE;

    return table;
}

static unsigned index_of(uint64_t virtual_, int level) { return (virtual_ >> (12 + 9 * level)) & 0x1FF; }

/** Maps [physical, physical + bytes) at virtual_ with 2 MiB pages. All three must be 2 MiB aligned. */
static bool map_large(table_pool *pool, uint64_t *pml4, uint64_t virtual_, uint64_t physical, uint64_t bytes)
{
    for(uint64_t offset = 0; offset < bytes; offset += 2 * MIB)
    {
        uint64_t  v    = virtual_ + offset;
        uint64_t *pdpt = next_level(pool, &pml4[index_of(v, 3)]);
        uint64_t *pd   = pdpt ? next_level(pool, &pdpt[index_of(v, 2)]) : NULL;

        if(!pd) return false;

        pd[index_of(v, 1)] = (physical + offset) | PTE_PRESENT | PTE_WRITABLE | PTE_LARGE;
    }

    return true;
}

/** Maps [physical, physical + bytes) at virtual_ with 4 KiB pages. */
static bool map_small(table_pool *pool, uint64_t *pml4, uint64_t virtual_, uint64_t physical, uint64_t bytes)
{
    for(uint64_t offset = 0; offset < bytes; offset += PAGE_SIZE)
    {
        uint64_t  v    = virtual_ + offset;
        uint64_t *pdpt = next_level(pool, &pml4[index_of(v, 3)]);
        uint64_t *pd   = pdpt ? next_level(pool, &pdpt[index_of(v, 2)]) : NULL;
        uint64_t *pt   = pd ? next_level(pool, &pd[index_of(v, 1)]) : NULL;

        if(!pt) return false;

        pt[index_of(v, 0)] = (physical + offset) | PTE_PRESENT | PTE_WRITABLE;
    }

    return true;
}

static uint64_t round_up(uint64_t value, uint64_t to) { return (value + to - 1) / to * to; }

EFI_STATUS paging_build(const efi_memory_map *map, const loaded_kernel *kernel, const dos64_framebuffer *framebuffer,
                        page_tables *tables)
{
    uint64_t limit = 4 * GIB;

    for(UINTN i = 0; i < MEMORY_DESCRIPTOR_COUNT(map); i++)
    {
        const EFI_MEMORY_DESCRIPTOR *d   = MEMORY_DESCRIPTOR(map, i);
        uint64_t                     end = d->PhysicalStart + d->NumberOfPages * PAGE_SIZE;
        bool                         not_ram =
            d->Type == EfiMemoryMappedIO || d->Type == EfiMemoryMappedIOPortSpace || d->Type == EfiReservedMemoryType;

        // Device memory and reserved ranges above 4 GiB, such as 64-bit PCI windows or the HyperTransport hole, are
        // mapped by the kernel when it needs them. Only what the runtime services use must be mapped now.
        if(not_ram && !(d->Attribute & EFI_MEMORY_RUNTIME)) continue;

        if(end > limit) limit = end;
    }

    if(framebuffer->size && framebuffer->base + framebuffer->size > limit)
        limit = framebuffer->base + framebuffer->size;

    limit = round_up(limit, GIB);

    // Each GiB needs one page directory in each of the two maps, each 512 GiB a PDPT; the kernel needs a PDPT, a
    // page directory and a page table per 2 MiB, plus one more in case it straddles a 2 MiB boundary.
    uint64_t gib         = limit / GIB;
    uint64_t pdpts       = (gib + 511) / 512;
    uint64_t kernel_pts  = kernel->size / (2 * MIB) + 2;
    uint64_t table_pages = 1 + 2 * (pdpts + gib) + 2 + kernel_pts;

    EFI_PHYSICAL_ADDRESS base;
    EFI_STATUS           status = BS->AllocatePages(AllocateAnyPages, LOADER_MEMORY, table_pages, &base);

    if(EFI_ERROR(status))
    {
        log_error("no memory for the page tables (%llu pages)", (unsigned long long)table_pages);
        return status;
    }

    memory_area_add(base, table_pages, DOS64_MEMORY_PAGE_TABLES);

    table_pool pool = {.base = base, .pages = table_pages, .used = 0};
    uint64_t  *pml4 = new_table(&pool);

    if(!map_large(&pool, pml4, 0, 0, limit) || !map_large(&pool, pml4, DIRECT_MAP_BASE, 0, limit) ||
       !map_small(&pool, pml4, kernel->virtual_, kernel->physical, kernel->size))
    {
        log_error("page table pool too small");
        BS->FreePages(base, table_pages);
        return EFI_OUT_OF_RESOURCES;
    }

    tables->pml4        = (uint64_t)pml4;
    tables->mapped      = limit;
    tables->table_pages = table_pages;
    tables->pages_used  = pool.used;

    log_info("page tables: %llu GiB mapped twice, kernel mapped, %llu of %llu pages used", (unsigned long long)gib,
             (unsigned long long)pool.used, (unsigned long long)table_pages);

    return EFI_SUCCESS;
}