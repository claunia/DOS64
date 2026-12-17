// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file mman.h
 * @brief mmap(), munmap() and mprotect(), from the SDK's POSIX shim: anonymous memory only, from DOS64's memory
 * blocks.
 *
 * A block asked for as executable is writable too (D020), and protections never change: mprotect() succeeds without
 * doing anything, which is what code that makes code at run time needs.
 */

#ifndef DOS64_SYS_MMAN_H
#define DOS64_SYS_MMAN_H

#include <stddef.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define PROT_NONE  0x0
#define PROT_READ  0x1
#define PROT_WRITE 0x2
#define PROT_EXEC  0x4

#define MAP_SHARED    0x01
#define MAP_PRIVATE   0x02
#define MAP_FIXED     0x10
#define MAP_ANONYMOUS 0x20
#define MAP_ANON      MAP_ANONYMOUS

#define MAP_FAILED ((void *)-1)

    /** Anonymous memory of @p length bytes, zeroed; MAP_FAILED for files and fixed addresses. */
    void *mmap(void *address, size_t length, int protection, int flags, int fd, off_t offset);

    /** Frees what mmap() gave, all of it. */
    int munmap(void *address, size_t length);

    int mprotect(void *address, size_t length, int protection);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SYS_MMAN_H