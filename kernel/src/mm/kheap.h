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
 * @file kheap.h
 * @brief Kernel heap.
 */

#ifndef DOS64_KERNEL_MM_KHEAP_H
#define DOS64_KERNEL_MM_KHEAP_H

#include <stddef.h>

/** Sets up the kernel heap on top of the physical memory manager. */
void kheap_init(void);

/** Allocates @p size bytes, 16-byte aligned. Returns NULL when memory is exhausted. */
void *kmalloc(size_t size);

/** Same as kmalloc(), with the memory zeroed. */
void *kzalloc(size_t size);

/** Frees memory from kmalloc() or kzalloc(). NULL is ignored; anything else not from the heap panics. */
void kfree(void *pointer);

/** Bytes currently allocated from the kernel heap. */
size_t kheap_bytes_in_use(void);

/** Pages the kernel heap holds, used or not. */
size_t kheap_pages(void);

#endif  // DOS64_KERNEL_MM_KHEAP_H