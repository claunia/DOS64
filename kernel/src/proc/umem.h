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
 * @file umem.h
 * @brief User memory: the regions of the native program space, each owned by a process.
 *
 * Native programs, TSRs and their heaps share one address space from 4 GiB up. Each region is a run of pages, mapped
 * for ring 3 when it is made and zeroed, and tagged with the process that owns it, so that ending a process frees its
 * memory. A region may start with an unmapped guard page, below a stack.
 */

#ifndef DOS64_KERNEL_PROC_UMEM_H
#define DOS64_KERNEL_PROC_UMEM_H

#include <stdbool.h>
#include <stdint.h>

#define UMEM_WRITE   0x01
#define UMEM_EXECUTE 0x02
#define UMEM_GUARD   0x04  ///< The first page stays unmapped, to catch stack overflows.
#define UMEM_SYSTEM 0x08  ///< Managed by the kernel, such as a PIB, image or stack: the memory syscalls leave it alone.
#define UMEM_PHYSICAL        0x10  ///< Maps memory the kernel keeps, such as a video surface: freeing only unmaps it.
#define UMEM_WRITE_COMBINING 0x20  ///< For framebuffers.

/** Makes a region of @p pages pages for @p owner. Returns its first usable address, or 0 without memory. */
uint64_t umem_alloc(uint64_t pages, uint64_t owner, unsigned flags);

/**
 * Maps @p pages pages of kernel memory from @p physical for @p owner, as a UMEM_PHYSICAL and UMEM_SYSTEM region. An
 * owner that already maps the same pages gets that region again. Returns its address, or 0.
 */
uint64_t umem_map_physical(uint64_t physical, uint64_t pages, uint64_t owner, unsigned flags);

/** Unmaps every region, of any owner, that maps the memory at @p physical, before the kernel frees it. */
void umem_unmap_physical(uint64_t physical);

/** Frees the region starting at @p address. False when there is none there. */
bool umem_free(uint64_t address);

/** Grows or shrinks a region in place. False when the pages after it are taken or there is no memory. */
bool umem_resize(uint64_t address, uint64_t pages);

/** Pages of the region starting at @p address, 0 when there is none. */
uint64_t umem_pages(uint64_t address);

/** The UMEM_* flags of the region starting at @p address, or 0. */
unsigned umem_flags(uint64_t address);

/** The owner of the region starting at @p address, or 0. */
uint64_t umem_owner(uint64_t address);

/** The first usable address of the region whose usable pages hold @p address, or 0 when none does. */
uint64_t umem_block_of(uint64_t address);

/** Changes the protection of pages inside a region. */
bool umem_protect(uint64_t address, uint64_t pages, unsigned flags);

/** Gives every region of @p from to @p to. */
void umem_give(uint64_t from, uint64_t to);

/** Frees every region of @p owner. Returns the pages freed. */
uint64_t umem_free_owner(uint64_t owner);

/** A region as umem_at() describes it. */
typedef struct
{
    uint64_t address;  ///< Its first usable byte, as umem_alloc() gave it.
    uint64_t pages;    ///< Usable pages, the guard page left out.
    uint64_t owner;
    unsigned flags;  ///< UMEM_* bits.
} umem_block;

/**
 * Describes region @p index, in address order, for MEM.
 * @return false past the last one.
 */
bool umem_at(uint64_t index, umem_block *block);

#endif  // DOS64_KERNEL_PROC_UMEM_H