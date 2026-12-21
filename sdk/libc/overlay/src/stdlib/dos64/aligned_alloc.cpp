// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file aligned_alloc.cpp
 * @brief aligned_alloc() on the DOS64 heap.
 */

#include "src/stdlib/aligned_alloc.h"
#include "heap.h"
#include "src/__support/common.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(void *, aligned_alloc, (size_t alignment, size_t size)) {
  if (alignment == 0 || (alignment & (alignment - 1))) {
    libc_errno = EINVAL;
    return nullptr;
  }
  return dos64_heap::allocate(alignment, size);
}

} // namespace LIBC_NAMESPACE_DECL