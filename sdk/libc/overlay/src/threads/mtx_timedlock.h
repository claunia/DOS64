// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file mtx_timedlock.h
 * @brief mtx_timedlock(), which C11 has and LLVM libc does not declare yet.
 */

#ifndef LLVM_LIBC_SRC_THREADS_MTX_TIMEDLOCK_H
#define LLVM_LIBC_SRC_THREADS_MTX_TIMEDLOCK_H

#include "src/__support/macros/config.h"
#include <threads.h>

namespace LIBC_NAMESPACE_DECL {

int mtx_timedlock(mtx_t *__restrict mutex,
                  const struct timespec *__restrict time_point);

} // namespace LIBC_NAMESPACE_DECL

#endif // LLVM_LIBC_SRC_THREADS_MTX_TIMEDLOCK_H