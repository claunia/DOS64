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
 * @file lowmem.c
 * @brief DOS memory: aliases of a program's blocks, or of pages of them, in the first 4 GiB (D098, D375).
 */

#include "proc/lowmem.h"
#include "core/kernel.h"
#include "core/syscall.h"
#include "mm/pmm.h"
#include "mm/vmm.h"
#include "proc/process.h"
#include "proc/umem.h"

#define LOW_END     0x100000000ULL  ///< 4 GiB.
#define MAX_ALIASES 1024            ///< DPMI clients allocate memory in many blocks.

typedef struct
{
    uint64_t block;   ///< The block whose pages the alias shows, in the native program space; 0 for a free slot.
    uint64_t source;  ///< The first page it shows: the block's start, or a page within it.
    uint64_t linear;  ///< Where it is shown, below 4 GiB.
    uint64_t pages;
} alias;

static alias aliases[MAX_ALIASES];

static void drop(alias *a)
{
    vmm_unmap(a->linear, a->pages);
    a->block = 0;
}

/** Shows @p pages pages from @p source, within @p block, at @p linear; returns 0 or a syscall error. */
static int64_t make_alias(uint64_t block, uint64_t source, uint64_t linear, uint64_t pages)
{
    if(linear % PAGE_SIZE || linear >= LOW_END || pages > (LOW_END - linear) / PAGE_SIZE)
        return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    alias *slot = NULL;

    for(int i = 0; i < MAX_ALIASES; i++)
        if(!aliases[i].block)
        {
            slot = &aliases[i];
            break;
        }

    if(!slot) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    // The same physical pages, page by page: a block's pages need not be contiguous. Code may run there, as DPMI
    // clients' does. They are RAM, write-back as in the block: the program reads them back as much as it writes them.
    for(uint64_t i = 0; i < pages; i++)
    {
        uint64_t physical;

        if(!vmm_translate(source + i * PAGE_SIZE, &physical) ||
           !vmm_map(linear + i * PAGE_SIZE, physical & ~(PAGE_SIZE - 1), 1, VMM_WRITE | VMM_USER | VMM_EXECUTE))
        {
            // Taken already, by another alias.
            vmm_unmap(linear, i);
            return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);
        }
    }

    *slot = (alias){block, source, linear, pages};
    return 0;
}

/** True for a block of @p p's own that the memory syscalls may hand out, not the kernel's regions it uses. */
static bool own_block(const process *p, uint64_t block)
{ return p && block && umem_owner(block) == p->id && !(umem_flags(block) & (UMEM_SYSTEM | UMEM_PHYSICAL)); }

static int64_t sys_map_low(syscall_frame *frame)
{
    process *p     = process_current();
    uint64_t block = SYSCALL_ARG0(frame);
    uint64_t pages = umem_pages(block);

    // Only a whole block of the program's own, not the kernel's regions it uses such as its image.
    if(!pages || !own_block(p, block)) return SYSCALL_ERROR(DOS64_E_INVALID_BLOCK);

    return make_alias(block, block, SYSCALL_ARG1(frame), pages);
}

static int64_t sys_map_low_pages(syscall_frame *frame)
{
    process *p      = process_current();
    uint64_t source = SYSCALL_ARG0(frame);
    uint64_t pages  = SYSCALL_ARG2(frame);
    uint64_t block  = umem_block_of(source);

    // Pages of one block of the program's own, all of them within it.
    if(source % PAGE_SIZE || !pages || !own_block(p, block) || pages > umem_pages(block) - (source - block) / PAGE_SIZE)
        return SYSCALL_ERROR(DOS64_E_INVALID_BLOCK);

    return make_alias(block, source, SYSCALL_ARG1(frame), pages);
}

static int64_t sys_unmap_low(syscall_frame *frame)
{
    process *p      = process_current();
    uint64_t linear = SYSCALL_ARG0(frame);

    for(int i = 0; i < MAX_ALIASES; i++)
        if(aliases[i].block && aliases[i].linear == linear && p && umem_owner(aliases[i].block) == p->id)
        {
            drop(&aliases[i]);
            return 0;
        }

    return SYSCALL_ERROR(DOS64_E_INVALID_BLOCK);
}

static int64_t sys_unmap_low_pages(syscall_frame *frame)
{
    process *p      = process_current();
    uint64_t linear = SYSCALL_ARG0(frame);
    uint64_t pages  = SYSCALL_ARG1(frame);

    if(linear % PAGE_SIZE) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    // Only within one of the caller's own aliases.
    for(int i = 0; i < MAX_ALIASES; i++)
    {
        const alias *a = &aliases[i];

        if(a->block && p && umem_owner(a->block) == p->id && linear >= a->linear &&
           pages <= a->pages - (linear - a->linear) / PAGE_SIZE)
        {
            vmm_unmap(linear, pages);
            return 0;
        }
    }

    return SYSCALL_ERROR(DOS64_E_INVALID_BLOCK);
}

void lowmem_release(uint64_t start, uint64_t pages)
{
    uint64_t end = start + pages * PAGE_SIZE;

    for(int i = 0; i < MAX_ALIASES; i++)
    {
        alias *a = &aliases[i];

        if(a->block && start < a->source + a->pages * PAGE_SIZE && end > a->source) drop(a);
    }
}

void lowmem_syscalls_init(void)
{
    syscall_register(DOS64_SYS_MAP_LOW, sys_map_low);
    syscall_register(DOS64_SYS_UNMAP_LOW, sys_unmap_low);
    syscall_register(DOS64_SYS_UNMAP_LOW_PAGES, sys_unmap_low_pages);
    syscall_register(DOS64_SYS_MAP_LOW_PAGES, sys_map_low_pages);
}