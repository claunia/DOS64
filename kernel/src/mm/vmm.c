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
 * @file vmm.c
 * @brief Virtual memory manager: the kernel's page tables.
 *
 * There is one address space. The kernel keeps editing the page tables the loader built, reaching every table through
 * the direct map. 2 MiB pages from the loader are split into 4 KiB pages when an operation touches part of one.
 */

#include <base/string.h>

#include "arch/cpu.h"
#include "core/kernel.h"
#include "core/log.h"
#include "mm/pmm.h"
#include "mm/vmm.h"

#define PTE_PRESENT  (1ULL << 0)
#define PTE_WRITABLE (1ULL << 1)
#define PTE_USER     (1ULL << 2)
#define PTE_PWT      (1ULL << 3)
#define PTE_PCD      (1ULL << 4)
#define PTE_LARGE    (1ULL << 7)  // In a page directory: a 2 MiB page
#define PTE_PAT_4K   (1ULL << 7)  // In a page table: the PAT bit
#define PTE_PAT_2M   (1ULL << 12)
#define PTE_NX       (1ULL << 63)
#define PTE_ADDRESS  0x000FFFFFFFFFF000ULL

#define MSR_EFER 0xC0000080
#define EFER_NXE (1ULL << 11)
#define MSR_PAT  0x277

/// PAT entries: 0 write back, 1 write combining (instead of write through), 2 uncached minus, 3 uncached; the upper
/// four repeat the lower four.
#define PAT_VALUE 0x0007010600070106ULL

/// Device mappings are placed in this window, one after the other.
#define DEVICE_WINDOW_BASE 0xFFFFC00000000000ULL
#define DEVICE_WINDOW_SIZE (64ULL << 30)

static uint64_t *pml4;
static uint64_t  device_window_next = DEVICE_WINDOW_BASE;

static uint64_t *table_at(uint64_t entry) { return phys_to_virt(entry & PTE_ADDRESS); }

static unsigned index_of(uint64_t virtual_, int level) { return (virtual_ >> (12 + 9 * level)) & 0x1FF; }

static uint64_t leaf_bits(unsigned flags)
{
    uint64_t bits = PTE_PRESENT;

    if(flags & VMM_WRITE) bits |= PTE_WRITABLE;
    if(flags & VMM_USER) bits |= PTE_USER;
    if(!(flags & VMM_EXECUTE)) bits |= PTE_NX;
    if(flags & VMM_UNCACHED)
        bits |= PTE_PCD | PTE_PWT;  // PAT entry 3: uncached
    else if(flags & VMM_WRITE_COMBINING)
        bits |= PTE_PWT;  // PAT entry 1: write combining

    return bits;
}

/** Allocates a zeroed page table. */
static uint64_t new_table(void)
{
    uint64_t physical = pmm_alloc(1);

    if(physical) base_memset(phys_to_virt(physical), 0, PAGE_SIZE);

    return physical;
}

/** Replaces a 2 MiB page with a page table of 512 4 KiB pages with the same attributes. */
static bool split_large(uint64_t *entry)
{
    uint64_t table = new_table();

    if(!table) return false;

    uint64_t  large = *entry;
    uint64_t  bits  = large & (PTE_PRESENT | PTE_WRITABLE | PTE_USER | PTE_PWT | PTE_PCD | PTE_NX);
    uint64_t *pages = phys_to_virt(table);

    if(large & PTE_PAT_2M) bits |= PTE_PAT_4K;

    for(int i = 0; i < 512; i++) pages[i] = ((large & PTE_ADDRESS & ~0x1FFFFFULL) + (uint64_t)i * PAGE_SIZE) | bits;

    // Intermediate entries stay permissive; the leaves decide.
    *entry = table | PTE_PRESENT | PTE_WRITABLE | (large & PTE_USER);

    return true;
}

/**
 * Returns the page table entry for a 4 KiB page, creating intermediate tables and splitting large pages when
 * @p create is set. Returns NULL when the page has no entry.
 */
static uint64_t *walk(uint64_t virtual_, bool create, bool user)
{
    uint64_t *table = pml4;

    for(int level = 3; level > 0; level--)
    {
        uint64_t *entry = &table[index_of(virtual_, level)];

        if(!(*entry & PTE_PRESENT))
        {
            if(!create) return NULL;

            uint64_t physical = new_table();

            if(!physical) return NULL;

            *entry = physical | PTE_PRESENT | PTE_WRITABLE | (user ? PTE_USER : 0);
        }
        else if(level == 1 && (*entry & PTE_LARGE))
        {
            if(!split_large(entry)) return NULL;
        }
        else if(user)
            *entry |= PTE_USER;

        table = table_at(*entry);
    }

    return &table[index_of(virtual_, 0)];
}

