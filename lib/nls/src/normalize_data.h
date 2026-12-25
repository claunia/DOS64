// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file normalize_data.h
 * @brief The tables of normalize.c, which tools/nls/gen_normalize.py generates in normalize_data.c.
 */

#ifndef DOS64_NLS_NORMALIZE_DATA_H
#define DOS64_NLS_NORMALIZE_DATA_H

#include <stdint.h>

#define NLS_DECOMPOSES 1  ///< HFS Plus decomposes the character.
#define NLS_COMPOSES   2  ///< NFC composes its two characters back into it.

/** A character's canonical mapping: one character, @c second 0, or two. Sorted by character. */
typedef struct
{
    uint16_t character, first, second;
    uint16_t flags;  ///< NLS_DECOMPOSES, NLS_COMPOSES.
} nls_decomposition;

/** A combining mark's canonical combining class. Sorted by character. */
typedef struct
{
    uint16_t character;
    uint8_t  ccc;
} nls_combining_entry;

extern const nls_decomposition   nls_decompositions[];
extern const unsigned            nls_decomposition_count;
extern const nls_combining_entry nls_combining_classes[];
extern const unsigned            nls_combining_class_count;

#endif  // DOS64_NLS_NORMALIZE_DATA_H