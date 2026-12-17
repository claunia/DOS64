// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file tss_get.cpp
 * @brief tss_get() on DOS64: the running fiber's value (D084).
 */

#include "src/threads/tss_get.h"

#include "src/__support/common.h"
#include "src/pthread/dos64/fiber.h"
#include <threads.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(void *, tss_get, (tss_t key)) {
  return key < fiber::KEYS ? fiber::self()->specific[key] : nullptr;
}

} // namespace LIBC_NAMESPACE_DECL