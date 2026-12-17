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
 * @file dpmi.c
 * @brief Running DPMI clients natively for the VDM: their LDT, and running them until they stop (D099).
 *
 * The VDM's DPMI host keeps a client's state and carries out its services; the kernel gives it an LDT of up to 8192
 * descriptors, checked so that the client stays in ring 3, and runs the client in compatibility mode from the
 * registers the host gives, nested below the host's syscall as a debugged program runs below DEBUG's. Every exception
 * the client raises stops it with its registers kept, as does the end of its time slice, seen when an interrupt
 * returns to it. Its vector registers are kept between runs.
 */

#include <base/string.h>
#include <dpmi/descriptor.h>

#include "arch/cpu.h"
#include "arch/fpu.h"
#include "arch/gdt.h"
#include "arch/user.h"
#include "core/kernel.h"
#include "core/syscall.h"
#include "dev/timer.h"
#include "mm/kheap.h"
#include "proc/process.h"
#include "proc/syscalls.h"

#define MSR_GS_BASE 0xC0000101

/** The client being run, while it runs. */
typedef struct
{
    dos64_dpmi_context context;
    uint64_t           deadline;  ///< Tick at which its time is over, 0 for never.
} dpmi_run;

static uint64_t *ldt;         ///< DPMI_LDT_ENTRIES descriptors, or NULL.
static uint64_t  ldt_owner;   ///< The process that has it.
static void     *client_fpu;  ///< The client's vector registers between runs, NULL until it first stops.

static int64_t sys_set_descriptor(syscall_frame *frame)
{
    process *p          = process_current();
    uint64_t index      = SYSCALL_ARG0(frame);
    uint64_t descriptor = SYSCALL_ARG1(frame);

    if(!p || index >= DPMI_LDT_ENTRIES) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if(!dpmi_descriptor_allowed(descriptor)) return SYSCALL_ERROR(DOS64_E_INVALID_DATA);

    if(ldt && ldt_owner != p->id) return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

    if(!ldt)
    {
        ldt = kzalloc(DPMI_LDT_ENTRIES * sizeof(uint64_t));

        if(!ldt) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

        ldt_owner = p->id;
        gdt_set_ldt(ldt, DPMI_LDT_ENTRIES * sizeof(uint64_t));
    }

    ldt[index] = descriptor;
    return 0;
}

static int64_t sys_get_descriptor(syscall_frame *frame)
{
    process  *p     = process_current();
    uint64_t  index = SYSCALL_ARG0(frame);
    uint64_t *out   = (uint64_t *)SYSCALL_ARG1(frame);

    if(!p || index >= DPMI_LDT_ENTRIES) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if(ldt && ldt_owner != p->id) return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

    uint64_t descriptor = ldt ? ldt[index] : 0;

    return user_write(out, &descriptor, sizeof(descriptor));
}

/** True when @p selector may be loaded as a segment of @p kind: one of the LDT's, RPL 3, or null for data. */
static bool selector_ok(uint16_t selector, dpmi_segment_kind kind, uint64_t *descriptor)
{
    *descriptor = 0;

    if(kind == DPMI_SEGMENT_DATA && ((selector & ~3) == 0 || (selector & ~3) == GDT_BIOS_DATA)) return true;

    // TI set and RPL 3.
    if((selector & 7) != 7 || !ldt) return false;

    *descriptor = ldt[selector >> 3];
    return dpmi_descriptor_loadable(*descriptor, kind);
}

