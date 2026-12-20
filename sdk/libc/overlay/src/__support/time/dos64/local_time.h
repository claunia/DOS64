// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file local_time.h
 * @brief Local time in DOS64's time zone, for localtime() and mktime().
 *
 * The zone is the one CONFIG.SYS's TZ= names; DOS64_SYS_CONVERT_TIME takes
 * each time at the offset in force then (D257).
 */

#ifndef LLVM_LIBC_SRC___SUPPORT_TIME_DOS64_LOCAL_TIME_H
#define LLVM_LIBC_SRC___SUPPORT_TIME_DOS64_LOCAL_TIME_H

#include "hdr/types/time_t.h"
#include "src/__support/OSUtil/dos64/syscall.h"
#include "src/__support/common.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {
namespace dos64 {

// The local time of utc, counted as if it were UTC, and whether summer time
// is in force then.
LIBC_INLINE bool local_of(time_t utc, time_t &local, bool &summer) {
  dos64_zone_time time = {};
  time.utc = utc;
  if (syscall(DOS64_SYS_CONVERT_TIME,
              reinterpret_cast<unsigned long long>(&time),
              DOS64_CONVERT_FROM_UTC) < 0)
    return false;
  local = time.local;
  summer = time.summer;
  return true;
}

// The UTC of local, counted as if it were UTC: of an hour that repeats as
// summer time ends, the second when second is true. local is given back as the
// zone tells it, as an hour summer time skips is not one of its times.
LIBC_INLINE bool utc_of(time_t &local, bool second, time_t &utc, bool &summer) {
  dos64_zone_time time = {};
  time.local = local;
  if (syscall(
          DOS64_SYS_CONVERT_TIME, reinterpret_cast<unsigned long long>(&time),
          DOS64_CONVERT_FROM_LOCAL | (second ? DOS64_CONVERT_SECOND : 0)) < 0)
    return false;
  utc = time.utc;
  local = time.local;
  summer = time.summer;
  return true;
}

} // namespace dos64
} // namespace LIBC_NAMESPACE_DECL

#endif // LLVM_LIBC_SRC___SUPPORT_TIME_DOS64_LOCAL_TIME_H