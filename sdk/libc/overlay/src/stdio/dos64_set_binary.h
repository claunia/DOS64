// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file dos64_set_binary.h
 * @brief Puts a stream in binary or text mode, as MSVC's _setmode() does
 * (D256).
 */

#ifndef LLVM_LIBC_SRC_STDIO_DOS64_SET_BINARY_H
#define LLVM_LIBC_SRC_STDIO_DOS64_SET_BINARY_H

#include "hdr/types/FILE.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

int dos64_set_binary(FILE *stream, int binary);

} // namespace LIBC_NAMESPACE_DECL

#endif // LLVM_LIBC_SRC_STDIO_DOS64_SET_BINARY_H