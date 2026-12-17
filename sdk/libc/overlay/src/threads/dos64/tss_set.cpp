// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file tss_set.cpp
 * @brief tss_set() on DOS64: the running fiber's value (D084).
 */

#include "src/threads/tss_set.h"

#include "src/__support/common.h"
#include "src/threads/dos64/fiber.h"
#include <threads.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, tss_set, (tss_t key, void *value)) {
  if (key >= fiber::KEYS)
    return thrd_error;
  fiber::self()->specific[key] = value;
  return thrd_success;
}

} // namespace LIBC_NAMESPACE_DECL