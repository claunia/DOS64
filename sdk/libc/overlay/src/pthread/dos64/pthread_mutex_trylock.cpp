// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file pthread_mutex_trylock.cpp
 * @brief pthread_mutex_trylock() on DOS64 (D084).
 */

#include "src/pthread/pthread_mutex_trylock.h"

#include "hdr/errno_macros.h"
#include "src/__support/common.h"
#include "src/pthread/dos64/sync.h"
#include <pthread.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, pthread_mutex_trylock, (pthread_mutex_t * mutex)) {
  if (mutex->__ftxw.__word &&
      (mutex->__owner != static_cast<pid_t>(fiber::self()->id) ||
       !mutex->__recursive))
    return EBUSY;
  return fiber::mutex_lock(mutex, fiber::NO_DEADLINE);
}

} // namespace LIBC_NAMESPACE_DECL