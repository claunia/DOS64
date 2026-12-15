// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file close.cpp
 * @brief close() of a DOS64 handle.
 */

#include "src/unistd/close.h"
#include "src/__support/OSUtil/dos64/posix.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, close, (int fd)) {
  return dos64::posix_result(
      dos64::syscall(DOS64_SYS_CLOSE, static_cast<unsigned long long>(fd)));
}

} // namespace LIBC_NAMESPACE_DECL