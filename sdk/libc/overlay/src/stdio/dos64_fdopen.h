// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file dos64_fdopen.h
 * @brief A stream over a DOS64 handle the program already has, as fdopen()
 * gives one over a descriptor on POSIX systems (D111, D114).
 */

#ifndef LLVM_LIBC_SRC_STDIO_DOS64_FDOPEN_H
#define LLVM_LIBC_SRC_STDIO_DOS64_FDOPEN_H

#include "hdr/types/FILE.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

FILE *dos64_fdopen(int handle, const char *mode);

} // namespace LIBC_NAMESPACE_DECL

#endif // LLVM_LIBC_SRC_STDIO_DOS64_FDOPEN_H