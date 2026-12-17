// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file mtx_timedlock.cpp
 * @brief mtx_timedlock() on DOS64: the time is TIME_UTC's, the real-time
 * clock's (D084).
 */

#include "src/threads/mtx_timedlock.h"

#include "src/__support/common.h"
#include "src/threads/dos64/sync.h"
#include <threads.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, mtx_timedlock,
                   (mtx_t *__restrict mutex,
                    const struct timespec *__restrict time_point)) {
  if (time_point->tv_nsec < 0 || time_point->tv_nsec >= 1000000000)
    return thrd_error;
  int result =
      fiber::mutex_lock(mutex, fiber::deadline(time_point, CLOCK_REALTIME));
  return result == ETIMEDOUT ? thrd_timedout
         : result            ? thrd_error
                             : thrd_success;
}

} // namespace LIBC_NAMESPACE_DECL