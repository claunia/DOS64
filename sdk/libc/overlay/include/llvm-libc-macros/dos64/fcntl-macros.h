// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file fcntl-macros.h
 * @brief The open flags and fcntl commands of DOS64, with Linux's values.
 *
 * O_BINARY and O_TEXT exist for programs written for DOS compilers; they change
 * nothing, as files are never translated.
 */

#ifndef LLVM_LIBC_MACROS_DOS64_FCNTL_MACROS_H
#define LLVM_LIBC_MACROS_DOS64_FCNTL_MACROS_H

#define O_RDONLY 00000000
#define O_WRONLY 00000001
#define O_RDWR 00000002
#define O_ACCMODE 00000003
#define O_CREAT 00000100
#define O_EXCL 00000200
#define O_NOCTTY 00000400
#define O_TRUNC 00001000
#define O_APPEND 00002000
#define O_NONBLOCK 00004000
#define O_DIRECTORY 00200000
#define O_CLOEXEC 02000000
#define O_BINARY 0
#define O_TEXT 0

#define AT_FDCWD -100

#define F_DUPFD 0
#define F_GETFD 1
#define F_SETFD 2
#define F_GETFL 3
#define F_SETFL 4

#define FD_CLOEXEC 1

#endif // LLVM_LIBC_MACROS_DOS64_FCNTL_MACROS_H