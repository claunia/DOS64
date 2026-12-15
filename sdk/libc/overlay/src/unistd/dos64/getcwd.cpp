// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file getcwd.cpp
 * @brief getcwd(): the current drive and directory, as "C:\\DIR".
 */

#include "src/unistd/getcwd.h"
#include "src/__support/OSUtil/dos64/posix.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(char *, getcwd, (char *buf, size_t size)) {
  if (!buf || size == 0) {
    libc_errno = EINVAL;
    return nullptr;
  }
  long long result = dos64::syscall(
      DOS64_SYS_GETCWD, 0, reinterpret_cast<unsigned long long>(buf), size);
  if (result < 0) {
    libc_errno = dos64::to_errno(result);
    return nullptr;
  }
  return buf;
}

} // namespace LIBC_NAMESPACE_DECL