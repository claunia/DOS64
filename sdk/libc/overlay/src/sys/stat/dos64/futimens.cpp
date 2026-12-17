// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file futimens.cpp
 * @brief futimens() on DOS64: an open file's access and modification times,
 * which closing it keeps (DOS64_SYS_SET_FILE_TIMES).
 */

#include "src/sys/stat/futimens.h"
#include "src/__support/OSUtil/dos64/posix.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, futimens, (int fd, const struct timespec times[2])) {
  dos64_time accessed, modified;
  if (times) {
    dos64::from_epoch(times[0].tv_sec, &accessed);
    dos64::from_epoch(times[1].tv_sec, &modified);
  } else {
    // Now, for both.
    long long result = dos64::syscall(
        DOS64_SYS_GET_TIME, reinterpret_cast<unsigned long long>(&modified));
    if (result < 0)
      return dos64::posix_result(result);
    accessed = modified;
  }
  return dos64::posix_result(dos64::syscall(
      DOS64_SYS_SET_FILE_TIMES, static_cast<unsigned long long>(fd), 0,
      reinterpret_cast<unsigned long long>(&modified),
      reinterpret_cast<unsigned long long>(&accessed)));
}

} // namespace LIBC_NAMESPACE_DECL