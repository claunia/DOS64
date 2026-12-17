// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file dos64_fileno.cpp
 * @brief The DOS64 handle a stream reads and writes, as fileno() gives a
 * descriptor on POSIX systems (D111).
 */

#include "src/stdio/dos64_fileno.h"

#include "src/__support/File/file.h"
#include "src/__support/common.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, dos64_fileno, (::FILE * stream)) {
  return get_fileno(reinterpret_cast<LIBC_NAMESPACE::File *>(stream));
}

} // namespace LIBC_NAMESPACE_DECL