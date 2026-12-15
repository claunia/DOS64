// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file open.cpp
 * @brief open() through DOS64_SYS_OPEN.
 */

#include "src/fcntl/open.h"
#include "hdr/fcntl_macros.h"
#include "hdr/sys_stat_macros.h"
#include "src/__support/OSUtil/dos64/posix.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"
#include <stdarg.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, open, (const char *path, int flags, ...)) {
  unsigned dos_flags = (flags & O_ACCMODE) == O_RDWR     ? DOS64_OPEN_READ_WRITE
                       : (flags & O_ACCMODE) == O_WRONLY ? DOS64_OPEN_WRITE
                                                         : DOS64_OPEN_READ;
  if (flags & O_CREAT)
    dos_flags |= DOS64_OPEN_CREATE;
  if (flags & O_TRUNC)
    dos_flags |= DOS64_OPEN_TRUNCATE;
  if (flags & O_EXCL)
    dos_flags |= DOS64_OPEN_EXCLUSIVE;
  if (flags & O_APPEND)
    dos_flags |= DOS64_OPEN_APPEND;
  if (flags & O_CLOEXEC)
    dos_flags |= DOS64_OPEN_NO_INHERIT;

  // A new file without any write permission is read-only.
  unsigned attributes = 0;
  if (flags & O_CREAT) {
    va_list ap;
    va_start(ap, flags);
    unsigned mode = va_arg(ap, unsigned);
    va_end(ap);
    if (!(mode & S_IWUSR))
      attributes = DOS64_ATTR_READ_ONLY;
  }

  long long result =
      dos64::syscall(DOS64_SYS_OPEN, reinterpret_cast<unsigned long long>(path),
                     dos_flags, attributes);
  if (result < 0) {
    libc_errno = dos64::to_errno(result);
    return -1;
  }
  return static_cast<int>(result);
}

} // namespace LIBC_NAMESPACE_DECL