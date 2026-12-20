// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file clock_gettime.cpp
 * @brief The clocks of DOS64 for the C library.
 *
 * The real-time clock is UTC, which the kernel keeps in microseconds and from
 * which it gives local time in CONFIG.SYS's zone (D255, D257). The monotonic
 * clock, and the time a program has used, come from the microseconds since
 * start-up.
 */

#include "src/__support/time/clock_gettime.h"

#include "config/app.h"
#include "hdr/errno_macros.h"
#include "hdr/time_macros.h"
#include "hdr/types/clockid_t.h"
#include "hdr/types/struct_timespec.h"
#include "src/__support/OSUtil/dos64/syscall.h"
#include "src/__support/common.h"
#include "src/__support/error_or.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {
namespace internal {

ErrorOr<int> clock_gettime(clockid_t clockid, timespec *ts) {
  switch (clockid) {
  case CLOCK_REALTIME: {
    // The clock is never before 1980, DOS's first year.
    long long us = dos64::syscall(DOS64_SYS_GET_UTC);
    ts->tv_sec = us / 1000000;
    ts->tv_nsec = (us % 1000000) * 1000L;
    return 0;
  }
  case CLOCK_MONOTONIC:
  case CLOCK_PROCESS_CPUTIME_ID:
  case CLOCK_THREAD_CPUTIME_ID: {
    long long us = dos64::syscall(DOS64_SYS_MICROSECONDS);
    // The time used by the program runs from its start.
    if (clockid != CLOCK_MONOTONIC && &app)
      us -= static_cast<long long>(app.start_ticks) * 1000;
    ts->tv_sec = us / 1000000;
    ts->tv_nsec = (us % 1000000) * 1000L;
    return 0;
  }
  default:
    return Error(EINVAL);
  }
}

} // namespace internal
} // namespace LIBC_NAMESPACE_DECL