// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file pthread_join.cpp
 * @brief pthread_join() on DOS64: waits for a fiber to end (D084).
 */

#include "src/pthread/pthread_join.h"

#include "hdr/errno_macros.h"
#include "src/__support/common.h"
#include "src/pthread/dos64/fiber.h"
#include <pthread.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, pthread_join, (pthread_t thread, void **retval)) {
  auto *joined = static_cast<fiber::Fiber *>(thread.__attrib);
  if (!joined)
    return ESRCH;
  if (joined == fiber::self())
    return EDEADLK;
  if (joined->detached)
    return EINVAL;
  fiber::join(joined, retval);
  return 0;
}

} // namespace LIBC_NAMESPACE_DECL