// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file statvfs.cpp
 * @brief statvfs() on DOS64: the size and free space of the drive a path is on.
 */

#include "src/sys/statvfs/statvfs.h"
#include "hdr/limits_macros.h"
#include "src/__support/OSUtil/dos64/posix.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"
#include "src/sys/statvfs/dos64/statvfs_utils.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, statvfs,
                   (const char *__restrict path,
                    struct statvfs *__restrict buf)) {
  char full[PATH_MAX];
  long long result = dos64::syscall(
      DOS64_SYS_TRUENAME, reinterpret_cast<unsigned long long>(path),
      reinterpret_cast<unsigned long long>(full), sizeof(full));
  if (result < 0)
    return dos64::posix_result(result);
  return dos64::fill_statvfs(full[0], buf);
}

} // namespace LIBC_NAMESPACE_DECL