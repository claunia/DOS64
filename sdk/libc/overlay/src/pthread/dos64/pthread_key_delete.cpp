// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file pthread_key_delete.cpp
 * @brief pthread_key_delete() on DOS64 (D084).
 */

#include "src/pthread/pthread_key_delete.h"

#include "src/__support/common.h"
#include "src/pthread/dos64/fiber.h"
#include <pthread.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, pthread_key_delete, (pthread_key_t key)) {
  return fiber::key_delete(key);
}

} // namespace LIBC_NAMESPACE_DECL