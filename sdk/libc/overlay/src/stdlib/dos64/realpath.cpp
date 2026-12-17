// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file realpath.cpp
 * @brief realpath() on DOS64: the full, canonical long path of a file or
 * directory that exists.
 */

#include "src/stdlib/realpath.h"
#include "hdr/limits_macros.h"
#include "src/__support/OSUtil/dos64/posix.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"
#include "src/stdlib/malloc.h"
#include "src/string/memcpy.h"
#include "src/string/strlen.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(char *, realpath,
                   (const char *__restrict path, char *__restrict resolved)) {
  if (!path) {
    libc_errno = EINVAL;
    return nullptr;
  }

  char full[PATH_MAX];
  long long result = dos64::syscall(
      DOS64_SYS_TRUENAME, reinterpret_cast<unsigned long long>(path),
      reinterpret_cast<unsigned long long>(full), sizeof(full));
  if (result < 0) {
    dos64::posix_result(result);
    return nullptr;
  }

  // The path must name something; a drive's root always does.
  size_t length = LIBC_NAMESPACE::strlen(full);
  if (length > 3) {
    long long attributes = dos64::syscall(
        DOS64_SYS_GET_ATTRIBUTES, reinterpret_cast<unsigned long long>(full));
    if (attributes < 0) {
      dos64::posix_result(attributes);
      return nullptr;
    }
  }

  if (!resolved) {
    resolved = static_cast<char *>(LIBC_NAMESPACE::malloc(length + 1));
    if (!resolved) {
      libc_errno = ENOMEM;
      return nullptr;
    }
  }
  LIBC_NAMESPACE::memcpy(resolved, full, length + 1);
  return resolved;
}

} // namespace LIBC_NAMESPACE_DECL