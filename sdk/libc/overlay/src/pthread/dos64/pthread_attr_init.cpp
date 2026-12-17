// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file pthread_attr_init.cpp
 * @brief pthread_attr_init() on DOS64: joinable, with the default stack (D084).
 */

#include "src/pthread/pthread_attr_init.h"

#include "src/__support/common.h"
#include <pthread.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, pthread_attr_init, (pthread_attr_t * attr)) {
  *attr = pthread_attr_t{
      PTHREAD_CREATE_JOINABLE, // Not detached
      nullptr,                 // Let the thread manage its stack
      0,                       // The default stack size
      0,                       // No guard page
  };
  return 0;
}

} // namespace LIBC_NAMESPACE_DECL