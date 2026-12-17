// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file pthread_getthreadid_np.cpp
 * @brief pthread_getthreadid_np() on DOS64: the running fiber's id (D084).
 */

#include "src/pthread/pthread_getthreadid_np.h"

#include "src/__support/common.h"
#include "src/pthread/dos64/fiber.h"
#include <pthread.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(pthread_id_np_t, pthread_getthreadid_np, ()) {
  return fiber::self()->id;
}

} // namespace LIBC_NAMESPACE_DECL