// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file isatty.cpp
 * @brief isatty(): true for the console, the only terminal DOS64 has.
 */

#include "src/unistd/isatty.h"
#include "src/__support/OSUtil/dos64/posix.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, isatty, (int fd)) {
  long long info =
      dos64::syscall(DOS64_SYS_IOCTL, static_cast<unsigned long long>(fd),
                     DOS64_IOCTL_GET_INFO);
  if (info < 0) {
    libc_errno = EBADF;
    return 0;
  }
  // For files the bits hold the drive number instead.
  if ((info & DOS64_DEVICE_CHAR) &&
      (info & (DOS64_DEVICE_STDIN | DOS64_DEVICE_STDOUT)))
    return 1;
  libc_errno = ENOTTY;
  return 0;
}

} // namespace LIBC_NAMESPACE_DECL