void vmm_init(void)
{
    pml4 = phys_to_virt(boot_info->page_tables);

    uint32_t a, b, c, d;

    cpuid(0x80000001, 0, &a, &b, &c, &d);

    if(d & (1U << 20)) wrmsr(MSR_EFER, rdmsr(MSR_EFER) | EFER_NXE);

    wrmsr(MSR_PAT, PAT_VALUE);

    // The lower half becomes the programs' address space; the loader's identity map is no longer needed.
    for(int i = 0; i < 256; i++) pml4[i] = 0;

    write_cr3(read_cr3());
    klog("mm", "virtual memory ready, identity map removed%s", d & (1U << 20) ? "" : ", no-execute not supported");
}

bool vmm_map(uint64_t virtual_, uint64_t physical, uint64_t pages, unsigned flags)
{
    uint64_t saved = cpu_save_flags_and_disable();
    uint64_t done  = 0;

    for(; done < pages; done++)
    {
        uint64_t *entry = walk(virtual_ + done * PAGE_SIZE, true, flags & VMM_USER);

        if(!entry || (*entry & PTE_PRESENT)) break;

        *entry = ((physical + done * PAGE_SIZE) & PTE_ADDRESS) | leaf_bits(flags);
    }

    bool ok = done == pages;

    cpu_restore_flags(saved);

    if(!ok) vmm_unmap(virtual_, done);

    return ok;
}

void vmm_unmap(uint64_t virtual_, uint64_t pages)
{
    uint64_t saved = cpu_save_flags_and_disable();

    for(uint64_t i = 0; i < pages; i++)
    {
        uint64_t  address = virtual_ + i * PAGE_SIZE;
        uint64_t *entry   = walk(address, false, false);

        if(entry && (*entry & PTE_PRESENT))
        {
            *entry = 0;
            invlpg(address);
        }
    }

    cpu_restore_flags(saved);
}

bool vmm_protect(uint64_t virtual_, uint64_t pages, unsigned flags)
{
    uint64_t saved = cpu_save_flags_and_disable();
    bool     ok    = true;

    for(uint64_t i = 0; i < pages && ok; i++)
    {
        uint64_t  address = virtual_ + i * PAGE_SIZE;
        uint64_t *entry   = walk(address, true, flags & VMM_USER);

        if(!entry || !(*entry & PTE_PRESENT))
            ok = false;
        else
        {
            *entry = (*entry & PTE_ADDRESS) | leaf_bits(flags);
            invlpg(address);
        }
    }

    cpu_restore_flags(saved);

    return ok;
}

bool vmm_translate(uint64_t virtual_, uint64_t *physical)
{
    uint64_t *table = pml4;

    for(int level = 3; level >= 0; level--)
    {
        uint64_t entry = table[index_of(virtual_, level)];

        if(!(entry & PTE_PRESENT)) return false;

        if(level == 1 && (entry & PTE_LARGE))
        {
            *physical = (entry & PTE_ADDRESS & ~0x1FFFFFULL) + (virtual_ & 0x1FFFFF);
            return true;
        }

        if(level == 0)
        {
            *physical = (entry & PTE_ADDRESS) + (virtual_ & 0xFFF);
            return true;
        }

        table = table_at(entry);
    }

    return false;
}

bool vmm_user_access(uint64_t virtual_, bool write)
{
    uint64_t *table = pml4;

    for(int level = 3; level >= 0; level--)
    {
        uint64_t entry = table[index_of(virtual_, level)];

        // Every level must allow ring 3, and writing when asked.
        if(!(entry & PTE_PRESENT) || !(entry & PTE_USER) || (write && !(entry & PTE_WRITABLE))) return false;

        if(level == 0 || (level == 1 && (entry & PTE_LARGE))) return true;

        table = table_at(entry);
    }

    return false;
}

void *vmm_map_device(uint64_t physical, uint64_t bytes, unsigned flags)
{
    // Nothing to map, or more than the window holds: the sum below would wrap.
    if(bytes == 0 || bytes > DEVICE_WINDOW_SIZE) return NULL;

    uint64_t offset = physical & 0xFFF;
    uint64_t pages  = (offset + bytes + PAGE_SIZE - 1) / PAGE_SIZE;
    uint64_t saved  = cpu_save_flags_and_disable();
    uint64_t base   = device_window_next;

    if(base + pages * PAGE_SIZE > DEVICE_WINDOW_BASE + DEVICE_WINDOW_SIZE)
    {
        cpu_restore_flags(saved);
        return NULL;
    }

    device_window_next += pages * PAGE_SIZE;
    cpu_restore_flags(saved);

    if(!vmm_map(base, physical - offset, pages, flags))
    {
        // The window is given back, unless another mapping took the addresses after it meanwhile.
        saved = cpu_save_flags_and_disable();

        if(device_window_next == base + pages * PAGE_SIZE) device_window_next = base;

        cpu_restore_flags(saved);
        return NULL;
    }

    return (void *)(base + offset);
}