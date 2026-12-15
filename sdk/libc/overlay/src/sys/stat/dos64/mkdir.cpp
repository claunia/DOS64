// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file mkdir.cpp
 * @brief mkdir(); DOS has no permissions to give.
 */

#include "src/sys/stat/mkdir.h"
#include "src/__support/OSUtil/dos64/posix.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, mkdir, (const char *path, mode_t)) {
  return dos64::posix_result(dos64::syscall(
      DOS64_SYS_MKDIR, reinterpret_cast<unsigned long long>(path)));
}

} // namespace LIBC_NAMESPACE_DECL