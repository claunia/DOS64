// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file pthread_setspecific.cpp
 * @brief pthread_setspecific() on DOS64 (D084).
 */

#include "src/pthread/pthread_setspecific.h"

#include "hdr/errno_macros.h"
#include "src/__support/common.h"
#include "src/pthread/dos64/fiber.h"
#include <pthread.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, pthread_setspecific,
                   (pthread_key_t key, const void *value)) {
  if (key >= fiber::KEYS)
    return EINVAL;
  fiber::self()->specific[key] = const_cast<void *>(value);
  return 0;
}

} // namespace LIBC_NAMESPACE_DECL