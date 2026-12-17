// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file thrd_join.cpp
 * @brief thrd_join() on DOS64: waits for the fiber to end, and frees it
 * (D084).
 */

#include "src/threads/thrd_join.h"

#include "src/__support/common.h"
#include "src/threads/dos64/fiber.h"
#include <stdint.h>
#include <threads.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, thrd_join, (thrd_t thread, int *result)) {
  auto *joined = static_cast<fiber::Fiber *>(thread);
  if (!joined || joined == fiber::self() || joined->detached)
    return thrd_error;
  void *value = nullptr;
  fiber::join(joined, &value);
  if (result)
    *result = static_cast<int>(reinterpret_cast<intptr_t>(value));
  return thrd_success;
}

} // namespace LIBC_NAMESPACE_DECL