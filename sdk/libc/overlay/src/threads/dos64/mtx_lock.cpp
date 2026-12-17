// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file mtx_lock.cpp
 * @brief mtx_lock() on DOS64 (D084).
 */

#include "src/threads/mtx_lock.h"

#include "src/__support/common.h"
#include "src/pthread/dos64/sync.h"
#include <threads.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, mtx_lock, (mtx_t * mutex)) {
  return fiber::mutex_lock(mutex, fiber::NO_DEADLINE) ? thrd_error
                                                      : thrd_success;
}

} // namespace LIBC_NAMESPACE_DECL