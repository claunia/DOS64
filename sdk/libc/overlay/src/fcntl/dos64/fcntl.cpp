// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file fcntl.cpp
 * @brief fcntl(): duplicating, and asking about flags, which DOS64 does not
 * change.
 */

#include "src/fcntl/fcntl.h"
#include "hdr/fcntl_macros.h"
#include "src/__support/OSUtil/dos64/posix.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, fcntl, (int fd, int cmd, ...)) {
  switch (cmd) {
  case F_DUPFD: {
    long long result = dos64::syscall(DOS64_SYS_DUPLICATE,
                                      static_cast<unsigned long long>(fd));
    if (result < 0) {
      libc_errno = dos64::to_errno(result);
      return -1;
    }
    return static_cast<int>(result);
  }
  case F_GETFD:
  case F_GETFL:
  case F_SETFD:
  case F_SETFL:
    // Nothing DOS64 keeps per handle can be changed here yet.
    return 0;
  default:
    libc_errno = EINVAL;
    return -1;
  }
}

} // namespace LIBC_NAMESPACE_DECL