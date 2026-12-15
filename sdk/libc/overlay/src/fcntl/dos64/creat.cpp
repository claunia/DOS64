// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file creat.cpp
 * @brief creat(), as open() with O_CREAT and O_TRUNC.
 */

#include "src/fcntl/creat.h"
#include "hdr/fcntl_macros.h"
#include "hdr/sys_stat_macros.h"
#include "src/__support/OSUtil/dos64/posix.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, creat, (const char *path, int mode)) {
  unsigned attributes = mode & S_IWUSR ? 0 : DOS64_ATTR_READ_ONLY;
  long long result = dos64::syscall(
      DOS64_SYS_OPEN, reinterpret_cast<unsigned long long>(path),
      DOS64_OPEN_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_TRUNCATE, attributes);
  if (result < 0) {
    libc_errno = dos64::to_errno(result);
    return -1;
  }
  return static_cast<int>(result);
}

} // namespace LIBC_NAMESPACE_DECL