// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file pthread_cond_wait.cpp
 * @brief pthread_cond_wait() on DOS64 (D084).
 */

#include "src/pthread/pthread_cond_wait.h"

#include "src/__support/common.h"
#include "src/pthread/dos64/sync.h"
#include <pthread.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, pthread_cond_wait,
                   (pthread_cond_t *__restrict cond,
                    pthread_mutex_t *__restrict mutex)) {
  return fiber::cond_wait(cond, mutex, fiber::NO_DEADLINE);
}

} // namespace LIBC_NAMESPACE_DECL