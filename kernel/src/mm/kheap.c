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
 * @file kheap.c
 * @brief Kernel heap.
 *
 * The heap (lib/mm) takes whole pages from the physical memory manager and uses them through the direct map, so it
 * needs no page table changes.
 */

#include <mm/heap.h>

#include "arch/cpu.h"
#include "core/kernel.h"
#include "core/log.h"
#include "core/panic.h"
#include "mm/kheap.h"
#include "mm/pmm.h"

static heap kernel_heap;

static void *allocate_pages(void *context, size_t pages)
{
    (void)context;

    uint64_t physical = pmm_alloc(pages);

    return physical ? phys_to_virt(physical) : NULL;
}

static void free_pages(void *context, void *pages, size_t count)
{
    (void)context;
    pmm_free(virt_to_phys(pages), count);
}

void kheap_init(void)
{
    heap_init(&kernel_heap, (heap_page_provider){allocate_pages, free_pages, NULL});
    klog("mm", "kernel heap ready");
}

void *kmalloc(size_t size)
{
    uint64_t flags   = cpu_save_flags_and_disable();
    void    *pointer = heap_allocate(&kernel_heap, size);

    cpu_restore_flags(flags);

    return pointer;
}

void *kzalloc(size_t size)
{
    uint64_t flags   = cpu_save_flags_and_disable();
    void    *pointer = heap_allocate_zeroed(&kernel_heap, size);

    cpu_restore_flags(flags);

    return pointer;
}

void kfree(void *pointer)
{
    uint64_t flags = cpu_save_flags_and_disable();
    bool     freed = heap_free(&kernel_heap, pointer);

    cpu_restore_flags(flags);

    if(!freed) panic("kfree(%p): not allocated from the kernel heap, or freed twice", pointer);
}

size_t kheap_bytes_in_use(void) { return kernel_heap.bytes_in_use; }

size_t kheap_pages(void) { return kernel_heap.pages_in_use; }