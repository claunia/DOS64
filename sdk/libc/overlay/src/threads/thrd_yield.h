// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file thrd_yield.h
 * @brief thrd_yield(), which C11 has and LLVM libc does not declare yet.
 */

#ifndef LLVM_LIBC_SRC_THREADS_THRD_YIELD_H
#define LLVM_LIBC_SRC_THREADS_THRD_YIELD_H

#include "src/__support/macros/config.h"
#include <threads.h>

namespace LIBC_NAMESPACE_DECL {

void thrd_yield(void);

} // namespace LIBC_NAMESPACE_DECL

#endif // LLVM_LIBC_SRC_THREADS_THRD_YIELD_H