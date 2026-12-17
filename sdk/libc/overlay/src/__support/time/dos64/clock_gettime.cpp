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
 * DOS keeps local time without a time zone, which DOS64 takes as UTC. The
 * monotonic clock, and the time a program has used, come from the milliseconds
 * since start-up.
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

// Days from 1970-01-01 to a date of the proleptic Gregorian calendar.
LIBC_INLINE static long long days_from_civil(long long year, unsigned month,
                                             unsigned day) {
  year -= month <= 2;
  long long era = (year >= 0 ? year : year - 399) / 400;
  unsigned year_of_era = static_cast<unsigned>(year - era * 400);
  unsigned day_of_year =
      (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  unsigned day_of_era =
      year_of_era * 365 + year_of_era / 4 - year_of_era / 100 + day_of_year;
  return era * 146097 + static_cast<long long>(day_of_era) - 719468;
}

ErrorOr<int> clock_gettime(clockid_t clockid, timespec *ts) {
  switch (clockid) {
  case CLOCK_REALTIME: {
    dos64_time now;
    long long result = dos64::syscall(
        DOS64_SYS_GET_TIME, reinterpret_cast<unsigned long long>(&now));
    if (result < 0)
      return Error(dos64::to_errno(result));
    long long days = days_from_civil(now.year, now.month, now.day);
    long long clock_us =
        (days * 86400 + now.hour * 3600 + now.minute * 60 + now.second) *
            1000000 +
        now.hundredths * 10000LL;

    // The clock counts hundredths: the microseconds come from the monotonic
    // counter, kept in step with it. While the clock's reading and the
    // counter's agree to the hundredth, the counter's time is given; when they
    // do not, as when the time is set, the clock's.
    static long long offset_us;
    static bool anchored;
    long long counter_us = dos64::syscall(DOS64_SYS_MICROSECONDS);
    long long us = counter_us + offset_us;
    if (!anchored || us < clock_us || us >= clock_us + 10000) {
      offset_us = clock_us - counter_us;
      anchored = true;
      us = clock_us;
    }
    ts->tv_sec = us / 1000000;
    ts->tv_nsec = static_cast<long>(us % 1000000) * 1000L;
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