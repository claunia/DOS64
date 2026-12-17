// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file pthread_getspecific.cpp
 * @brief pthread_getspecific() on DOS64: the running fiber's value (D084).
 */

#include "src/pthread/pthread_getspecific.h"

#include "src/__support/common.h"
#include "src/pthread/dos64/fiber.h"
#include <pthread.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(void *, pthread_getspecific, (pthread_key_t key)) {
  return key < fiber::KEYS ? fiber::self()->specific[key] : nullptr;
}

} // namespace LIBC_NAMESPACE_DECL