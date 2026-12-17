// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file pthread_cond_timedwait.cpp
 * @brief pthread_cond_timedwait() on DOS64, against the condition variable's
 * clock (D084).
 */

#include "src/pthread/pthread_cond_timedwait.h"

#include "hdr/errno_macros.h"
#include "hdr/time_macros.h"
#include "src/__support/common.h"
#include "src/pthread/dos64/sync.h"
#include <pthread.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, pthread_cond_timedwait,
                   (pthread_cond_t *__restrict cond,
                    pthread_mutex_t *__restrict mutex,
                    const struct timespec *__restrict abstime)) {
  if (abstime->tv_nsec < 0 || abstime->tv_nsec >= 1000000000)
    return EINVAL;
  return fiber::cond_wait(cond, mutex,
                          fiber::deadline(abstime, cond->__is_realtime
                                                       ? CLOCK_REALTIME
                                                       : CLOCK_MONOTONIC));
}

} // namespace LIBC_NAMESPACE_DECL