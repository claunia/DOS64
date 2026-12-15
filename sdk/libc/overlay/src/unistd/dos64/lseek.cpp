// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file lseek.cpp
 * @brief lseek() on a DOS64 handle.
 */

#include "src/unistd/lseek.h"
#include "hdr/stdio_macros.h"
#include "src/__support/OSUtil/dos64/posix.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(off_t, lseek, (int fd, off_t offset, int whence)) {
  int origin = whence == SEEK_SET   ? DOS64_SEEK_SET
               : whence == SEEK_CUR ? DOS64_SEEK_CURRENT
                                    : DOS64_SEEK_END;
  long long result = dos64::syscall(
      DOS64_SYS_SEEK, static_cast<unsigned long long>(fd),
      static_cast<unsigned long long>(offset), static_cast<unsigned>(origin));
  if (result < 0) {
    libc_errno = dos64::to_errno(result);
    return -1;
  }
  return static_cast<off_t>(result);
}

} // namespace LIBC_NAMESPACE_DECL