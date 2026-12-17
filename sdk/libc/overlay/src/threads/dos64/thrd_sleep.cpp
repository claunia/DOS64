// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file thrd_sleep.cpp
 * @brief thrd_sleep() on DOS64: the other fibers run while this one waits,
 * to the millisecond (D084).
 */

#include "src/threads/thrd_sleep.h"

#include "src/__support/common.h"
#include "src/threads/dos64/fiber.h"
#include <threads.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, thrd_sleep,
                   (const struct timespec *duration,
                    struct timespec *remaining)) {
  if (duration->tv_sec < 0 || duration->tv_nsec < 0 ||
      duration->tv_nsec >= 1000000000)
    return -2;
  fiber::sleep(duration->tv_sec * 1000 +
               (duration->tv_nsec + 999999) / 1000000);
  if (remaining) {
    remaining->tv_sec = 0;
    remaining->tv_nsec = 0;
  }
  return 0;
}

} // namespace LIBC_NAMESPACE_DECL