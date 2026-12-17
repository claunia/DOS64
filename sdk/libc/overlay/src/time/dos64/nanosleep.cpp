// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file nanosleep.cpp
 * @brief nanosleep() on DOS64, in whole milliseconds, which is what the kernel
 * sleeps in; the program's other threads run meanwhile (D084).
 */

#include "src/time/nanosleep.h"

#include "hdr/types/struct_timespec.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"
#include "src/pthread/dos64/fiber.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, nanosleep, (const timespec *req, timespec *rem)) {
  if (!req || req->tv_sec < 0 || req->tv_nsec < 0 ||
      req->tv_nsec >= 1000000000) {
    libc_errno = EINVAL;
    return -1;
  }

  // Rounded up, as a sleep may be longer but never shorter.
  unsigned long long ms =
      static_cast<unsigned long long>(req->tv_sec) * 1000 +
      static_cast<unsigned long long>(req->tv_nsec + 999999) / 1000000;

  fiber::sleep(static_cast<long long>(ms));

  if (rem) {
    rem->tv_sec = 0;
    rem->tv_nsec = 0;
  }
  return 0;
}

} // namespace LIBC_NAMESPACE_DECL