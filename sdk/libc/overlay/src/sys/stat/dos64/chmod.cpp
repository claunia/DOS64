// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file chmod.cpp
 * @brief chmod(): without write permission for the owner, a file is read-only.
 */

#include "src/sys/stat/chmod.h"
#include "hdr/sys_stat_macros.h"
#include "src/__support/OSUtil/dos64/posix.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, chmod, (const char *path, mode_t mode)) {
  long long attributes = dos64::syscall(
      DOS64_SYS_GET_ATTRIBUTES, reinterpret_cast<unsigned long long>(path));
  if (attributes < 0)
    return dos64::posix_result(attributes);
  attributes &= ~DOS64_ATTR_READ_ONLY;
  if (!(mode & S_IWUSR))
    attributes |= DOS64_ATTR_READ_ONLY;
  return dos64::posix_result(dos64::syscall(
      DOS64_SYS_SET_ATTRIBUTES, reinterpret_cast<unsigned long long>(path),
      static_cast<unsigned long long>(attributes)));
}

} // namespace LIBC_NAMESPACE_DECL