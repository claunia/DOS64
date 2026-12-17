// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file dos64_fileno.h
 * @brief The DOS64 handle a stream reads and writes, as fileno() gives a
 * descriptor on POSIX systems (D111).
 */

#ifndef LLVM_LIBC_SRC_STDIO_DOS64_FILENO_H
#define LLVM_LIBC_SRC_STDIO_DOS64_FILENO_H

#include "hdr/types/FILE.h"
#include "src/__support/macros/config.h"
#include <stdint.h>

namespace LIBC_NAMESPACE_DECL {

int dos64_fileno(FILE *stream);

} // namespace LIBC_NAMESPACE_DECL

#endif // LLVM_LIBC_SRC_STDIO_DOS64_FILENO_H