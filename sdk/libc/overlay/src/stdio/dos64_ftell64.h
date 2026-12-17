// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file dos64_ftell64.h
 * @brief ftell() with a 64-bit result, as long has 32 bits in DOS64's ABI
 * (D111).
 */

#ifndef LLVM_LIBC_SRC_STDIO_DOS64_FTELL64_H
#define LLVM_LIBC_SRC_STDIO_DOS64_FTELL64_H

#include "hdr/types/FILE.h"
#include "src/__support/macros/config.h"
#include <stdint.h>

namespace LIBC_NAMESPACE_DECL {

int64_t dos64_ftell64(FILE *stream);

} // namespace LIBC_NAMESPACE_DECL

#endif // LLVM_LIBC_SRC_STDIO_DOS64_FTELL64_H