static void trap(user_context *context, interrupt_frame *frame, bool slice)
{
    dpmi_run           *run = context->dpmi;
    dos64_dpmi_context *c   = &run->context;
    uint16_t            ds, es, fs, gs;

    // The kernel leaves the data segment registers alone: they still hold the client's.
    __asm__ volatile("mov %%ds, %0\n"
                     "mov %%es, %1\n"
                     "mov %%fs, %2\n"
                     "mov %%gs, %3\n"
                     : "=r"(ds), "=r"(es), "=r"(fs), "=r"(gs));

    c->eax    = (uint32_t)frame->rax;
    c->ebx    = (uint32_t)frame->rbx;
    c->ecx    = (uint32_t)frame->rcx;
    c->edx    = (uint32_t)frame->rdx;
    c->esi    = (uint32_t)frame->rsi;
    c->edi    = (uint32_t)frame->rdi;
    c->ebp    = (uint32_t)frame->rbp;
    c->esp    = (uint32_t)frame->rsp;
    c->eip    = (uint32_t)frame->rip;
    c->eflags = (uint32_t)frame->rflags;
    c->cs     = (uint16_t)frame->cs;
    c->ss     = (uint16_t)frame->ss;
    c->ds     = ds;
    c->es     = es;
    c->fs     = fs;
    c->gs     = gs;

    c->vector        = slice ? DOS64_DPMI_SLICE : (uint32_t)frame->vector;
    c->error_code    = slice ? 0 : (uint32_t)frame->error_code;
    c->fault_address = !slice && frame->vector == VECTOR_PAGE_FAULT ? (uint32_t)read_cr2() : 0;

    if(!client_fpu) client_fpu = fpu_alloc_state();
    if(client_fpu) fpu_save(client_fpu);
}

static bool stack16(uint16_t ss) { return ldt && (ss & 7) == 7 && !dpmi_descriptor_32bit(ldt[ss >> 3]); }

static bool slice_over(user_context *context)
{
    dpmi_run *run = context->dpmi;

    return run->deadline && timer_ticks() >= run->deadline;
}

static int64_t sys_run(syscall_frame *frame)
{
    process            *p    = process_current();
    dos64_dpmi_context *user = (dos64_dpmi_context *)SYSCALL_ARG0(frame);
    dpmi_run            run  = {0};

    if(!p || !ldt || ldt_owner != p->id) return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

    int64_t status = user_read(&run.context, user, sizeof(run.context));

    if(status < 0) return status;

    dos64_dpmi_context *c = &run.context;
    uint64_t            code, stack, data;

    if(!selector_ok(c->cs, DPMI_SEGMENT_CODE, &code) || c->eip > dpmi_descriptor_limit(code) ||
       !selector_ok(c->ss, DPMI_SEGMENT_STACK, &stack) || !selector_ok(c->ds, DPMI_SEGMENT_DATA, &data) ||
       !selector_ok(c->es, DPMI_SEGMENT_DATA, &data) || !selector_ok(c->fs, DPMI_SEGMENT_DATA, &data) ||
       !selector_ok(c->gs, DPMI_SEGMENT_DATA, &data))
        return SYSCALL_ERROR(DOS64_E_INVALID_DATA);

    run.deadline = c->slice ? timer_ticks() + c->slice : 0;

    user_dpmi_registers registers = {.rax    = c->eax,
                                     .rbx    = c->ebx,
                                     .rcx    = c->ecx,
                                     .rdx    = c->edx,
                                     .rsi    = c->esi,
                                     .rdi    = c->edi,
                                     .rbp    = c->ebp,
                                     .rsp    = c->esp,
                                     .rip    = c->eip,
                                     .rflags = c->eflags,
                                     .cs     = c->cs,
                                     .ss     = c->ss,
                                     .ds     = c->ds,
                                     .es     = c->es,
                                     .fs     = c->fs,
                                     .gs     = c->gs};
    user_context        context   = {.dpmi = &run};

    user_run_dpmi(&context, &registers, client_fpu);

    // The client's GS took the thread block's place in GS's base.
    wrmsr(MSR_GS_BASE, p->thread_block);

    if(context.ending == USER_NOT_STARTED) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    return user_write(user, &run.context, sizeof(run.context));
}

void dpmi_process_ended(uint64_t process_id)
{
    if(!ldt || ldt_owner != process_id) return;

    gdt_set_ldt(NULL, 0);
    kfree(ldt);
    ldt       = NULL;
    ldt_owner = 0;

    if(client_fpu) fpu_free_state(client_fpu);

    client_fpu = NULL;
}

void dpmi_syscalls_init(void)
{
    user_dpmi_trap       = trap;
    user_dpmi_slice_over = slice_over;
    user_dpmi_stack16    = stack16;
    syscall_register(DOS64_SYS_DPMI_SET_DESCRIPTOR, sys_set_descriptor);
    syscall_register(DOS64_SYS_DPMI_GET_DESCRIPTOR, sys_get_descriptor);
    syscall_register(DOS64_SYS_DPMI_RUN, sys_run);
}