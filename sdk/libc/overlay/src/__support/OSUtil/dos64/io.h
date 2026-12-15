// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file io.h
 * @brief Writing the C library's own messages to standard error on DOS64.
 */

#ifndef LLVM_LIBC_SRC___SUPPORT_OSUTIL_DOS64_IO_H
#define LLVM_LIBC_SRC___SUPPORT_OSUTIL_DOS64_IO_H

#include "src/__support/CPP/string_view.h"
#include "src/__support/macros/config.h"
#include "syscall.h"

namespace LIBC_NAMESPACE_DECL {

LIBC_INLINE void write_to_stderr(cpp::string_view msg) {
  dos64::syscall(DOS64_SYS_WRITE, DOS64_STDERR,
                 reinterpret_cast<unsigned long long>(msg.data()), msg.size());
}

} // namespace LIBC_NAMESPACE_DECL

#endif // LLVM_LIBC_SRC___SUPPORT_OSUTIL_DOS64_IO_H