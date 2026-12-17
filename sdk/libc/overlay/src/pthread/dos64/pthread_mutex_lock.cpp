// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file pthread_mutex_lock.cpp
 * @brief pthread_mutex_lock() on DOS64: waits for the mutex while it is held
 * (D084).
 */

#include "src/pthread/pthread_mutex_lock.h"

#include "src/__support/common.h"
#include "src/pthread/dos64/sync.h"
#include <pthread.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, pthread_mutex_lock, (pthread_mutex_t * mutex)) {
  return fiber::mutex_lock(mutex, fiber::NO_DEADLINE);
}

} // namespace LIBC_NAMESPACE_DECL