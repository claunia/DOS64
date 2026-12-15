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
 * @file umem.c
 * @brief User memory: the regions of the native program space, each owned by a process.
 */

#include <base/string.h>

#include "core/kernel.h"
#include "mm/kheap.h"
#include "mm/pmm.h"
#include "mm/vmm.h"
#include "proc/umem.h"

#define SPACE_START 0x0000000100000000ULL  ///< 4 GiB: below is for 16- and 32-bit DOS programs.
#define SPACE_END   0x00007FFFFFFFF000ULL

typedef struct region
{
    uint64_t       start;  ///< Of the region, guard page included.
    uint64_t       pages;  ///< Guard page included.
    uint64_t       owner;
    unsigned       flags;
    struct region *next;
} region;

static region *regions;  ///< Sorted by start.

static unsigned vmm_flags(unsigned flags)
{ return VMM_USER | (flags & UMEM_WRITE ? VMM_WRITE : 0) | (flags & UMEM_EXECUTE ? VMM_EXECUTE : 0); }

static uint64_t usable(const region *r) { return r->start + (r->flags & UMEM_GUARD ? PAGE_SIZE : 0); }

/** Unmaps and frees mapped pages, skipping those that are not mapped. */
static void release_pages(uint64_t start, uint64_t pages)
{
    for(uint64_t i = 0; i < pages; i++)
    {
        uint64_t physical;

        if(vmm_translate(start + i * PAGE_SIZE, &physical))
        {
            vmm_unmap(start + i * PAGE_SIZE, 1);
            pmm_free(physical & ~(PAGE_SIZE - 1), 1);
        }
    }
}

/** Maps fresh zeroed pages; on failure, maps none of them. */
static bool populate(uint64_t start, uint64_t pages, unsigned flags)
{
    for(uint64_t i = 0; i < pages; i++)
    {
        uint64_t physical = pmm_alloc(1);

        if(physical) base_memset(phys_to_virt(physical), 0, PAGE_SIZE);

        if(!physical || !vmm_map(start + i * PAGE_SIZE, physical, 1, vmm_flags(flags)))
        {
            if(physical) pmm_free(physical, 1);

            release_pages(start, i);
            return false;
        }
    }

    return true;
}

static region *find(uint64_t address)
{
    for(region *r = regions; r; r = r->next)
        if(usable(r) == address) return r;

    return NULL;
}

uint64_t umem_alloc(uint64_t pages, uint64_t owner, unsigned flags)
{
    uint64_t total = pages + (flags & UMEM_GUARD ? 1 : 0);

    if(!pages || total > (SPACE_END - SPACE_START) / PAGE_SIZE) return 0;

    // The first gap that fits, so that the space stays packed toward its start.
    uint64_t start = SPACE_START;
    region **link  = &regions;

    for(region *r = regions; r; r = r->next)
    {
        if(r->start - start >= total * PAGE_SIZE) break;

        start = r->start + r->pages * PAGE_SIZE;
        link  = &r->next;
    }

    if(SPACE_END - start < total * PAGE_SIZE) return 0;

    region *r = kzalloc(sizeof(*r));

    if(!r) return 0;

    r->start = start;
    r->pages = total;
    r->owner = owner;
    r->flags = flags;

    if(!populate(usable(r), pages, flags))
    {
        kfree(r);
        return 0;
    }

    r->next = *link;
    *link   = r;

    return usable(r);
}

bool umem_free(uint64_t address)
{
    for(region **link = &regions; *link; link = &(*link)->next)
    {
        region *r = *link;

        if(usable(r) != address) continue;

        release_pages(r->start, r->pages);
        *link = r->next;
        kfree(r);

        return true;
    }

    return false;
}

bool umem_resize(uint64_t address, uint64_t pages)
{
    region *r = find(address);

    if(!r || !pages) return false;

    uint64_t have = r->pages - (r->flags & UMEM_GUARD ? 1 : 0);

    if(pages < have)
        release_pages(address + pages * PAGE_SIZE, have - pages);
    else if(pages > have)
    {
        uint64_t end   = address + pages * PAGE_SIZE;
        uint64_t limit = r->next ? r->next->start : SPACE_END;

        if(end > limit || end < address || !populate(address + have * PAGE_SIZE, pages - have, r->flags)) return false;
    }

    r->pages += pages - have;

    return true;
}

uint64_t umem_pages(uint64_t address)
{
    region *r = find(address);

    return r ? r->pages - (r->flags & UMEM_GUARD ? 1 : 0) : 0;
}

unsigned umem_flags(uint64_t address)
{
    region *r = find(address);

    return r ? r->flags : 0;
}

uint64_t umem_owner(uint64_t address)
{
    region *r = find(address);

    return r ? r->owner : 0;
}

bool umem_protect(uint64_t address, uint64_t pages, unsigned flags)
{
    for(region *r = regions; r; r = r->next)
        if(address >= usable(r) && address + pages * PAGE_SIZE <= r->start + r->pages * PAGE_SIZE)
            return vmm_protect(address, pages, vmm_flags(flags));

    return false;
}

void umem_give(uint64_t from, uint64_t to)
{
    for(region *r = regions; r; r = r->next)
        if(r->owner == from) r->owner = to;
}

uint64_t umem_free_owner(uint64_t owner)
{
    uint64_t freed = 0;

    for(region **link = &regions; *link;)
    {
        region *r = *link;

        if(r->owner != owner)
        {
            link = &r->next;
            continue;
        }

        freed += r->pages;
        release_pages(r->start, r->pages);
        *link = r->next;
        kfree(r);
    }

    return freed;
}