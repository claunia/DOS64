// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file access.cpp
 * @brief access(): whether a file exists, and is not read-only when writing is
 * asked.
 */

#include "src/unistd/access.h"
#include "hdr/unistd_macros.h"
#include "src/__support/OSUtil/dos64/posix.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, access, (const char *path, int mode)) {
  long long attributes = dos64::syscall(
      DOS64_SYS_GET_ATTRIBUTES, reinterpret_cast<unsigned long long>(path));
  if (attributes < 0) {
    libc_errno = dos64::to_errno(attributes);
    return -1;
  }
  if ((mode & W_OK) && (attributes & DOS64_ATTR_READ_ONLY)) {
    libc_errno = EACCES;
    return -1;
  }
  return 0;
}

} // namespace LIBC_NAMESPACE_DECL