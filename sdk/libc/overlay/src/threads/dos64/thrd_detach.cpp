// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file thrd_detach.cpp
 * @brief thrd_detach() on DOS64: the fiber is freed when it ends (D084).
 */

#include "src/threads/thrd_detach.h"

#include "src/__support/common.h"
#include "src/threads/dos64/fiber.h"
#include <threads.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, thrd_detach, (thrd_t thread)) {
  auto *detached = static_cast<fiber::Fiber *>(thread);
  if (!detached || detached->detached)
    return thrd_error;
  fiber::detach(detached);
  return thrd_success;
}

} // namespace LIBC_NAMESPACE_DECL