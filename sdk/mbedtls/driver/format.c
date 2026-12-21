// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file format.c
 * @brief snprintf for libmbedtls_driver: the kernel's dos64k_vformat() (driver ABI 14), which knows every conversion
 * mbedTLS's text uses.
 */

#include <stdarg.h>
#include <stddef.h>

#include <dos64/driver.h>

int dos64_mbedtls_snprintf(char *buffer, size_t size, const char *format, ...)
{
    va_list args;

    va_start(args, format);

    int n = dos64k_vformat(buffer, size, format, args);

    va_end(args);
    return n;
}