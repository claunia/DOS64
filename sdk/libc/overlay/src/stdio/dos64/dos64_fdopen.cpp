// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file dos64_fdopen.cpp
 * @brief A stream over a DOS64 handle the program already has, as fdopen()
 * gives one over a descriptor on POSIX systems (D111, D114).
 */

#include "src/stdio/dos64_fdopen.h"

#include "src/__support/File/dos64/file.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(::FILE *, dos64_fdopen, (int handle, const char *mode)) {
  auto result = create_file_from_handle(handle, mode);
  if (!result.has_value()) {
    libc_errno = result.error();
    return nullptr;
  }
  return reinterpret_cast<::FILE *>(result.value());
}

} // namespace LIBC_NAMESPACE_DECL