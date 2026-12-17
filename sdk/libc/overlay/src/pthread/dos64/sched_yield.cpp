// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file sched_yield.cpp
 * @brief sched_yield() on DOS64: lets the other fibers that can go on run
 * (D084).
 */

#include "src/sched/sched_yield.h"

#include "src/__support/common.h"
#include "src/pthread/dos64/fiber.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, sched_yield, ()) {
  fiber::yield();
  return 0;
}

} // namespace LIBC_NAMESPACE_DECL