// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file exit.cpp
 * @brief Ending the program on DOS64.
 */

#include "src/__support/OSUtil/exit.h"
#include "src/__support/macros/config.h"
#include "syscall.h"

namespace LIBC_NAMESPACE_DECL {
namespace internal {

[[noreturn]] void exit(int status) {
  for (;;)
    dos64::syscall(DOS64_SYS_EXIT, static_cast<unsigned long long>(status));
}

} // namespace internal
} // namespace LIBC_NAMESPACE_DECL