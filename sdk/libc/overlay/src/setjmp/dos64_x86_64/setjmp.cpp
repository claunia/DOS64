// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file setjmp.cpp
 * @brief setjmp() for the Microsoft x64 ABI of DOS64 programs.
 *
 * The buffer comes in RCX. Besides the registers System V keeps, this ABI keeps
 * RSI, RDI and XMM6 to XMM15; the SSE and x87 control words are kept too, as
 * setjmp must.
 */

#include "hdr/offsetof_macros.h"
#include "src/__support/common.h"
#include "src/__support/macros/config.h"
#include "src/setjmp/setjmp_impl.h"

namespace LIBC_NAMESPACE_DECL {

[[gnu::naked]]
LLVM_LIBC_FUNCTION(int, setjmp, (jmp_buf buf)) {
  asm(R"(
      mov %%rbx, %c[rbx](%%rcx)
      mov %%rbp, %c[rbp](%%rcx)
      mov %%rdi, %c[rdi](%%rcx)
      mov %%rsi, %c[rsi](%%rcx)
      mov %%r12, %c[r12](%%rcx)
      mov %%r13, %c[r13](%%rcx)
      mov %%r14, %c[r14](%%rcx)
      mov %%r15, %c[r15](%%rcx)

      lea 8(%%rsp), %%rax
      mov %%rax, %c[rsp](%%rcx)
      mov (%%rsp), %%rax
      mov %%rax, %c[rip](%%rcx)

      movdqu %%xmm6, %c[xmm]+0x00(%%rcx)
      movdqu %%xmm7, %c[xmm]+0x10(%%rcx)
      movdqu %%xmm8, %c[xmm]+0x20(%%rcx)
      movdqu %%xmm9, %c[xmm]+0x30(%%rcx)
      movdqu %%xmm10, %c[xmm]+0x40(%%rcx)
      movdqu %%xmm11, %c[xmm]+0x50(%%rcx)
      movdqu %%xmm12, %c[xmm]+0x60(%%rcx)
      movdqu %%xmm13, %c[xmm]+0x70(%%rcx)
      movdqu %%xmm14, %c[xmm]+0x80(%%rcx)
      movdqu %%xmm15, %c[xmm]+0x90(%%rcx)
      stmxcsr %c[mxcsr](%%rcx)
      fnstcw %c[fpcw](%%rcx)

      xorl %%eax, %%eax
      retq)" ::[rbx] "i"(offsetof(__jmp_buf, rbx)),
      [rbp] "i"(offsetof(__jmp_buf, rbp)), [rdi] "i"(offsetof(__jmp_buf, rdi)),
      [rsi] "i"(offsetof(__jmp_buf, rsi)), [r12] "i"(offsetof(__jmp_buf, r12)),
      [r13] "i"(offsetof(__jmp_buf, r13)), [r14] "i"(offsetof(__jmp_buf, r14)),
      [r15] "i"(offsetof(__jmp_buf, r15)), [rsp] "i"(offsetof(__jmp_buf, rsp)),
      [rip] "i"(offsetof(__jmp_buf, rip)), [xmm] "i"(offsetof(__jmp_buf, xmm)),
      [mxcsr] "i"(offsetof(__jmp_buf, mxcsr)),
      [fpcw] "i"(offsetof(__jmp_buf, fpcw))
      : "rax");
}

} // namespace LIBC_NAMESPACE_DECL