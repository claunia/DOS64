// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file app.h
 * @brief What the start-up code tells the C library about the program.
 *
 * Filled by crt1 from the program's PIB before main runs.
 */

#ifndef LLVM_LIBC_CONFIG_DOS64_APP_H
#define LLVM_LIBC_CONFIG_DOS64_APP_H

#include "hdr/stdint_proxy.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

struct AppProperties {
  // The environment as a null-terminated array of NAME=value strings, as on
  // Linux.
  uintptr_t *env_ptr;

  // The program's dos64_pib.
  void *pib;

  // Milliseconds since start-up when the program started, for clock().
  unsigned long long start_ticks;
};

[[gnu::weak]] extern AppProperties app;

} // namespace LIBC_NAMESPACE_DECL

#endif // LLVM_LIBC_CONFIG_DOS64_APP_H