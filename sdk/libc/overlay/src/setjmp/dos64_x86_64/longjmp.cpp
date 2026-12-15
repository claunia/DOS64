// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file longjmp.cpp
 * @brief longjmp() for the Microsoft x64 ABI of DOS64 programs.
 *
 * The buffer comes in RCX and the value in EDX; a value of 0 becomes 1.
 */

#include "src/setjmp/longjmp.h"
#include "hdr/offsetof_macros.h"
#include "src/__support/common.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

[[gnu::naked]]
LLVM_LIBC_FUNCTION(void, longjmp, (jmp_buf, int)) {
  asm(R"(
      movl %%edx, %%eax
      cmpl $0x1, %%eax
      adcl $0x0, %%eax

      movdqu %c[xmm]+0x00(%%rcx), %%xmm6
      movdqu %c[xmm]+0x10(%%rcx), %%xmm7
      movdqu %c[xmm]+0x20(%%rcx), %%xmm8
      movdqu %c[xmm]+0x30(%%rcx), %%xmm9
      movdqu %c[xmm]+0x40(%%rcx), %%xmm10
      movdqu %c[xmm]+0x50(%%rcx), %%xmm11
      movdqu %c[xmm]+0x60(%%rcx), %%xmm12
      movdqu %c[xmm]+0x70(%%rcx), %%xmm13
      movdqu %c[xmm]+0x80(%%rcx), %%xmm14
      movdqu %c[xmm]+0x90(%%rcx), %%xmm15
      ldmxcsr %c[mxcsr](%%rcx)
      fldcw %c[fpcw](%%rcx)

      movq %c[rbx](%%rcx), %%rbx
      movq %c[rbp](%%rcx), %%rbp
      movq %c[rdi](%%rcx), %%rdi
      movq %c[rsi](%%rcx), %%rsi
      movq %c[r12](%%rcx), %%r12
      movq %c[r13](%%rcx), %%r13
      movq %c[r14](%%rcx), %%r14
      movq %c[r15](%%rcx), %%r15
      movq %c[rsp](%%rcx), %%rsp
      jmpq *%c[rip](%%rcx)
      )" ::[rbx] "i"(offsetof(__jmp_buf, rbx)),
      [rbp] "i"(offsetof(__jmp_buf, rbp)), [rdi] "i"(offsetof(__jmp_buf, rdi)),
      [rsi] "i"(offsetof(__jmp_buf, rsi)), [r12] "i"(offsetof(__jmp_buf, r12)),
      [r13] "i"(offsetof(__jmp_buf, r13)), [r14] "i"(offsetof(__jmp_buf, r14)),
      [r15] "i"(offsetof(__jmp_buf, r15)), [rsp] "i"(offsetof(__jmp_buf, rsp)),
      [rip] "i"(offsetof(__jmp_buf, rip)), [xmm] "i"(offsetof(__jmp_buf, xmm)),
      [mxcsr] "i"(offsetof(__jmp_buf, mxcsr)),
      [fpcw] "i"(offsetof(__jmp_buf, fpcw)));
}

} // namespace LIBC_NAMESPACE_DECL