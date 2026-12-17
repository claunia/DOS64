// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file cnd_signal.cpp
 * @brief cnd_signal() on DOS64: one waiting fiber goes on (D084).
 */

#include "src/threads/cnd_signal.h"

#include "src/__support/common.h"
#include "src/pthread/dos64/fiber.h"
#include <threads.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, cnd_signal, (cnd_t * cond)) {
  fiber::wake(cond, false);
  return thrd_success;
}

} // namespace LIBC_NAMESPACE_DECL