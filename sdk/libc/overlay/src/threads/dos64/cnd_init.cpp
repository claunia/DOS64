// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file cnd_init.cpp
 * @brief cnd_init() on DOS64: a condition variable is only the address its
 * waiters wait for (D084).
 */

#include "src/threads/cnd_init.h"

#include "src/__support/common.h"
#include "src/string/memset.h"
#include <threads.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, cnd_init, (cnd_t * cond)) {
  LIBC_NAMESPACE::memset(cond, 0, sizeof(*cond));
  return thrd_success;
}

} // namespace LIBC_NAMESPACE_DECL