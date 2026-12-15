// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file getppid.cpp
 * @brief getppid(): the DOS64 process id of the parent, 0 for the first
 * program.
 */

#include "src/unistd/getppid.h"
#include "src/__support/OSUtil/dos64/posix.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(pid_t, getppid, ()) {
  auto *pib = reinterpret_cast<dos64_pib *>(dos64::syscall(DOS64_SYS_GET_PIB));
  return static_cast<pid_t>(pib->parent_id);
}

} // namespace LIBC_NAMESPACE_DECL