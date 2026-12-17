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
 * @file syscall.S
 * @brief Entering ring 3, the syscall entry point, and leaving ring 3 for good.
 *
 * user_enter saves the kernel's callee-saved registers and stack, makes the stack below them the one syscalls and
 * interrupts from ring 3 use, and enters ring 3. When the program ends, user_exit returns from that user_enter call,
 * dropping everything below it. A program started from a syscall (EXEC) thus runs on the kernel stack below its
 * parent's syscall, which stays intact until the child ends.
 *
 * The syscall entry saves the user registers as a syscall_frame (see user.h) on the current kernel stack and calls
 * syscall_dispatch(frame) with interrupts enabled. Everything but RCX and R11, which the instruction itself uses, comes
 * back as the frame holds it.
 */

#define GDT_USER_DATA   0x20
#define GDT_USER_CODE64 0x28

    .text

// uint64_t user_enter(user_context *context, uint64_t rip, uint64_t rsp, const uint64_t arguments[4])
//   RCX = context, RDX = rip, R8 = rsp, R9 = arguments
    .globl user_enter
    .p2align 4
user_enter:
    pushq %rbx
    pushq %rbp
    pushq %rdi
    pushq %rsi
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    mov %rsp, 0(%rcx)               // context->kernel_rsp

    // The stack syscalls and interrupts from ring 3 now use: below what was just saved, 16-byte aligned.
    mov syscall_stack(%rip), %rax
    mov %rax, 8(%rcx)               // context->previous_stack
    mov %rsp, %rax
    and $-16, %rax
    mov %rax, syscall_stack(%rip)
    mov tss_rsp0(%rip), %r10
    mov %rax, (%r10)

    // An interrupt return frame for ring 3, with interrupts enabled.
    cli
    pushq $(GDT_USER_DATA | 3)
    pushq %r8
    pushq $0x202
    pushq $(GDT_USER_CODE64 | 3)
    pushq %rdx

    // The code starts with its four arguments in RCX, RDX, R8 and R9, as a Microsoft x64 function would, and nothing
    // else.
    mov 0(%r9), %rcx
    mov 8(%r9), %rdx
    mov 16(%r9), %r8
    mov 24(%r9), %r9
    xor %eax, %eax
    xor %ebx, %ebx
    xor %esi, %esi
    xor %edi, %edi
    xor %ebp, %ebp
    xor %r10d, %r10d
    xor %r11d, %r11d
    xor %r12d, %r12d
    xor %r13d, %r13d
    xor %r14d, %r14d
    xor %r15d, %r15d
    iretq

// uint64_t user_enter_registers(user_context *context, const user_registers *registers)
//   RCX = context, RDX = registers: RAX, RBX, RCX, RDX, RSI, RDI, RBP, RSP, R8 to R15, RIP, RFLAGS.
// As user_enter, but the program resumes with every register as given, for a debugger.
    .globl user_enter_registers
    .p2align 4
user_enter_registers:
    pushq %rbx
    pushq %rbp
    pushq %rdi
    pushq %rsi
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    mov %rsp, 0(%rcx)               // context->kernel_rsp

    mov syscall_stack(%rip), %rax
    mov %rax, 8(%rcx)               // context->previous_stack
    mov %rsp, %rax
    and $-16, %rax
    mov %rax, syscall_stack(%rip)
    mov tss_rsp0(%rip), %r10
    mov %rax, (%r10)

    cli
    pushq $(GDT_USER_DATA | 3)
    pushq 56(%rdx)                  // RSP
    pushq 136(%rdx)                 // RFLAGS
    pushq $(GDT_USER_CODE64 | 3)
    pushq 128(%rdx)                 // RIP

    mov 0(%rdx), %rax
    mov 8(%rdx), %rbx
    mov 16(%rdx), %rcx
    mov 32(%rdx), %rsi
    mov 40(%rdx), %rdi
    mov 48(%rdx), %rbp
    mov 64(%rdx), %r8
    mov 72(%rdx), %r9
    mov 80(%rdx), %r10
    mov 88(%rdx), %r11
    mov 96(%rdx), %r12
    mov 104(%rdx), %r13
    mov 112(%rdx), %r14
    mov 120(%rdx), %r15
    mov 24(%rdx), %rdx
    iretq

// uint64_t user_enter_dpmi(user_context *context, const user_dpmi_registers *registers)
//   RCX = context, RDX = registers: RAX, RBX, RCX, RDX, RSI, RDI, RBP, RSP, RIP, RFLAGS, then CS, SS, DS, ES, FS, GS.
// As user_enter_registers, for a DPMI client: iretq takes it to compatibility mode with its LDT code and stack
// segments, and its data segments are loaded first. Its selectors were checked, so none of this faults in ring 0.
    .globl user_enter_dpmi
    .p2align 4
