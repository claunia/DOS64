// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file dos64_fseek64.h
 * @brief fseek() with a 64-bit offset, as long has 32 bits in DOS64's ABI
 * (D111).
 */

#ifndef LLVM_LIBC_SRC_STDIO_DOS64_FSEEK64_H
#define LLVM_LIBC_SRC_STDIO_DOS64_FSEEK64_H

#include "hdr/types/FILE.h"
#include "src/__support/macros/config.h"
#include <stdint.h>

namespace LIBC_NAMESPACE_DECL {

int dos64_fseek64(FILE *stream, int64_t offset, int origin);

} // namespace LIBC_NAMESPACE_DECL

#endif // LLVM_LIBC_SRC_STDIO_DOS64_FSEEK64_H