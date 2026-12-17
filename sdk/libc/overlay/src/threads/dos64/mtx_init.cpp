// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file mtx_init.cpp
 * @brief mtx_init() on DOS64: a recursive mutex may be locked again by the
 * fiber that holds it (D084).
 */

#include "src/threads/mtx_init.h"

#include "src/__support/common.h"
#include "src/string/memset.h"
#include <threads.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, mtx_init, (mtx_t * mutex, int type)) {
  LIBC_NAMESPACE::memset(mutex, 0, sizeof(*mutex));
  mutex->__recursive = (type & mtx_recursive) != 0;
  return thrd_success;
}

} // namespace LIBC_NAMESPACE_DECL