// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file pathconf.cpp
 * @brief pathconf() on DOS64: the limits of names and paths, the same on every
 * drive.
 */

#include "src/unistd/pathconf.h"
#include "hdr/limits_macros.h"
#include "hdr/unistd_macros.h"
#include "src/__support/OSUtil/dos64/posix.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(long, pathconf, (const char *path, int name)) {
  long long attributes = dos64::syscall(
      DOS64_SYS_GET_ATTRIBUTES, reinterpret_cast<unsigned long long>(path));
  if (attributes < 0)
    return dos64::posix_result(attributes);

  switch (name) {
  case _PC_NAME_MAX:
    return NAME_MAX;
  case _PC_PATH_MAX:
    return PATH_MAX;
  case _PC_LINK_MAX:
    return 1;
  case _PC_2_SYMLINKS:
    return 0;
  case _PC_FILESIZEBITS:
    return 64;
  default:
    libc_errno = EINVAL;
    return -1;
  }
}

} // namespace LIBC_NAMESPACE_DECL