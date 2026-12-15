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
 * @file heap.h
 * @brief General purpose heap built on whole pages.
 *
 * Requests up to HEAP_MAX_SMALL bytes are served from slabs: one page per slab, holding objects of one size class
 * (16 to 1024 bytes, powers of two). Larger requests get their own run of pages with a 16-byte header. Every pointer
 * returned is 16-byte aligned. A page provider supplies and takes back page-aligned memory, so the same code runs in
 * the kernel and in host tests.
 */

#ifndef DOS64_MM_HEAP_H
#define DOS64_MM_HEAP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define HEAP_PAGE_SIZE 4096
#define HEAP_CLASSES   7     ///< 16, 32, 64, 128, 256, 512 and 1024 bytes.
#define HEAP_MAX_SMALL 1024  ///< Largest request served from a slab.

    /** Supplies and takes back page-aligned memory. */
    typedef struct
    {
        void *(*allocate_pages)(void *context, size_t pages);
        void (*free_pages)(void *context, void *pages, size_t count);
        void *context;
    } heap_page_provider;

    typedef struct heap_slab heap_slab;

    typedef struct
    {
        heap_page_provider provider;
        heap_slab         *partial[HEAP_CLASSES];  ///< Slabs of each class with at least one free object.
        size_t             bytes_in_use;           ///< Bytes handed out, as requested sizes rounded up to their class.
        size_t             pages_in_use;           ///< Pages taken from the provider.
    } heap;

    void heap_init(heap *h, heap_page_provider provider);

    /** Allocates @p size bytes, 16-byte aligned. Returns NULL when the provider has no memory or @p size is 0. */
    void *heap_allocate(heap *h, size_t size);

    /** Same as heap_allocate(), with the memory zeroed. */
    void *heap_allocate_zeroed(heap *h, size_t size);

    /**
     * Frees memory from heap_allocate(). NULL is ignored.
     * @return false when @p pointer was not handed out by this heap or was already freed.
     */
    bool heap_free(heap *h, void *pointer);

    /** Returns how many bytes can be used at @p pointer, which is at least what was asked for. */
    size_t heap_usable_size(const heap *h, const void *pointer);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_MM_HEAP_H