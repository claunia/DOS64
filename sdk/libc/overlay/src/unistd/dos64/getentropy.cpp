// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file getentropy.cpp
 * @brief getentropy() on DOS64: random bytes read from the RANDOM$ device.
 */

#include "src/unistd/getentropy.h"
#include "src/__support/OSUtil/dos64/posix.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, getentropy, (void *buffer, size_t length)) {
  if (length > 256) {
    libc_errno = EIO;
    return -1;
  }

  long long handle = dos64::syscall(
      DOS64_SYS_OPEN, reinterpret_cast<unsigned long long>("RANDOM$"),
      DOS64_OPEN_READ | DOS64_OPEN_NO_INHERIT, 0);
  if (handle < 0)
    return dos64::posix_result(handle);

  long long got =
      dos64::syscall(DOS64_SYS_READ, static_cast<unsigned long long>(handle),
                     reinterpret_cast<unsigned long long>(buffer), length);
  dos64::syscall(DOS64_SYS_CLOSE, static_cast<unsigned long long>(handle));

  if (got < 0)
    return dos64::posix_result(got);
  if (static_cast<size_t>(got) != length) {
    libc_errno = EIO;
    return -1;
  }
  return 0;
}

} // namespace LIBC_NAMESPACE_DECL