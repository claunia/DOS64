// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file posix.h
 * @brief Helpers for DOS64's POSIX functions: DOS dates as POSIX times, and
 * DOS64 files as struct stat.
 */

#ifndef LLVM_LIBC_SRC___SUPPORT_OSUTIL_DOS64_POSIX_H
#define LLVM_LIBC_SRC___SUPPORT_OSUTIL_DOS64_POSIX_H

#include "hdr/sys_stat_macros.h"
#include "hdr/types/struct_stat.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"
#include "syscall.h"

namespace LIBC_NAMESPACE_DECL {
namespace dos64 {

// Days from 1970-01-01 to a date of the proleptic Gregorian calendar.
LIBC_INLINE long long days_from_civil(long long year, unsigned month,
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

// A DOS date and time, which DOS64 takes as UTC, in seconds since 1970.
LIBC_INLINE long long to_epoch(const dos64_time &t) {
  if (t.year == 0)
    return 0;
  return days_from_civil(t.year, t.month, t.day) * 86400 + t.hour * 3600 +
         t.minute * 60 + t.second;
}

// Fills `st` from what DOS64 knows of a file.
LIBC_INLINE void to_stat(const dos64_file_info &info, bool device,
                         struct stat *st) {
  *st = {};
  if (device)
    st->st_mode = S_IFCHR | 0666;
  else if (info.attributes & DOS64_ATTR_DIRECTORY)
    st->st_mode = S_IFDIR | 0755;
  else
    st->st_mode = S_IFREG | 0644;
  if (info.attributes & DOS64_ATTR_READ_ONLY)
    st->st_mode &= ~(S_IWUSR | S_IWGRP | S_IWOTH);
  st->st_nlink = 1;
  st->st_dev = info.drive;
  st->st_size = static_cast<off_t>(info.size);
  st->st_blksize = 4096;
  st->st_blocks = static_cast<blkcnt_t>((info.size + 511) / 512);
  st->st_atim.tv_sec = to_epoch(info.accessed);
  st->st_mtim.tv_sec = to_epoch(info.modified);
  st->st_ctim.tv_sec = to_epoch(info.created);
}

// The result of a syscall that returns 0 or an error, for a POSIX function.
LIBC_INLINE int posix_result(long long result) {
  if (result >= 0)
    return 0;
  libc_errno = to_errno(result);
  return -1;
}

} // namespace dos64
} // namespace LIBC_NAMESPACE_DECL

#endif // LLVM_LIBC_SRC___SUPPORT_OSUTIL_DOS64_POSIX_H