// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file dos64_fseek64.cpp
 * @brief fseek() with a 64-bit offset, as long has 32 bits in DOS64's ABI
 * (D111).
 */

#include "src/stdio/dos64_fseek64.h"

#include "src/__support/File/file.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, dos64_fseek64,
                   (::FILE * stream, int64_t offset, int origin)) {
  auto result =
      reinterpret_cast<LIBC_NAMESPACE::File *>(stream)->seek(offset, origin);
  if (!result.has_value()) {
    libc_errno = result.error();
    return -1;
  }
  return 0;
}

} // namespace LIBC_NAMESPACE_DECL