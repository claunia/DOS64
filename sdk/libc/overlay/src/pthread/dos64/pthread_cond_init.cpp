// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file pthread_cond_init.cpp
 * @brief pthread_cond_init() on DOS64 (D084).
 */

#include "src/pthread/pthread_cond_init.h"

#include "hdr/time_macros.h"
#include "src/__support/common.h"
#include "src/string/memset.h"
#include <pthread.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, pthread_cond_init,
                   (pthread_cond_t *__restrict cond,
                    const pthread_condattr_t *__restrict attr)) {
  LIBC_NAMESPACE::memset(cond, 0, sizeof(*cond));
  cond->__is_realtime = !attr || attr->clock == CLOCK_REALTIME;
  return 0;
}

} // namespace LIBC_NAMESPACE_DECL