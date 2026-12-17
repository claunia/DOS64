// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file pthread_key_create.cpp
 * @brief pthread_key_create() on DOS64 (D084).
 */

#include "src/pthread/pthread_key_create.h"

#include "src/__support/common.h"
#include "src/pthread/dos64/fiber.h"
#include <pthread.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, pthread_key_create,
                   (pthread_key_t * key, __pthread_tss_dtor_t dtor)) {
  return fiber::key_create(key, dtor);
}

} // namespace LIBC_NAMESPACE_DECL