// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file tss_create.cpp
 * @brief tss_create() on DOS64: a key of the fibers' specific data (D084).
 */

#include "src/threads/tss_create.h"

#include "src/__support/common.h"
#include "src/pthread/dos64/fiber.h"
#include <threads.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, tss_create, (tss_t * key, tss_dtor_t destructor)) {
  return fiber::key_create(key, destructor) ? thrd_error : thrd_success;
}

} // namespace LIBC_NAMESPACE_DECL