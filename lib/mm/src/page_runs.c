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
 * @file page_runs.c
 * @brief Allocator of physical page runs.
 */

#include <base/string.h>

#include <mm/page_runs.h>

#define PAGE PAGE_RUNS_PAGE_SIZE

static uint64_t end_of(const page_run *run) { return run->base + run->pages * PAGE; }

static void insert_at(page_run_set *set, uint32_t index, uint64_t base, uint64_t pages)
{
    base_memmove(&set->runs[index + 1], &set->runs[index], (set->count - index) * sizeof(page_run));
    set->runs[index] = (page_run){base, pages};
    set->count++;
}

static void remove_at(page_run_set *set, uint32_t index)
{
    base_memmove(&set->runs[index], &set->runs[index + 1], (set->count - index - 1) * sizeof(page_run));
    set->count--;
}

void page_runs_init(page_run_set *set, page_run *storage, uint32_t capacity)
{
    set->runs       = storage;
    set->count      = 0;
    set->capacity   = capacity;
    set->free_pages = 0;
}

bool page_runs_add(page_run_set *set, uint64_t base, uint64_t pages)
{
    if(!pages) return true;

    if(base % PAGE || pages > (UINT64_MAX - base) / PAGE) return false;

    uint64_t end = base + pages * PAGE;
    uint32_t i   = 0;

    // The first run starting after the new pages.
    while(i < set->count && set->runs[i].base < base) i++;

    page_run *before = i > 0 ? &set->runs[i - 1] : NULL;
    page_run *after  = i < set->count ? &set->runs[i] : NULL;

    if((before && end_of(before) > base) || (after && after->base < end)) return false;

    bool join_before = before && end_of(before) == base;
    bool join_after  = after && after->base == end;

    if(join_before && join_after)
    {
        before->pages += pages + after->pages;
        remove_at(set, i);
    }
    else if(join_before)
        before->pages += pages;
    else if(join_after)
    {
        after->base = base;
        after->pages += pages;
    }
    else
    {
        if(set->count == set->capacity) return false;

        insert_at(set, i, base, pages);
    }

    set->free_pages += pages;

    return true;
}

/** Takes [start, start + pages) out of run @p index, which contains it. */
static bool carve(page_run_set *set, uint32_t index, uint64_t start, uint64_t pages)
{
    page_run *run  = &set->runs[index];
    uint64_t  end  = start + pages * PAGE;
    bool      head = start > run->base;
    bool      tail = end < end_of(run);

    if(head && tail)
    {
        if(set->count == set->capacity) return false;

        uint64_t tail_pages = (end_of(run) - end) / PAGE;

        run->pages = (start - run->base) / PAGE;
        insert_at(set, index + 1, end, tail_pages);
    }
    else if(head)
        run->pages = (start - run->base) / PAGE;
    else if(tail)
    {
        run->pages -= pages;
        run->base = end;
    }
    else
        remove_at(set, index);

    set->free_pages -= pages;

    return true;
}

bool page_runs_allocate(page_run_set *set, uint64_t pages, uint64_t alignment, uint64_t limit, uint64_t *base)
{
    if(!pages || alignment < PAGE || (alignment & (alignment - 1))) return false;

    for(uint32_t i = 0; i < set->count; i++)
    {
        const page_run *run   = &set->runs[i];
        uint64_t        start = (run->base + alignment - 1) & ~(alignment - 1);

        if(start < run->base || start >= end_of(run) || pages > (end_of(run) - start) / PAGE) continue;

        if(limit && (start > limit || pages > (limit - start) / PAGE)) return false;  // Later runs are higher still.

        if(!carve(set, i, start, pages)) return false;

        *base = start;

        return true;
    }

    return false;
}

bool page_runs_remove(page_run_set *set, uint64_t base, uint64_t pages)
{
    uint64_t end = base + pages * PAGE;

    // Splitting needs a slot only when the range falls strictly inside one run; check that first so failure changes
    // nothing.
    for(uint32_t i = 0; i < set->count; i++)
    {
        const page_run *run = &set->runs[i];

        if(run->base < base && end_of(run) > end && set->count == set->capacity) return false;
    }

    for(uint32_t i = 0; i < set->count;)
    {
        page_run *run   = &set->runs[i];
        uint64_t  start = run->base > base ? run->base : base;
        uint64_t  stop  = end_of(run) < end ? end_of(run) : end;

        if(start >= stop)
        {
            i++;
            continue;
        }

        uint32_t count_before = set->count;

        carve(set, i, start, (stop - start) / PAGE);

        // A run removed entirely shifts the next one into this slot.
        if(set->count >= count_before) i++;
    }

    return true;
}