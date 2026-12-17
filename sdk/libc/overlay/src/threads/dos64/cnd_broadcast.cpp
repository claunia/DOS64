// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file cnd_broadcast.cpp
 * @brief cnd_broadcast() on DOS64: every waiting fiber goes on (D084).
 */

#include "src/threads/cnd_broadcast.h"

#include "src/__support/common.h"
#include "src/pthread/dos64/fiber.h"
#include <threads.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, cnd_broadcast, (cnd_t * cond)) {
  fiber::wake(cond, true);
  return thrd_success;
}

} // namespace LIBC_NAMESPACE_DECL