// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file pthread_rwlock_init.cpp
 * @brief pthread_rwlock_init() on DOS64 (D084).
 */

#include "src/pthread/pthread_rwlock_init.h"

#include "src/__support/common.h"
#include "src/string/memset.h"
#include <pthread.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, pthread_rwlock_init,
                   (pthread_rwlock_t * rwlock,
                    const pthread_rwlockattr_t *__restrict)) {
  LIBC_NAMESPACE::memset(rwlock, 0, sizeof(*rwlock));
  return 0;
}

} // namespace LIBC_NAMESPACE_DECL