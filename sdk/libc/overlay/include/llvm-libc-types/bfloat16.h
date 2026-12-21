// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file bfloat16.h
 * @brief bfloat16, the type of the library's bfloat16 functions: the "brain
 * floating point" number, the upper 16 bits of a float.
 *
 * LLVM libc's bfloat16 is a structure of one 16-bit member, which is passed and
 * returned in an integer register, where Clang's __bf16 goes in an SSE
 * register: this is that structure, which a program converts from and to a
 * float by its bits.
 */

#ifndef LLVM_LIBC_TYPES_BFLOAT16_H
#define LLVM_LIBC_TYPES_BFLOAT16_H

typedef struct {
  unsigned short bits;
} bfloat16;

#endif // LLVM_LIBC_TYPES_BFLOAT16_H