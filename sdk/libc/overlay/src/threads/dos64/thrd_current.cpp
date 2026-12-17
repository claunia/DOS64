// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file thrd_current.cpp
 * @brief thrd_current() on DOS64: the running fiber (D084).
 */

#include "src/threads/thrd_current.h"

#include "src/__support/common.h"
#include "src/pthread/dos64/fiber.h"
#include <threads.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(thrd_t, thrd_current, ()) { return fiber::self(); }

} // namespace LIBC_NAMESPACE_DECL