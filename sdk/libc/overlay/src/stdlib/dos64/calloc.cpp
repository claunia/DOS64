// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file calloc.cpp
 * @brief calloc() on the DOS64 heap.
 */

#include "src/stdlib/calloc.h"
#include "heap.h"
#include "src/__support/common.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(void *, calloc, (size_t count, size_t size)) {
  size_t bytes;
  if (__builtin_mul_overflow(count, size, &bytes))
    return dos64_heap::no_memory();

  void *ptr = dos64_heap::allocate(0, bytes);
  if (ptr)
    __builtin_memset(ptr, 0, bytes);
  return ptr;
}

} // namespace LIBC_NAMESPACE_DECL