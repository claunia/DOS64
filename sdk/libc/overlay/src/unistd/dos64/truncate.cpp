// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file truncate.cpp
 * @brief truncate() on DOS64: the file is opened, cut or extended to the
 * length, and closed.
 */

#include "src/unistd/truncate.h"
#include "src/__support/OSUtil/dos64/posix.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"
#include "src/unistd/ftruncate.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, truncate, (const char *path, off_t length)) {
  long long handle =
      dos64::syscall(DOS64_SYS_OPEN, reinterpret_cast<unsigned long long>(path),
                     DOS64_OPEN_READ_WRITE, 0);
  if (handle < 0)
    return dos64::posix_result(handle);
  int result = LIBC_NAMESPACE::ftruncate(static_cast<int>(handle), length);
  dos64::syscall(DOS64_SYS_CLOSE, static_cast<unsigned long long>(handle));
  return result;
}

} // namespace LIBC_NAMESPACE_DECL