// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file pthread_create.cpp
 * @brief pthread_create() on DOS64: a new fiber, which runs from its next turn
 * (D084).
 */

#include "src/pthread/pthread_create.h"

#include "hdr/errno_macros.h"
#include "src/__support/common.h"
#include "src/pthread/dos64/fiber.h"
#include <pthread.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, pthread_create,
                   (pthread_t *__restrict thread,
                    const pthread_attr_t *__restrict attr,
                    __pthread_start_t func, void *arg)) {
  fiber::Fiber *created =
      fiber::create(func, arg, attr ? attr->__stacksize : 0,
                    attr && attr->__detachstate == PTHREAD_CREATE_DETACHED);
  if (!created)
    return EAGAIN;
  thread->__attrib = created;
  return 0;
}

} // namespace LIBC_NAMESPACE_DECL