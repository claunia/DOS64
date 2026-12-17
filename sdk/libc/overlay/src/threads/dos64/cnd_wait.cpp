// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file cnd_wait.cpp
 * @brief cnd_wait() on DOS64 (D084).
 */

#include "src/threads/cnd_wait.h"

#include "src/__support/common.h"
#include "src/threads/dos64/sync.h"
#include <threads.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, cnd_wait, (cnd_t * cond, mtx_t *mutex)) {
  return fiber::cond_wait(cond, mutex, fiber::NO_DEADLINE) ? thrd_error
                                                           : thrd_success;
}

} // namespace LIBC_NAMESPACE_DECL