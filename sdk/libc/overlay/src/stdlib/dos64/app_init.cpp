// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file app_init.cpp
 * @brief What the start-up code tells the C library about the program
 * (D429).
 *
 * The single definition of app, which config/app.h declares weak: crt1 used
 * to define it for executables, but a Sapphire .APP or .ACC has no crt1 —
 * sapcrt1 is its start-up — so the weak symbol resolved to zero and the
 * first getenv() page-faulted. The definition lives in the C library itself
 * now, and both start-ups fill it through dos64_app_init() before the
 * constructors run.
 *
 * The PIB comes from DOS64_SYS_GET_PIB rather than a parameter: for a .APP,
 * mapped into its host's address space and run on the host's thread (D403),
 * it is the host's PIB, which is the environment the program actually runs
 * with.
 */

#include "src/stdlib/dos64_app_init.h"

#include "config/app.h"
#include "src/__support/OSUtil/dos64/syscall.h"
#include "src/__support/macros/config.h"
#include "src/stdlib/malloc.h"

#include <dos64/syscalls.h>

namespace LIBC_NAMESPACE_DECL {

AppProperties app;

} // namespace LIBC_NAMESPACE_DECL

namespace {

unsigned long long length(const char *s) {
  unsigned long long n = 0;
  while (s[n])
    ++n;
  return n;
}

} // namespace

extern "C" bool dos64_app_init(void) {
  using namespace LIBC_NAMESPACE;

  long long pib_result = dos64::syscall(DOS64_SYS_GET_PIB);
  auto *pib = pib_result > 0 ? reinterpret_cast<dos64_pib *>(pib_result)
                             : nullptr;

  app.pib = pib;
  app.start_ticks =
      static_cast<unsigned long long>(dos64::syscall(DOS64_SYS_TICKS));

  // The environment: an array of pointers into the PIB's block.
  const char *block = pib ? pib->environment : nullptr;
  unsigned long long variables = 0;
  for (const char *e = block; e && *e; e += length(e) + 1)
    ++variables;

  auto **envp = static_cast<char **>(
      malloc(sizeof(char *) * static_cast<unsigned>(variables + 1)));
  if (!envp) {
    // getenv() must stay safe: an empty environment.
    static char *empty[1] = {nullptr};
    app.env_ptr = reinterpret_cast<uintptr_t *>(empty);
    return false;
  }

  unsigned long long at = 0;
  for (char *e = const_cast<char *>(block); e && *e; e += length(e) + 1)
    envp[at++] = e;
  envp[at] = nullptr;

  // getenv() reads it from here: there is no POSIX environ (D111).
  app.env_ptr = reinterpret_cast<uintptr_t *>(envp);
  return true;
}