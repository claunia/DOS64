// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file thrd_exit.cpp
 * @brief thrd_exit() on DOS64: the fiber ends with @p result (D084).
 */

#include "src/threads/thrd_exit.h"

#include "src/__support/common.h"
#include "src/pthread/dos64/fiber.h"
#include <stdint.h>
#include <threads.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(void, thrd_exit, (int result)) {
  fiber::exit(reinterpret_cast<void *>(static_cast<intptr_t>(result)));
}

} // namespace LIBC_NAMESPACE_DECL