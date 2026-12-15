// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file syscall.h
 * @brief Making DOS64 syscalls from inside the C library, and turning DOS
 * errors into errno values.
 */

#ifndef LLVM_LIBC_SRC___SUPPORT_OSUTIL_DOS64_SYSCALL_H
#define LLVM_LIBC_SRC___SUPPORT_OSUTIL_DOS64_SYSCALL_H

#include "hdr/errno_macros.h"
#include "src/__support/common.h"
#include "src/__support/macros/config.h"

#include <dos64/syscalls.h>

namespace LIBC_NAMESPACE_DECL {
namespace dos64 {

// Makes syscall `number`: the result, or a negated DOS64_E_* error.
LIBC_INLINE long long
syscall(unsigned long long number, unsigned long long a = 0,
        unsigned long long b = 0, unsigned long long c = 0,
        unsigned long long d = 0, unsigned long long e = 0,
        unsigned long long f = 0) {
  register unsigned long long r10 __asm__("r10") = d;
  register unsigned long long r8 __asm__("r8") = e;
  register unsigned long long r9 __asm__("r9") = f;
  long long result;

  __asm__ volatile("syscall"
                   : "=a"(result), "+D"(a), "+S"(b), "+d"(c), "+r"(r10),
                     "+r"(r8), "+r"(r9)
                   : "a"(number)
                   : "rcx", "r11", "memory");

  return result;
}

// The errno value for a negated DOS64_E_* error.
LIBC_INLINE int to_errno(long long result) {
  switch (-result) {
  case DOS64_E_FILE_NOT_FOUND:
  case DOS64_E_PATH_NOT_FOUND:
  case DOS64_E_NO_MORE_FILES:
  case DOS64_E_MODULE_NOT_FOUND:
    return ENOENT;
  case DOS64_E_TOO_MANY_OPEN:
    return EMFILE;
  case DOS64_E_ACCESS_DENIED:
  case DOS64_E_CANNOT_MAKE:
  case DOS64_E_SHARING_VIOLATION:
  case DOS64_E_LOCK_VIOLATION:
    return EACCES;
  case DOS64_E_INVALID_HANDLE:
    return EBADF;
  case DOS64_E_NO_MEMORY:
  case DOS64_E_ARENA_TRASHED:
    return ENOMEM;
  case DOS64_E_BAD_ENVIRONMENT:
    return E2BIG;
  case DOS64_E_BAD_FORMAT:
  case DOS64_E_NOT_A_PROGRAM:
  case DOS64_E_DLL_INIT_FAILED:
    return ENOEXEC;
  case DOS64_E_INVALID_DRIVE:
    return ENODEV;
  case DOS64_E_CURRENT_DIRECTORY:
    return EBUSY;
  case DOS64_E_NOT_SAME_DEVICE:
    return EXDEV;
  case DOS64_E_WRITE_PROTECT:
    return EROFS;
  case DOS64_E_SEEK:
    return ESPIPE;
  case DOS64_E_NOT_READY:
  case DOS64_E_WRITE_FAULT:
  case DOS64_E_READ_FAULT:
  case DOS64_E_GENERAL_FAILURE:
  case DOS64_E_FAIL_ON_CRITICAL:
    return EIO;
  case DOS64_E_DISK_FULL:
    return ENOSPC;
  case DOS64_E_NOT_SUPPORTED:
    return ENOTSUP;
  case DOS64_E_FILE_EXISTS:
    return EEXIST;
  case DOS64_E_BUFFER_TOO_SMALL:
    return ERANGE;
  case DOS64_E_DIRECTORY_NOT_EMPTY:
    return ENOTEMPTY;
  case DOS64_E_BAD_POINTER:
    return EFAULT;
  case DOS64_E_INVALID_FUNCTION:
  case DOS64_E_PROC_NOT_FOUND:
    return ENOSYS;
  default:
    return EINVAL;
  }
}

} // namespace dos64
} // namespace LIBC_NAMESPACE_DECL

#endif // LLVM_LIBC_SRC___SUPPORT_OSUTIL_DOS64_SYSCALL_H