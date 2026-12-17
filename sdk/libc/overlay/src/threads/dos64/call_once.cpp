// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file call_once.cpp
 * @brief call_once() on DOS64: a fiber that comes while another runs the
 * function waits for it (D084).
 */

#include "src/threads/call_once.h"

#include "src/__support/common.h"
#include "src/pthread/dos64/fiber.h"
#include <threads.h>

namespace LIBC_NAMESPACE_DECL {

// The flag's futex word: 0 before the call, 1 during it, 2 after it.
LLVM_LIBC_FUNCTION(void, call_once,
                   (once_flag * flag, __call_once_func_t func)) {
  while (flag->__word == 1)
    fiber::block(flag, fiber::NO_DEADLINE);
  if (flag->__word == 2)
    return;
  flag->__word = 1;
  func();
  flag->__word = 2;
  fiber::wake(flag, true);
}

} // namespace LIBC_NAMESPACE_DECL