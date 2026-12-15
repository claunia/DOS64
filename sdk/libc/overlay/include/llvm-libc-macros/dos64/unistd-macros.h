// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file unistd-macros.h
 * @brief The unistd constants of DOS64.
 */

#ifndef LLVM_LIBC_MACROS_DOS64_UNISTD_MACROS_H
#define LLVM_LIBC_MACROS_DOS64_UNISTD_MACROS_H

#define STDIN_FILENO 0
#define STDOUT_FILENO 1
#define STDERR_FILENO 2

#define F_OK 0
#define X_OK 1
#define W_OK 2
#define R_OK 4

#define _SC_PAGESIZE 1
#define _SC_PAGE_SIZE _SC_PAGESIZE
#define _SC_OPEN_MAX 4

#endif // LLVM_LIBC_MACROS_DOS64_UNISTD_MACROS_H