// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file rename.cpp
 * @brief rename() on DOS64, replacing the destination as C requires.
 */

#include "src/stdio/rename.h"

#include "src/__support/OSUtil/dos64/syscall.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, rename, (const char *from, const char *to)) {
  auto old_name = reinterpret_cast<unsigned long long>(from);
  auto new_name = reinterpret_cast<unsigned long long>(to);
  long long result = dos64::syscall(DOS64_SYS_RENAME, old_name, new_name);

  // DOS refuses to rename onto an existing file; POSIX replaces it.
  if (result == -DOS64_E_FILE_EXISTS || result == -DOS64_E_ACCESS_DENIED) {
    long long attributes = dos64::syscall(DOS64_SYS_GET_ATTRIBUTES, new_name);

    if (attributes >= 0 && !(attributes & DOS64_ATTR_DIRECTORY) &&
        dos64::syscall(DOS64_SYS_DELETE, new_name) >= 0)
      result = dos64::syscall(DOS64_SYS_RENAME, old_name, new_name);
  }

  if (result >= 0)
    return 0;
  libc_errno = dos64::to_errno(result);
  return -1;
}

} // namespace LIBC_NAMESPACE_DECL