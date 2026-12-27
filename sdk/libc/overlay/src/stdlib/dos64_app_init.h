// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file dos64_app_init.h
 * @brief Telling the C library about the program, which both start-up codes
 * do (D429).
 */

#ifndef LLVM_LIBC_SRC_STDLIB_DOS64_APP_INIT_H
#define LLVM_LIBC_SRC_STDLIB_DOS64_APP_INIT_H

#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

// Fills app (config/app.h) from the program's PIB, taken with
// DOS64_SYS_GET_PIB: the PIB itself, the start-up tick, and the environment
// as a null-terminated array of NAME=value strings, which getenv() reads.
// Returns false when the array could not be allocated, with app.env_ptr
// pointing at an empty environment all the same, so getenv() stays safe.
// crt1 of executables and sapcrt1 of Sapphire programs call it before the
// constructors run, because a constructor may call getenv() already.
extern "C" bool dos64_app_init(void);

} // namespace LIBC_NAMESPACE_DECL

#endif // LLVM_LIBC_SRC_STDLIB_DOS64_APP_INIT_H