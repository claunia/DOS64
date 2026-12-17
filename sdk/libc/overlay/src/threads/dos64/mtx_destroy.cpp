// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file mtx_destroy.cpp
 * @brief mtx_destroy() on DOS64: nothing to free (D084).
 */

#include "src/threads/mtx_destroy.h"

#include "src/__support/common.h"
#include <threads.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(void, mtx_destroy, (mtx_t * mutex)) { (void)mutex; }

} // namespace LIBC_NAMESPACE_DECL