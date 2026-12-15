// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file chkstk.S
 * @brief The stack probe the compiler calls before a function makes a frame of a page or more.
 *
 * RAX holds the frame's size. Every page of the frame is touched from the top down, so that a frame larger than a page
 * cannot skip the guard page below the stack. RAX and RCX are kept, as the compiler expects.
 */

    .text
    .globl ___chkstk_ms
    .p2align 4
___chkstk_ms:
    pushq %rcx
    pushq %rax
    leaq 24(%rsp), %rcx         // The caller's stack pointer, before its call.
1:
    cmpq $0x1000, %rax
    jb 2f
    subq $0x1000, %rcx
    testq %rcx, (%rcx)          // Touch the next page down.
    subq $0x1000, %rax
    jmp 1b
2:
    subq %rax, %rcx
    testq %rcx, (%rcx)
    popq %rax
    popq %rcx
    ret