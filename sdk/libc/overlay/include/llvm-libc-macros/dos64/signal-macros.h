// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file signal-macros.h
 * @brief The signals of DOS64: the six C names, raised only by the program
 * itself, since DOS64 delivers none.
 */

#ifndef LLVM_LIBC_MACROS_DOS64_SIGNAL_MACROS_H
#define LLVM_LIBC_MACROS_DOS64_SIGNAL_MACROS_H

#include "../../__llvm-libc-common.h"

#define SIGINT 2
#define SIGILL 4
#define SIGABRT 6
#define SIGFPE 8
#define SIGSEGV 11
#define SIGTERM 15

#define SIG_ERR __LLVM_LIBC_CAST(reinterpret_cast, void (*)(int), -1)
#define SIG_DFL __LLVM_LIBC_CAST(reinterpret_cast, void (*)(int), 0)
#define SIG_IGN __LLVM_LIBC_CAST(reinterpret_cast, void (*)(int), 1)

#define SIGRTMIN 32
#define SIGRTMAX 63

#define NSIG 64
#define __NSIGSET_WORDS NSIG

#endif // LLVM_LIBC_MACROS_DOS64_SIGNAL_MACROS_H