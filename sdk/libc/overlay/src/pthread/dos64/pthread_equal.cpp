// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file pthread_equal.cpp
 * @brief pthread_equal() on DOS64 (D084).
 */

#include "src/pthread/pthread_equal.h"

#include "src/__support/common.h"
#include <pthread.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, pthread_equal, (pthread_t lhs, pthread_t rhs)) {
  return lhs.__attrib == rhs.__attrib;
}

} // namespace LIBC_NAMESPACE_DECL