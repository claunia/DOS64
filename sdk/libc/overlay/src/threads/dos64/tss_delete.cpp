// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file tss_delete.cpp
 * @brief tss_delete() on DOS64 (D084).
 */

#include "src/threads/tss_delete.h"

#include "src/__support/common.h"
#include "src/threads/dos64/fiber.h"
#include <threads.h>

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(void, tss_delete, (tss_t key)) { fiber::key_delete(key); }

} // namespace LIBC_NAMESPACE_DECL