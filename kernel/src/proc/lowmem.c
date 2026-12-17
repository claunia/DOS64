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
 * @brief DOS memory: aliases of a program's blocks in the first 4 GiB (D098).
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
    uint64_t block;   ///< The block the alias shows, in the native program space; 0 for a free slot.
    uint64_t linear;  ///< Where it is shown, below 4 GiB.
    uint64_t pages;
} alias;

static alias aliases[MAX_ALIASES];

static void drop(alias *a)
{
    vmm_unmap(a->linear, a->pages);
    a->block = 0;
}

static int64_t sys_map_low(syscall_frame *frame)
{
    process *p      = process_current();
    uint64_t block  = SYSCALL_ARG0(frame);
    uint64_t linear = SYSCALL_ARG1(frame);
    uint64_t pages  = umem_pages(block);

    // Only a whole block of the program's own, not the kernel's regions it uses such as its image.
    if(!p || !pages || umem_owner(block) != p->id || (umem_flags(block) & (UMEM_SYSTEM | UMEM_PHYSICAL)))
        return SYSCALL_ERROR(DOS64_E_INVALID_BLOCK);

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
    // clients' does.
    for(uint64_t i = 0; i < pages; i++)
    {
        uint64_t physical;

        if(!vmm_translate(block + i * PAGE_SIZE, &physical) ||
           !vmm_map(linear + i * PAGE_SIZE, physical & ~(PAGE_SIZE - 1), 1, VMM_WRITE | VMM_USER | VMM_EXECUTE))
        {
            // Taken already, by another alias.
            vmm_unmap(linear, i);
            return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);
        }
    }

    *slot = (alias){block, linear, pages};
    return 0;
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

        if(a->block && start < a->block + a->pages * PAGE_SIZE && end > a->block) drop(a);
    }
}

void lowmem_syscalls_init(void)
{
    syscall_register(DOS64_SYS_MAP_LOW, sys_map_low);
    syscall_register(DOS64_SYS_UNMAP_LOW, sys_unmap_low);
    syscall_register(DOS64_SYS_UNMAP_LOW_PAGES, sys_unmap_low_pages);
}