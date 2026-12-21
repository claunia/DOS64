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
 * each time at the offset in force then (D257), and gives its abbreviation,
 * which struct tm's tm_zone points to and strftime()'s %Z writes.
 */

#ifndef LLVM_LIBC_SRC___SUPPORT_TIME_DOS64_LOCAL_TIME_H
#define LLVM_LIBC_SRC___SUPPORT_TIME_DOS64_LOCAL_TIME_H

#include "hdr/types/time_t.h"
#include "src/__support/OSUtil/dos64/syscall.h"
#include "src/__support/common.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {
namespace dos64 {

// A lasting copy of a zone's abbreviation, for tm_zone, which must stay valid
// after the call: each abbreviation is kept once, as a zone has few of them.
LIBC_INLINE const char *zone_name(const char *abbreviation) {
  static char names[16][8];
  static unsigned used = 0;
  for (unsigned i = 0; i < used; ++i) {
    unsigned c = 0;
    while (c < 7 && names[i][c] && names[i][c] == abbreviation[c])
      ++c;
    if (names[i][c] == abbreviation[c] || c == 7)
      return names[i];
  }
  unsigned slot = used < 16 ? used++ : 15;
  unsigned c = 0;
  for (; c < 7 && abbreviation[c]; ++c)
    names[slot][c] = abbreviation[c];
  names[slot][c] = '\0';
  return names[slot];
}

// The local time of utc, counted as if it were UTC, whether summer time is in
// force then, the offset east of UTC and the local time's abbreviation.
LIBC_INLINE bool local_of(time_t utc, time_t &local, bool &summer, long &offset,
                          const char *&name) {
  dos64_zone_time time = {};
  time.utc = utc;
  if (syscall(DOS64_SYS_CONVERT_TIME,
              reinterpret_cast<unsigned long long>(&time),
              DOS64_CONVERT_FROM_UTC | DOS64_CONVERT_ABBREVIATION) < 0)
    return false;
  local = time.local;
  summer = time.summer;
  offset = time.offset;
  name = zone_name(time.abbreviation);
  return true;
}

// As utc_of() below, with the offset east of UTC and the abbreviation.
LIBC_INLINE bool utc_of(time_t &local, bool second, time_t &utc, bool &summer,
                        long &offset, const char *&name) {
  dos64_zone_time time = {};
  time.local = local;
  if (syscall(DOS64_SYS_CONVERT_TIME,
              reinterpret_cast<unsigned long long>(&time),
              DOS64_CONVERT_FROM_LOCAL | DOS64_CONVERT_ABBREVIATION |
                  (second ? DOS64_CONVERT_SECOND : 0)) < 0)
    return false;
  utc = time.utc;
  local = time.local;
  summer = time.summer;
  offset = time.offset;
  name = zone_name(time.abbreviation);
  return true;
}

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