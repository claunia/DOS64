// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file dos64_setenv.h
 * @brief Setting and removing environment variables, which ISO C does not
 * give, as DOS64's own extension (D114, D122).
 */

#ifndef LLVM_LIBC_SRC_STDLIB_DOS64_SETENV_H
#define LLVM_LIBC_SRC_STDLIB_DOS64_SETENV_H

#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

int dos64_setenv(const char *name, const char *value);

} // namespace LIBC_NAMESPACE_DECL

#endif // LLVM_LIBC_SRC_STDLIB_DOS64_SETENV_H