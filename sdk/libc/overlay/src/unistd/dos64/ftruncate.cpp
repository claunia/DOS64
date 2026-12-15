// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file ftruncate.cpp
 * @brief ftruncate(): sets the size at the given length and puts the position
 * back.
 */

#include "src/unistd/ftruncate.h"
#include "src/__support/OSUtil/dos64/posix.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, ftruncate, (int fd, off_t length)) {
  long long here =
      dos64::syscall(DOS64_SYS_SEEK, static_cast<unsigned long long>(fd), 0,
                     DOS64_SEEK_CURRENT);
  if (here < 0)
    return dos64::posix_result(here);
  long long result =
      dos64::syscall(DOS64_SYS_SEEK, static_cast<unsigned long long>(fd),
                     static_cast<unsigned long long>(length), DOS64_SEEK_SET);
  if (result >= 0)
    result =
        dos64::syscall(DOS64_SYS_TRUNCATE, static_cast<unsigned long long>(fd));
  dos64::syscall(DOS64_SYS_SEEK, static_cast<unsigned long long>(fd),
                 static_cast<unsigned long long>(here), DOS64_SEEK_SET);
  return dos64::posix_result(result);
}

} // namespace LIBC_NAMESPACE_DECL