// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file time-macros.h
 * @brief The clocks of DOS64: real time and the time since start-up, both
 * counted in milliseconds.
 */

#ifndef LLVM_LIBC_MACROS_DOS64_TIME_MACROS_H
#define LLVM_LIBC_MACROS_DOS64_TIME_MACROS_H

#define CLOCK_REALTIME 0
#define CLOCK_MONOTONIC 1
#define CLOCK_PROCESS_CPUTIME_ID 2
#define CLOCK_THREAD_CPUTIME_ID 3

#define CLOCKS_PER_SEC 1000

#endif // LLVM_LIBC_MACROS_DOS64_TIME_MACROS_H