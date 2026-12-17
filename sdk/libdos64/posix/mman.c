// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file mman.c
 * @brief mmap(), munmap() and mprotect(): anonymous memory from DOS64's memory blocks (D020).
 */

#include <dos64/dos64.h>
#include <errno.h>
#include <string.h>
#include <sys/mman.h>

void *mmap(void *address, size_t length, int protection, int flags, int fd, off_t offset)
{
    (void)address;
    (void)offset;

    if(!(flags & MAP_ANONYMOUS) || fd != -1)
    {
        errno = ENODEV;
        return MAP_FAILED;
    }

    if((flags & MAP_FIXED) || length == 0)
    {
        errno = EINVAL;
        return MAP_FAILED;
    }

    void *block = dos64_allocate(length, protection & PROT_EXEC ? DOS64_MEMORY_EXECUTE : 0);

    if(!block)
    {
        errno = ENOMEM;
        return MAP_FAILED;
    }

    memset(block, 0, length);
    return block;
}

int munmap(void *address, size_t length)
{
    (void)length;

    if(dos64_free(address) < 0)
    {
        errno = EINVAL;
        return -1;
    }

    return 0;
}

int mprotect(void *address, size_t length, int protection)
{
    (void)address;
    (void)length;
    (void)protection;
    return 0;
}