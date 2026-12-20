// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file errors.c
 * @brief DOS64's error codes as C's and C++'s errno values, for programs that report errors through errno or
 * std::errc, as the C++ library and ported programs do (D111).
 */

#include <dos64/dos64.h>

#include <errno.h>

int dos64_to_errno(int64_t result)
{
    switch(result < 0 ? -result : result)
    {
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
        case DOS64_E_INVALID_PASSWORD:
            return EACCES;
        case DOS64_E_SHARING_BUFFER_FULL:
            return ENOLCK;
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
        case DOS64_E_NO_AUDIO:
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
        case DOS64_E_WOULD_BLOCK:
            return EAGAIN;
        case DOS64_E_CONNECTION_REFUSED:
            return ECONNREFUSED;
        case DOS64_E_CONNECTION_RESET:
            return ECONNRESET;
        case DOS64_E_TIMED_OUT:
            return ETIMEDOUT;
        case DOS64_E_NOT_CONNECTED:
            return ENOTCONN;
        case DOS64_E_ADDRESS_IN_USE:
            return EADDRINUSE;
        case DOS64_E_HOST_UNREACHABLE:
            return EHOSTUNREACH;
        case DOS64_E_INTERRUPTED:
            return EINTR;
        case DOS64_E_INVALID_FUNCTION:
        case DOS64_E_PROC_NOT_FOUND:
        case DOS64_E_NO_REDIRECTOR:
            return ENOSYS;
        default:
            return EINVAL;
    }
}