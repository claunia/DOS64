// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file strlen.c
 * @brief The C library function mbedTLS's big numbers need that the kernel does not export: strlen(), which
 * mbedtls_mpi_read_string() measures its text with. In a file of its own, so that a driver that has one does not take
 * this one.
 */

#include <stddef.h>

size_t strlen(const char *text)
{
    const char *end = text;

    while(*end) end++;

    return (size_t)(end - text);
}