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
 * @file user.c
 * @brief Running programs in ring 3, and the syscall entry.
 */

#include "arch/user.h"
#include "arch/cpu.h"
#include "arch/gdt.h"
#include "core/log.h"

#define MSR_EFER   0xC0000080
#define MSR_STAR   0xC0000081
#define MSR_LSTAR  0xC0000082
#define MSR_SFMASK 0xC0000084

#define EFER_SCE 0x01

/// Flags syscall clears: TF, IF, DF, IOPL, NT and AC.
#define SYSCALL_FLAG_MASK 0x47700

extern void           syscall_entry(void);
extern uint64_t       user_enter(user_context *context, uint64_t rip, uint64_t rsp, uint64_t argument);
extern _Noreturn void user_leave(user_context *context, uint64_t code);

static user_context *current;

static inline uint64_t read_cr0(void)
{
    uint64_t value;

    __asm__ volatile("mov %%cr0, %0" : "=r"(value));

    return value;
}

static inline uint64_t read_cr4(void)
{
    uint64_t value;

    __asm__ volatile("mov %%cr4, %0" : "=r"(value));

    return value;
}

void user_init(void)
{
    // syscall enters at the kernel's 64-bit code segment; sysret leaves through the user segments after
    // GDT_USER_CODE32 (see gdt.h).
    wrmsr(MSR_EFER, rdmsr(MSR_EFER) | EFER_SCE);
    wrmsr(MSR_STAR, (uint64_t)(GDT_USER_CODE32 | 3) << 48 | (uint64_t)GDT_KERNEL_CODE << 32);
    wrmsr(MSR_LSTAR, (uint64_t)syscall_entry);
    wrmsr(MSR_SFMASK, SYSCALL_FLAG_MASK);

    // SSE for programs: no FPU emulation, FXSAVE and SIMD exceptions enabled.
    uint64_t cr0 = (read_cr0() & ~(1ULL << 2)) | (1ULL << 1);
    uint64_t cr4 = read_cr4() | (1ULL << 9) | (1ULL << 10);

    __asm__ volatile("mov %0, %%cr0\nmov %1, %%cr4\nfninit" : : "r"(cr0), "r"(cr4) : "memory");

    klog("cpu", "syscall entry ready");
}

uint64_t user_run(user_context *context, uint64_t rip, uint64_t rsp, uint64_t argument)
{
    context->previous = current;
    context->ending   = USER_EXITED;
    current           = context;

    uint64_t code = user_enter(context, rip, rsp, argument);

    current = context->previous;

    return code;
}

_Noreturn void user_exit(uint64_t code) { user_leave(current, code); }

user_context *user_current(void) { return current; }

void user_fault(interrupt_frame *frame)
{
    user_context *context = current;

    context->ending        = USER_FAULTED;
    context->fault_vector  = frame->vector;
    context->fault_rip     = frame->rip;
    context->fault_address = frame->vector == VECTOR_PAGE_FAULT ? read_cr2() : 0;

    klog("user", "program ended by %s at %llx (error %llx, address %llx)", exception_name(frame->vector),
         (unsigned long long)frame->rip, (unsigned long long)frame->error_code,
         (unsigned long long)context->fault_address);

    user_leave(context, 0);
}