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

// LLVM's own build defines DOS64_LIBC_NO_BFLOAT16: its code takes in LLVM
// libc's internal bfloat16, a class, and math.h's would clash with it.
#ifndef DOS64_LIBC_NO_BFLOAT16
typedef struct {
  unsigned short bits;
} bfloat16;

#define LIBC_TYPES_HAS_BFLOAT16
#endif

#endif // LLVM_LIBC_TYPES_BFLOAT16_H