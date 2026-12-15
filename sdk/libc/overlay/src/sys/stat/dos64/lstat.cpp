// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file lstat.cpp
 * @brief lstat(), which is stat() as DOS64 has no links.
 */

#include "src/sys/stat/lstat.h"
#include "src/__support/OSUtil/dos64/posix.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, lstat,
                   (const char *__restrict path, struct stat *__restrict st)) {
  dos64_file_info info;
  long long result = dos64::syscall(
      DOS64_SYS_GET_INFO, reinterpret_cast<unsigned long long>(path),
      reinterpret_cast<unsigned long long>(&info));
  if (result < 0)
    return dos64::posix_result(result);
  dos64::to_stat(info, false, st);
  return 0;
}

} // namespace LIBC_NAMESPACE_DECL