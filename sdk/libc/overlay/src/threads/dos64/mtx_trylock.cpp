// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file mtx_trylock.cpp
 * @brief mtx_trylock() on DOS64: thrd_busy when another fiber holds the
 * mutex, or this one and it is not recursive (D084).
 */

#include "src/threads/mtx_trylock.h"

#include "src/__support/common.h"
#include "src/pthread/dos64/sync.h"
#include <threads.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, mtx_trylock, (mtx_t * mutex)) {
  if (mutex->__ftxw.__word &&
      (mutex->__owner != static_cast<pid_t>(fiber::self()->id) ||
       !mutex->__recursive))
    return thrd_busy;
  return fiber::mutex_lock(mutex, fiber::NO_DEADLINE) ? thrd_error
                                                      : thrd_success;
}

} // namespace LIBC_NAMESPACE_DECL