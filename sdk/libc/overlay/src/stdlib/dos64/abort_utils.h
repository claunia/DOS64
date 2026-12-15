// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file abort_utils.h
 * @brief abort() on DOS64, which has no signals: the program ends with code 3,
 * as DOS C libraries did.
 */

#ifndef LLVM_LIBC_SRC_STDLIB_DOS64_ABORT_UTILS_H
#define LLVM_LIBC_SRC_STDLIB_DOS64_ABORT_UTILS_H

#include "src/__support/OSUtil/exit.h"
#include "src/__support/OSUtil/io.h"
#include "src/__support/common.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {
namespace abort_utils {

[[noreturn]] LIBC_INLINE void abort() {
  write_to_stderr("Abnormal program termination\n");
  internal::exit(3);
}

} // namespace abort_utils
} // namespace LIBC_NAMESPACE_DECL

#endif // LLVM_LIBC_SRC_STDLIB_DOS64_ABORT_UTILS_H