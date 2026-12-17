// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file thrd_yield.cpp
 * @brief thrd_yield() on DOS64: every other fiber that can go on runs first
 * (D084).
 */

#include "src/threads/thrd_yield.h"

#include "src/__support/common.h"
#include "src/threads/dos64/fiber.h"
#include <threads.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(void, thrd_yield, ()) { fiber::yield(); }

} // namespace LIBC_NAMESPACE_DECL