user_enter_dpmi:
    pushq %rbx
    pushq %rbp
    pushq %rdi
    pushq %rsi
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    mov %rsp, 0(%rcx)               // context->kernel_rsp

    mov syscall_stack(%rip), %rax
    mov %rax, 8(%rcx)               // context->previous_stack
    mov %rsp, %rax
    and $-16, %rax
    mov %rax, syscall_stack(%rip)
    mov tss_rsp0(%rip), %r10
    mov %rax, (%r10)

    cli
    // DS and ES do not take part in 64-bit addressing, nor does FS or GS here: loading them now changes nothing for
    // the code below.
    mov 96(%rdx), %rax
    mov %ax, %ds
    mov 104(%rdx), %rax
    mov %ax, %es
    mov 112(%rdx), %rax
    mov %ax, %fs
    mov 120(%rdx), %rax
    mov %ax, %gs

    // A 16-bit stack: the frame goes to the espfix stack, whose address gives ESP its high half (see user.c).
    mov 128(%rdx), %rax
    test %rax, %rax
    jz 1f
    mov 64(%rdx), %r10              // RIP
    mov %r10, 0(%rax)
    mov 80(%rdx), %r10              // CS
    mov %r10, 8(%rax)
    mov 72(%rdx), %r10              // RFLAGS
    mov %r10, 16(%rax)
    mov 56(%rdx), %r10              // RSP
    mov %r10, 24(%rax)
    mov 88(%rdx), %r10              // SS
    mov %r10, 32(%rax)
    mov %rax, %rsp
    jmp 2f

1:  pushq 88(%rdx)                  // SS
    pushq 56(%rdx)                  // RSP
    pushq 72(%rdx)                  // RFLAGS
    pushq 80(%rdx)                  // CS
    pushq 64(%rdx)                  // RIP

2:
    // The client sees only the low halves; the high ones are cleared so as not to show the kernel's.
    xor %r8d, %r8d
    xor %r9d, %r9d
    xor %r10d, %r10d
    xor %r11d, %r11d
    xor %r12d, %r12d
    xor %r13d, %r13d
    xor %r14d, %r14d
    xor %r15d, %r15d
    mov 0(%rdx), %eax
    mov 8(%rdx), %ebx
    mov 16(%rdx), %ecx
    mov 32(%rdx), %esi
    mov 40(%rdx), %edi
    mov 48(%rdx), %ebp
    mov 24(%rdx), %edx
    iretq

// _Noreturn void user_leave(user_context *context, uint64_t code)
//   RCX = context, RDX = code. Returns code from the user_enter call that made context.
    .globl user_leave
    .p2align 4
user_leave:
    cli
    mov 8(%rcx), %rax
    mov %rax, syscall_stack(%rip)
    mov tss_rsp0(%rip), %r10
    mov %rax, (%r10)
    mov 0(%rcx), %rsp
    mov %rdx, %rax
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rsi
    popq %rdi
    popq %rbp
    popq %rbx
    sti
    ret

// A syscall instruction in compatibility mode, which AMD processors take at CSTAR: not a DOS64 syscall. SFMASK has
// cleared IF, and RSP is still the program's: change to the kernel stack and end the program, which made it at the
// instruction before RCX.
    .globl syscall_compat_entry
    .p2align 4
syscall_compat_entry:
    mov syscall_stack(%rip), %rsp
    and $-16, %rsp
    sub $32, %rsp
    lea -2(%rcx), %rcx
    mov %ecx, %ecx
    call user_compat_syscall
    ud2

    .globl syscall_entry
    .p2align 4
syscall_entry:
    // SFMASK has cleared IF, so nothing runs between here and the switch to the kernel stack.
    mov %rsp, user_rsp(%rip)
    mov syscall_stack(%rip), %rsp
    pushq user_rsp(%rip)
    pushq %r11                      // RFLAGS
    pushq %rcx                      // RIP
    pushq %rax
    pushq %rbx
    pushq %rdx
    pushq %rsi
    pushq %rdi
    pushq %rbp
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    cld
    sti

    mov %rsp, %rcx
    mov %rsp, %rbx
    and $-16, %rsp
    sub $32, %rsp
    call syscall_dispatch
    mov %rbx, %rsp

    cli
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %r10
    popq %r9
    popq %r8
    popq %rbp
    popq %rdi
    popq %rsi
    popq %rdx
    popq %rbx
    popq %rax
    popq %rcx                       // RIP
    popq %r11                       // RFLAGS

    // sysret to a non-canonical address faults in ring 0; return through iretq instead, to fault in ring 3.
    mov %rcx, user_rsp(%rip)
    shrq $47, user_rsp(%rip)
    jnz 1f

    popq %rsp
    sysretq

1:  popq %r10                       // User RSP; R10 is lost, but the program faults right away.
    pushq $(GDT_USER_DATA | 3)
    pushq %r10
    pushq %r11
    pushq $(GDT_USER_CODE64 | 3)
    pushq %rcx
    iretq

    .bss
    .p2align 3
    .globl syscall_stack
syscall_stack:
    .quad 0
user_rsp:
    .quad 0