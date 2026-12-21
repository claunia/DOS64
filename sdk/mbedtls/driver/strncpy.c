// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file strncpy.c
 * @brief strncpy(), which libmbedtls_driver's X.509 and TLS need and the kernel does not export. In a file of its own,
 * so that a driver that has one does not take this one.
 */

#include <stddef.h>

char *strncpy(char *to, const char *from, size_t n)
{
    size_t i = 0;

    for(; i < n && from[i]; i++) to[i] = from[i];

    for(; i < n; i++) to[i] = 0;

    return to;
}