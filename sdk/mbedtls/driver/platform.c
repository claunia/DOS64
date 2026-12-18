// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file platform.c
 * @brief What libmbedcrypto_driver asks of the kernel: its memory, through dos64k_alloc() and dos64k_free().
 */

#include <dos64/driver.h>
#include <stddef.h>
#include <stdint.h>

void *dos64_mbedtls_calloc(size_t count, size_t size)
{
    if(size && count > SIZE_MAX / size) return NULL;

    size_t   bytes = count * size;
    uint8_t *block = dos64k_alloc(bytes ? bytes : 1);

    if(block)
        for(size_t i = 0; i < bytes; i++) block[i] = 0;

    return block;
}

void dos64_mbedtls_free(void *block)
{
    if(block) dos64k_free(block);
}