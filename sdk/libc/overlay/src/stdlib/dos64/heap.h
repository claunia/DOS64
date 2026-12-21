// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file heap.h
 * @brief The heap of a DOS64 program: free-list heaps over memory blocks the
 * kernel gives.
 *
 * Each arena is a block from DOS64_SYS_ALLOCATE managed by LLVM's FreeListHeap.
 * Small requests share 1 MiB arenas, made as they fill up; a large one gets an
 * arena of its own. A pointer is freed by the arena whose block holds it.
 */

#ifndef LLVM_LIBC_SRC_STDLIB_DOS64_HEAP_H
#define LLVM_LIBC_SRC_STDLIB_DOS64_HEAP_H

#include "hdr/errno_macros.h"
#include "src/__support/CPP/new.h"
#include "src/__support/CPP/span.h"
#include "src/__support/OSUtil/dos64/syscall.h"
#include "src/__support/block.h"
#include "src/__support/freelist_heap.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"
#include "src/string/memory_utils/inline_memcpy.h"

namespace LIBC_NAMESPACE_DECL {
namespace dos64_heap {

constexpr size_t ARENA_BYTES = 1 << 20;
constexpr size_t MAX_ARENAS = 4096;
constexpr size_t ROUND = 1 << 16;

alignas(FreeListHeap) inline unsigned char storage[MAX_ARENAS]
                                                  [sizeof(FreeListHeap)];
inline size_t arenas;

LIBC_INLINE FreeListHeap *arena(size_t i) {
  return reinterpret_cast<FreeListHeap *>(storage[i]);
}

LIBC_INLINE FreeListHeap *owner(const void *ptr) {
  for (size_t i = arenas; i-- > 0;) {
    cpp::span<cpp::byte> region = arena(i)->region();
    if (ptr >= region.data() && ptr < region.data() + region.size())
      return arena(i);
  }
  return nullptr;
}

// A new arena with room for `size` bytes aligned to `alignment`.
LIBC_INLINE FreeListHeap *grow(size_t alignment, size_t size) {
  if (arenas == MAX_ARENAS)
    return nullptr;

  size_t want = size + alignment + 256;
  if (want < size)
    return nullptr;
  size_t bytes =
      want <= ARENA_BYTES / 2 ? ARENA_BYTES : (want + ROUND - 1) & ~(ROUND - 1);

  long long block = dos64::syscall(DOS64_SYS_ALLOCATE, bytes, 0);
  if (block < 0 && block > -0x10000)
    return nullptr;

  auto *start = reinterpret_cast<cpp::byte *>(block);
  return new (storage[arenas++])
      FreeListHeap(cpp::span<cpp::byte>(start, bytes));
}

// Memory that could not be had sets errno to ENOMEM, as POSIX asks, so that
// strdup() and the others that allocate fail as their callers expect.
LIBC_INLINE void *no_memory() {
  libc_errno = ENOMEM;
  return nullptr;
}

LIBC_INLINE void *allocate(size_t alignment, size_t size) {
  for (size_t i = arenas; i-- > 0;) {
    void *ptr = alignment ? arena(i)->aligned_allocate(alignment, size)
                          : arena(i)->allocate(size);
    if (ptr)
      return ptr;
  }

  FreeListHeap *fresh = grow(alignment, size);
  if (!fresh)
    return no_memory();
  void *ptr = alignment ? fresh->aligned_allocate(alignment, size)
                        : fresh->allocate(size);
  return ptr ? ptr : no_memory();
}

LIBC_INLINE void free(void *ptr) {
  if (FreeListHeap *heap = owner(ptr))
    heap->free(ptr);
}

LIBC_INLINE void *reallocate(void *ptr, size_t size) {
  if (!ptr)
    return allocate(0, size);

  FreeListHeap *heap = owner(ptr);
  if (!heap)
    return nullptr;
  if (size == 0) {
    heap->free(ptr);
    return nullptr;
  }
  if (void *moved = heap->realloc(ptr, size))
    return moved;

  // No room in its own arena: anywhere else, then copy.
  size_t old_size = BlockRef::from_usable_space(ptr).inner_size();
  void *fresh = allocate(0, size);
  if (!fresh)
    return nullptr;
  inline_memcpy(fresh, ptr, old_size < size ? old_size : size);
  heap->free(ptr);
  return fresh;
}

} // namespace dos64_heap
} // namespace LIBC_NAMESPACE_DECL

#endif // LLVM_LIBC_SRC_STDLIB_DOS64_HEAP_H