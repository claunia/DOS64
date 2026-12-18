// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file string.c
 * @brief The C library function libmbedcrypto_driver needs that the kernel does not export: strcmp(), for looking
 * hashes up by name. In a file of its own, so that a driver that has one does not take this one.
 */

int strcmp(const char *a, const char *b)
{
    while(*a && *a == *b)
    {
        a++;
        b++;
    }

    return (unsigned char)*a - (unsigned char)*b;
}