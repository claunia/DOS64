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
 * @file user.h
 * @brief Running programs in ring 3, and the syscall entry.
 */

#ifndef DOS64_KERNEL_ARCH_USER_H
#define DOS64_KERNEL_ARCH_USER_H

#include <stdbool.h>
#include <stdint.h>

#include "arch/idt.h"
#include "arch/watch.h"

/** How a program run with user_run() ended. */
typedef enum
{
    USER_EXITED,       ///< It asked to end, with an exit code.
    USER_FAULTED,      ///< It raised an exception.
    USER_NOT_STARTED,  ///< There was no memory to save the state of the program that started it.
    USER_RETURNED,     ///< A callback returned.
    USER_BREAK,        ///< Ended by Ctrl-C or Ctrl-Break.
    USER_CRITICAL,     ///< Ended by Abort at a critical error.
    USER_DEBUG_STOP,   ///< A debugged program stopped: it has not ended, and runs again with user_resume().
    USER_DPMI_STOP,    ///< A DPMI client stopped, for an exception or the end of its time: it runs again from there.
} user_ending;

/** The registers a DPMI client runs from, in compatibility mode with LDT segments (D099). */
typedef struct
{
    uint64_t rax, rbx, rcx, rdx, rsi, rdi, rbp, rsp, rip, rflags;
    uint64_t cs, ss, ds, es, fs, gs;
    uint64_t espfix;  ///< Set by user_run_dpmi(): where the IRET frame goes for a 16-bit stack, or 0.
} user_dpmi_registers;

/** All of a program's registers, in the order user_resume() takes them. */
typedef struct
{
    uint64_t rax, rbx, rcx, rdx, rsi, rdi, rbp, rsp;
    uint64_t r8, r9, r10, r11, r12, r13, r14, r15;
    uint64_t rip, rflags;
} user_registers;

/** One program in ring 3. The first two fields are used by syscall.S. */
typedef struct user_context
{
    uint64_t             kernel_rsp;      ///< Where user_leave() returns to.
    uint64_t             previous_stack;  ///< The syscall stack of the program that ran before this one.
    struct user_context *previous;
    user_ending          ending;
    uint64_t             fault_vector;
    uint64_t             fault_address;  ///< CR2, for page faults.
    uint64_t             fault_rip;
    uint64_t             fault_error;  ///< The exception's error code.
    void                *debug;        ///< The debug session of a debugged program, which stops rather than ending.
    void                *dpmi;         ///< The session of a DPMI client, which stops rather than ending.
    const watch_set     *watch;  ///< A debugged program's watchpoints, loaded while it runs and nothing else; or NULL.
    uint64_t             debug_status;   ///< DR6's conditions, WATCH_DR6_*, at its last debug exception in ring 3.
    uint64_t             debug_pending;  ///< The watchpoints the kernel set off while working for it, to report.
    bool                 debug_break;    ///< It stops because Ctrl+Break was pressed, for user_debug_trap.
} user_context;

/** The user registers on entry to a syscall, in the order syscall.S pushes them. */
typedef struct
{
    uint64_t r15, r14, r13, r12, r10, r9, r8, rbp, rdi, rsi, rdx, rbx, rax;
    uint64_t rip, rflags, rsp;
} syscall_frame;

/** Enables the syscall instruction. */
void user_init(void);

/**
 * Runs code in ring 3 from @p rip on the stack @p rsp, with @p argument in RCX, until it ends. Interrupts must be
 * enabled. Programs nest: one started from a syscall runs below its parent, which resumes when it ends with its vector
 * registers as they were; each program starts with them in their initial state.
 * @return The exit code; @p context tells how the program ended.
 */
uint64_t user_run(user_context *context, uint64_t rip, uint64_t rsp, uint64_t argument);

/**
 * Calls code in ring 3 as a Microsoft x64 function, with four arguments, on a stack @p rsp the caller has prepared
 * with a return address, until it ends; user_run() is this with one argument.
 */
uint64_t user_call(user_context *context, uint64_t rip, uint64_t rsp, const uint64_t arguments[4]);

/**
 * Runs a debugged program again from @p registers, with its vector registers from @p fpu (fpu_save()'s form, NULL
 * for their initial state), until it stops or ends, as user_call() does. The flags it may not set are kept.
 */
uint64_t user_resume(user_context *context, const user_registers *registers, const void *fpu);

/**
 * Called for exceptions in a debugged program, before it stops: the debugger keeps its registers. Set by the
 * debugging syscalls.
 */
extern void (*user_debug_trap)(user_context *context, interrupt_frame *frame);

/**
 * Asked as an interrupt or a system call returns to a debugged program: true when Ctrl+Break was pressed, and it is to
 * stop there, user_debug_trap() seeing debug_break set. Set by the debugging syscalls.
 */
extern bool (*user_debug_break)(user_context *context);

/**
 * Runs a DPMI client from @p registers, segments included, with its vector registers from @p fpu (NULL for their
 * initial state), until it stops: for an exception, or when its time is over (user_dpmi_slice_over). The caller has
 * checked its selectors. The syscall instruction is off while it runs. Returns with the segment registers null.
 */
uint64_t user_run_dpmi(user_context *context, const user_dpmi_registers *registers, const void *fpu);

/**
 * Called before a DPMI client stops, with its registers in @p frame and whether its time ran out (@p slice) or it
 * raised the exception in the frame. Set by the DPMI syscalls.
 */
extern void (*user_dpmi_trap)(user_context *context, interrupt_frame *frame, bool slice);

/** True when the running DPMI client's time is over. Set by the DPMI syscalls. */
extern bool (*user_dpmi_slice_over)(user_context *context);

/** True when selector @p ss is a 16-bit stack segment of the DPMI client's. Set by the DPMI syscalls. */
extern bool (*user_dpmi_stack16)(uint16_t ss);

/**
 * For a return to the running DPMI client with stack segment @p ss and stack pointer @p rsp: when the stack is 16-bit,
 * the address the IRET frame must be copied to before IRET, else 0. IRET to a 16-bit stack loads only SP, ESP's high
 * half coming from RSP's at the IRET: the frame goes to a page mapped where RSP's bits 31 to 16 are the client's.
 */
uint64_t user_espfix_for(uint64_t ss, uint64_t rsp);

/**
 * Called when an interrupt returns to ring 3: stops a DPMI client whose time is over. Returns false while a client
 * runs, when nothing else, such as a TSR hook, may run on top of it.
 */
bool user_interrupt_return(interrupt_frame *frame);

/** Ends the running program from a syscall, returning @p code from its user_run(). */
_Noreturn void user_exit(uint64_t code);

/** Ends the running program or callback in a given way. */
_Noreturn void user_end(user_ending ending, uint64_t code);

/** The program running in ring 3, or NULL. */
user_context *user_current(void);

/**
 * Called as a system call returns to its program: a debugged program whose watchpoint the kernel set off while working
 * for it, or for which Ctrl+Break was pressed, stops there, after the syscall instruction. Watchpoints are loaded only
 * while their program runs, not the programs it starts, and stay set while the kernel works for it.
 */
void user_syscall_return(syscall_frame *frame);

/** Called for exceptions raised in ring 3: ends the program instead of stopping the system. */
void user_fault(interrupt_frame *frame);

/** Handles a syscall; implemented by the syscall table. */
void syscall_dispatch(syscall_frame *frame);

#endif  // DOS64_KERNEL_ARCH_USER_H