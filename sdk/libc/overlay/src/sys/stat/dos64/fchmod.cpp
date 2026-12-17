// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file fchmod.cpp
 * @brief fchmod() on DOS64: an open file keeps its attributes, so only checks
 * the handle.
 */

#include "src/sys/stat/fchmod.h"
#include "src/__support/OSUtil/dos64/posix.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

// DOS keeps no permissions but read-only, which chmod sets by path; a file
// opened for writing is not read-only, so there is nothing to change.
LLVM_LIBC_FUNCTION(int, fchmod, (int fd, mode_t)) {
  dos64_file_info info;
  return dos64::posix_result(
      dos64::syscall(DOS64_SYS_FILE_INFO, static_cast<unsigned long long>(fd),
                     reinterpret_cast<unsigned long long>(&info)));
}

} // namespace LIBC_NAMESPACE_DECL