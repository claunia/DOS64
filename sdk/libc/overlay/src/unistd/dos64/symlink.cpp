// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file symlink.cpp
 * @brief symlink() on DOS64, whose file systems have no symbolic links.
 */

#include "src/unistd/symlink.h"
#include "src/__support/OSUtil/dos64/posix.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, symlink, (const char *, const char *)) {
  libc_errno = EPERM;
  return -1;
}

} // namespace LIBC_NAMESPACE_DECL