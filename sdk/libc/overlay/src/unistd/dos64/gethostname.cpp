// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file gethostname.cpp
 * @brief gethostname() on DOS64: COMPUTERNAME from the environment, as on
 * Windows, or "DOS64" until the network has a name of its own (M15).
 */

#include "src/unistd/gethostname.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"
#include "src/stdlib/getenv.h"
#include "src/string/memcpy.h"
#include "src/string/strlen.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, gethostname, (char *name, size_t size)) {
  const char *host = LIBC_NAMESPACE::getenv("COMPUTERNAME");
  if (!host || !*host)
    host = "DOS64";
  size_t length = LIBC_NAMESPACE::strlen(host);
  if (length >= size) {
    libc_errno = ENAMETOOLONG;
    return -1;
  }
  LIBC_NAMESPACE::memcpy(name, host, length + 1);
  return 0;
}

} // namespace LIBC_NAMESPACE_DECL