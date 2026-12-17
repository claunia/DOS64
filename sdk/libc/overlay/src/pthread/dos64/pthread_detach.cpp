// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file pthread_detach.cpp
 * @brief pthread_detach() on DOS64 (D084).
 */

#include "src/pthread/pthread_detach.h"

#include "hdr/errno_macros.h"
#include "src/__support/common.h"
#include "src/pthread/dos64/fiber.h"
#include <pthread.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, pthread_detach, (pthread_t thread)) {
  auto *detached = static_cast<fiber::Fiber *>(thread.__attrib);
  if (!detached)
    return ESRCH;
  if (detached->detached)
    return EINVAL;
  fiber::detach(detached);
  return 0;
}

} // namespace LIBC_NAMESPACE_DECL