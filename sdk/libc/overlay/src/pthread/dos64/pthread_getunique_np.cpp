// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file pthread_getunique_np.cpp
 * @brief pthread_getunique_np() on DOS64: a fiber's id, which libc++ takes for
 * a thread's (D084).
 */

#include "src/pthread/pthread_getunique_np.h"

#include "hdr/errno_macros.h"
#include "src/__support/common.h"
#include "src/pthread/dos64/fiber.h"
#include <pthread.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, pthread_getunique_np,
                   (const pthread_t *__restrict thread,
                    pthread_id_np_t *__restrict id)) {
  auto *of = static_cast<fiber::Fiber *>(thread->__attrib);
  if (!of)
    return ESRCH;
  *id = of->id;
  return 0;
}

} // namespace LIBC_NAMESPACE_DECL