// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file isr.S
 * @brief Interrupt and exception entry stubs.
 *
 * One stub per vector pushes a zero error code when the CPU does not push one, then the vector number, and jumps to
 * interrupt_common. That saves every general purpose register, forming an interrupt_frame (see idt.h), and calls
 * interrupt_dispatch(frame) with the Microsoft x64 ABI: the argument in RCX, a 16-byte aligned stack and 32 bytes of
 * shadow space.
 */

    .text
    .altmacro

// Exceptions for which the CPU pushes an error code.
.macro stub vector
    .p2align 4
isr_\vector:
    .if (\vector == 8) || ((\vector >= 10) && (\vector <= 14)) || (\vector == 17) || (\vector == 21)
    .elseif (\vector == 29) || (\vector == 30)
    .else
    pushq $0
    .endif
    pushq $\vector
    jmp interrupt_common
.endm

.set vector, 0
.rept 256
    stub %vector
    .set vector, vector + 1
.endr

interrupt_common:
    cld
    pushq %rax
    pushq %rbx
    pushq %rcx
    pushq %rdx
    pushq %rsi
    pushq %rdi
    pushq %rbp
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15

    mov %rsp, %rcx
    mov %rsp, %rbx
    and $-16, %rsp
    sub $32, %rsp
    call interrupt_dispatch
    mov %rbx, %rsp

    // A frame address in RAX: back to a DPMI client with a 16-bit stack, through the espfix stack (see user.c).
    test %rax, %rax
    jnz 2f

    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rbp
    popq %rdi
    popq %rsi
    popq %rdx
    popq %rcx
    popq %rbx
    popq %rax
    add $16, %rsp // Vector and error code
    iretq

    // The IRET frame goes to the espfix stack, whose address gives ESP's high half to a 16-bit stack, and the
    // registers come back from here before RSP moves there.
2:  mov 136(%rsp), %rcx             // RIP
    mov %rcx, 0(%rax)
    mov 144(%rsp), %rcx             // CS
    mov %rcx, 8(%rax)
    mov 152(%rsp), %rcx             // RFLAGS
    mov %rcx, 16(%rax)
    mov 160(%rsp), %rcx             // RSP
    mov %rcx, 24(%rax)
    mov 168(%rsp), %rcx             // SS
    mov %rcx, 32(%rax)
    mov %rax, espfix_rsp(%rip)
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rbp
    popq %rdi
    popq %rsi
    popq %rdx
    popq %rcx
    popq %rbx
    popq %rax
    mov espfix_rsp(%rip), %rsp
    iretq

    .bss
    .p2align 3
espfix_rsp:
    .quad 0
    .text

    .section .rdata, "dr"
    .p2align 3
    .globl isr_stub_table
isr_stub_table:
.macro stub_address vector
    .quad isr_\vector
.endm

.set vector, 0
.rept 256
    stub_address %vector
    .set vector, vector + 1
.endr