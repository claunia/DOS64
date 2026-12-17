// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file pthread_mutex_init.cpp
 * @brief pthread_mutex_init() on DOS64 (D084).
 */

#include "src/pthread/pthread_mutex_init.h"

#include "src/__support/common.h"
#include "src/pthread/pthread_mutexattr.h"
#include "src/string/memset.h"
#include <pthread.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, pthread_mutex_init,
                   (pthread_mutex_t * mutex,
                    const pthread_mutexattr_t *__restrict attr)) {
  int type = attr ? get_mutexattr_type(*attr) : PTHREAD_MUTEX_DEFAULT;
  LIBC_NAMESPACE::memset(mutex, 0, sizeof(*mutex));
  mutex->__recursive = type == PTHREAD_MUTEX_RECURSIVE;
  mutex->__error_checking = type == PTHREAD_MUTEX_ERRORCHECK;
  return 0;
}

} // namespace LIBC_NAMESPACE_DECL