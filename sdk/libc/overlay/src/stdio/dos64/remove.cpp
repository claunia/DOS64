// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file remove.cpp
 * @brief remove() on DOS64: deletes a file, or an empty directory.
 */

#include "src/stdio/remove.h"

#include "src/__support/OSUtil/dos64/syscall.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, remove, (const char *path)) {
  auto name = reinterpret_cast<unsigned long long>(path);
  long long attributes = dos64::syscall(DOS64_SYS_GET_ATTRIBUTES, name);
  long long result;

  if (attributes >= 0 && (attributes & DOS64_ATTR_DIRECTORY))
    result = dos64::syscall(DOS64_SYS_RMDIR, name);
  else
    result = dos64::syscall(DOS64_SYS_DELETE, name);

  if (result >= 0)
    return 0;
  libc_errno = dos64::to_errno(result);
  return -1;
}

} // namespace LIBC_NAMESPACE_DECL