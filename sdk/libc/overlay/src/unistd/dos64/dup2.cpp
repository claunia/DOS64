// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file dup2.cpp
 * @brief dup2() through DOS64_SYS_REDIRECT.
 */

#include "src/unistd/dup2.h"
#include "src/__support/OSUtil/dos64/posix.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, dup2, (int oldfd, int newfd)) {
  if (oldfd == newfd)
    return newfd;
  long long result =
      dos64::syscall(DOS64_SYS_REDIRECT, static_cast<unsigned long long>(oldfd),
                     static_cast<unsigned long long>(newfd));
  if (result < 0) {
    libc_errno = dos64::to_errno(result);
    return -1;
  }
  return newfd;
}

} // namespace LIBC_NAMESPACE_DECL