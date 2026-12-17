// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file readlink.cpp
 * @brief readlink() on DOS64: no file is a symbolic link.
 */

#include "src/unistd/readlink.h"
#include "src/__support/OSUtil/dos64/posix.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(ssize_t, readlink,
                   (const char *__restrict path, char *__restrict, size_t)) {
  long long attributes = dos64::syscall(
      DOS64_SYS_GET_ATTRIBUTES, reinterpret_cast<unsigned long long>(path));
  if (attributes < 0)
    return dos64::posix_result(attributes);
  libc_errno = EINVAL;
  return -1;
}

} // namespace LIBC_NAMESPACE_DECL