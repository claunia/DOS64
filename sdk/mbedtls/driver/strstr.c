// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file strstr.c
 * @brief strstr(), which libmbedtls_driver's X.509 and TLS need and the kernel does not export. In a file of its own,
 * so that a driver that has one does not take this one.
 */

#include <stddef.h>

char *strstr(const char *text, const char *word)
{
    for(;; text++)
    {
        size_t i = 0;

        while(word[i] && text[i] == word[i]) i++;

        if(!word[i]) return (char *)text;

        if(!*text) return NULL;
    }
}