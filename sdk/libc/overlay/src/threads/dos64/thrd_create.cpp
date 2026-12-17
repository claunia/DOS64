// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file thrd_create.cpp
 * @brief thrd_create() on DOS64: a new fiber, which runs from its next turn
 * (D084).
 */

#include "src/threads/thrd_create.h"

#include "src/__support/common.h"
#include "src/threads/dos64/fiber.h"
#include <threads.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, thrd_create,
                   (thrd_t * thread, thrd_start_t func, void *arg)) {
  // The fiber's start returns a pointer, whose low half is the int a C11
  // thread returns, as RAX holds EAX.
  fiber::Fiber *created =
      fiber::create(reinterpret_cast<void *(*)(void *)>(func), arg, 0, false);
  if (!created)
    return thrd_nomem;
  *thread = created;
  return thrd_success;
}

} // namespace LIBC_NAMESPACE_DECL