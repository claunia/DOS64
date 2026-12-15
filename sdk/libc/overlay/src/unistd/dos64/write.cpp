// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file write.cpp
 * @brief write() to a DOS64 handle.
 */

#include "src/unistd/write.h"
#include "src/__support/OSUtil/dos64/posix.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(ssize_t, write, (int fd, const void *buf, size_t count)) {
  long long result =
      dos64::syscall(DOS64_SYS_WRITE, static_cast<unsigned long long>(fd),
                     reinterpret_cast<unsigned long long>(buf), count);
  if (result < 0) {
    libc_errno = dos64::to_errno(result);
    return -1;
  }
  return static_cast<ssize_t>(result);
}

} // namespace LIBC_NAMESPACE_DECL