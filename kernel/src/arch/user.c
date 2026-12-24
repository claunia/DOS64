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
#include "arch/fpu.h"
#include "arch/gdt.h"
#include "core/log.h"
#include "core/panic.h"
#include "mm/pmm.h"
#include "mm/vmm.h"

#define MSR_EFER   0xC0000080
#define MSR_STAR   0xC0000081
#define MSR_LSTAR  0xC0000082
#define MSR_CSTAR  0xC0000083
#define MSR_SFMASK 0xC0000084

#define EFER_SCE 0x01

/// CR4's User-Mode Instruction Prevention: SGDT, SIDT, SLDT, STR and SMSW raise #GP outside ring 0 (D366).
#define CR4_UMIP (1ULL << 11)

/// Flags syscall clears: TF, IF, DF, IOPL, NT and AC.
#define SYSCALL_FLAG_MASK 0x47700

extern void           syscall_entry(void);
extern void           syscall_compat_entry(void);
extern uint64_t       user_enter(user_context *context, uint64_t rip, uint64_t rsp, const uint64_t arguments[4]);
extern uint64_t       user_enter_registers(user_context *context, const user_registers *registers);
extern uint64_t       user_enter_dpmi(user_context *context, const user_dpmi_registers *registers);
extern _Noreturn void user_leave(user_context *context, uint64_t code);

static user_context *current;

/** DR7 as last loaded: the processor's debug registers are written only when a program with watchpoints comes or goes.
 */
static uint64_t loaded_dr7;

/** Loads the debug registers for @p context, which is about to run or runs again: its watchpoints, or none. */
static void load_watch(const user_context *context)
{
    uint64_t dr7 = context && context->watch ? context->watch->dr7 : 0;

    if(dr7)
    {
        write_dr7(0);
        write_dr0_3(context->watch->address);
        write_dr7(dr7);
    }
    else if(loaded_dr7)
        write_dr7(0);

    loaded_dr7 = dr7;
}

/**
 * Debug exceptions. From ring 3: a watchpoint, a step or ICEBP of the running program, which stops if it is debugged
 * and ends otherwise. From ring 0: the program's watchpoint set off by the kernel working for it (a buffer it reads
 * into), kept to report when it returns to the program; or a step MOV SS held back into the syscall entry, whose TF
 * the syscall cleared. DR6 is sticky: it is cleared each time.
 */
static void debug_exception(interrupt_frame *frame)
{
    uint64_t dr6  = read_dr6();
    unsigned hits = watch_hits(dr6, loaded_dr7);

    write_dr6(WATCH_DR6_IDLE);

    if(frame->cs & 3)
    {
        if(!current) panic_exception(frame);

        current->debug_status = hits | (dr6 & WATCH_DR6_STEP);
        user_fault(frame);
    }

    if(hits && current)
    {
        current->debug_pending |= hits;
        return;
    }

    if(dr6 & WATCH_DR6_STEP) return;

    panic_exception(frame);
}

void user_init(void)
{
    // syscall enters at the kernel's 64-bit code segment; sysret leaves through the user segments after
    // GDT_USER_CODE32 (see gdt.h).
    wrmsr(MSR_EFER, rdmsr(MSR_EFER) | EFER_SCE);
    wrmsr(MSR_STAR, (uint64_t)(GDT_USER_CODE32 | 3) << 48 | (uint64_t)GDT_KERNEL_CODE << 32);
    wrmsr(MSR_LSTAR, (uint64_t)syscall_entry);
    // AMD processors take syscall in compatibility mode too, at CSTAR; it is not a DOS64 syscall there.
    wrmsr(MSR_CSTAR, (uint64_t)syscall_compat_entry);
    wrmsr(MSR_SFMASK, SYSCALL_FLAG_MASK);

    klog("cpu", "syscall entry ready");

    idt_set_handler(VECTOR_DEBUG, debug_exception);
    write_dr7(0);
    write_dr6(WATCH_DR6_IDLE);

    // Programs do not see where the kernel's tables are: a DPMI client that read the GDT through SGDT's base found
    // a page fault there. The VDM's DPMI host carries those instructions out for its clients itself (D366).
    uint32_t max, a, b, c, d;

    cpuid(0, 0, &max, &b, &c, &d);

    if(max >= 7)
    {
        cpuid(7, 0, &a, &b, &c, &d);

        if((c >> 2) & 1)
        {
            uint64_t cr4;

            __asm__ volatile("mov %%cr4, %0" : "=r"(cr4));
            __asm__ volatile("mov %0, %%cr4" : : "r"(cr4 | CR4_UMIP) : "memory");
            klog("cpu", "user-mode instruction prevention on");
        }
    }
}

uint64_t user_run(user_context *context, uint64_t rip, uint64_t rsp, uint64_t argument)
{
    const uint64_t arguments[4] = {argument, 0, 0, 0};

    return user_call(context, rip, rsp, arguments);
}

uint64_t user_call(user_context *context, uint64_t rip, uint64_t rsp, const uint64_t arguments[4])
{
    // The vector registers of the program that starts this one come back when it ends; this one starts clean.
    void *saved = NULL;

    if(current && !(saved = fpu_alloc_state()))
    {
        context->ending = USER_NOT_STARTED;
        return 0;
    }

    if(saved) fpu_save(saved);

    fpu_reset();

    context->previous = current;
    context->ending   = USER_EXITED;
    current           = context;
    load_watch(context);

    uint64_t code = user_enter(context, rip, rsp, arguments);

    current = context->previous;
    load_watch(current);

    if(saved)
    {
        fpu_restore(saved);
        fpu_free_state(saved);
    }

    return code;
}

/// The flags a program may set: CF, PF, AF, ZF, SF, TF, DF, OF and RF. IF is always set, IOPL always 0.
#define USER_FLAGS 0x10DD5
#define FLAG_IF    0x200

void (*user_debug_trap)(user_context *context, interrupt_frame *frame);
bool (*user_debug_break)(user_context *context);

uint64_t user_resume(user_context *context, const user_registers *registers, const void *fpu)
{
    void *saved = NULL;

    if(current && !(saved = fpu_alloc_state()))
    {
        context->ending = USER_NOT_STARTED;
        return 0;
    }

    if(saved) fpu_save(saved);

    if(fpu)
        fpu_restore(fpu);
    else
        fpu_reset();

    user_registers entry = *registers;

    entry.rflags = (registers->rflags & USER_FLAGS) | FLAG_IF | 0x2;

    context->previous      = current;
    context->ending        = USER_EXITED;
    context->debug_status  = 0;
    context->debug_pending = 0;
    context->debug_break   = false;
    current                = context;
    load_watch(context);

    uint64_t code = user_enter_registers(context, &entry);

    current = context->previous;
    load_watch(current);

    if(saved)
    {
        fpu_restore(saved);
        fpu_free_state(saved);
    }

    return code;
}

void (*user_dpmi_trap)(user_context *context, interrupt_frame *frame, bool slice);
bool (*user_dpmi_slice_over)(user_context *context);
bool (*user_dpmi_stack16)(uint16_t ss);

#define ESPFIX_BASE  0xFFFFFE0000000000ULL  ///< 4 GiB aligned: an address's bits 31 to 16 are those added to it.
#define ESPFIX_FRAME 0xF00                  ///< Where the frame goes in its page.

static uint64_t espfix_page;
static uint64_t espfix_mapped[65536 / 64];  ///< The high halves of ESP whose page is mapped.

uint64_t user_espfix_for(uint64_t ss, uint64_t rsp)
{
    if(!current || !current->dpmi || !user_dpmi_stack16 || !user_dpmi_stack16((uint16_t)ss)) return 0;

    const uint64_t high = (rsp >> 16) & 0xFFFF;
    const uint64_t page = ESPFIX_BASE + (high << 16);

    if(!espfix_page && !(espfix_page = pmm_alloc(1))) return 0;

    // One physical page, mapped once for each high half needed.
    if(!(espfix_mapped[high / 64] & 1ULL << (high % 64)))
    {
        if(!vmm_map(page, espfix_page, 1, VMM_WRITE)) return 0;

        espfix_mapped[high / 64] |= 1ULL << (high % 64);
    }

    return page + ESPFIX_FRAME;
}

uint64_t user_run_dpmi(user_context *context, const user_dpmi_registers *registers, const void *fpu)
{
    void *saved = NULL;

    if(current && !(saved = fpu_alloc_state()))
    {
        context->ending = USER_NOT_STARTED;
        return 0;
    }

    if(saved) fpu_save(saved);

    if(fpu)
        fpu_restore(fpu);
    else
        fpu_reset();

    user_dpmi_registers entry = *registers;

    entry.rflags = (registers->rflags & USER_FLAGS) | FLAG_IF | 0x2;

    // A syscall in compatibility mode would be taken at CSTAR on AMD processors: off, it raises #UD in the client.
    uint64_t efer = rdmsr(MSR_EFER);

    wrmsr(MSR_EFER, efer & ~(uint64_t)EFER_SCE);

    context->previous = current;
    context->ending   = USER_EXITED;
    current           = context;
    entry.espfix      = user_espfix_for(entry.ss, entry.rsp);
    load_watch(context);

    uint64_t code = user_enter_dpmi(context, &entry);

    current = context->previous;
    load_watch(current);

    // The client's segments must not stay loaded: null them. GS's base, the program's thread block, is the caller's
    // to put back.
    __asm__ volatile("mov %w0, %%ds\n"
                     "mov %w0, %%es\n"
                     "mov %w0, %%fs\n"
                     "mov %w0, %%gs\n"
                     :
                     : "r"(0));
    wrmsr(MSR_EFER, efer);

    if(saved)
    {
        fpu_restore(saved);
        fpu_free_state(saved);
    }

    return code;
}

/**
 * Stops a debugged program at @p frame, which returns to it: for Ctrl+Break, or for the watchpoints the kernel set off
 * while working for it, which wait for the next stop when both come together.
 */
static void report_pending(interrupt_frame *frame)
{
    if(!current || !current->debug || !user_debug_trap) return;

    bool broken = user_debug_break && user_debug_break(current);

    if(!broken && !current->debug_pending) return;

    interrupt_frame stop = *frame;

    stop.vector          = VECTOR_DEBUG;
    stop.error_code      = 0;
    current->debug_break = broken;

    if(!broken)
    {
        current->debug_status  = current->debug_pending | WATCH_SYSTEM;
        current->debug_pending = 0;
    }

    user_debug_trap(current, &stop);
    current->ending = USER_DEBUG_STOP;
    user_leave(current, 0);
}

void user_syscall_return(syscall_frame *frame)
{
    if(!current || !current->debug) return;

    // As the syscall instruction leaves them: RCX the return address, R11 the flags.
    interrupt_frame stop = {
        .r15    = frame->r15,
        .r14    = frame->r14,
        .r13    = frame->r13,
        .r12    = frame->r12,
        .r11    = frame->rflags,
        .r10    = frame->r10,
        .r9     = frame->r9,
        .r8     = frame->r8,
        .rbp    = frame->rbp,
        .rdi    = frame->rdi,
        .rsi    = frame->rsi,
        .rdx    = frame->rdx,
        .rcx    = frame->rip,
        .rbx    = frame->rbx,
        .rax    = frame->rax,
        .rip    = frame->rip,
        .rflags = frame->rflags,
        .rsp    = frame->rsp,
    };

    report_pending(&stop);
}

bool user_interrupt_return(interrupt_frame *frame)
{
    report_pending(frame);

    if(!current || !current->dpmi) return true;

    if(user_dpmi_slice_over && user_dpmi_trap && user_dpmi_slice_over(current))
    {
        user_dpmi_trap(current, frame, true);
        current->ending = USER_DPMI_STOP;
        user_leave(current, 0);
    }

    return false;
}

_Noreturn void user_exit(uint64_t code) { user_leave(current, code); }

_Noreturn void user_end(user_ending ending, uint64_t code)
{
    current->ending = ending;
    user_leave(current, code);
}

user_context *user_current(void) { return current; }

/** Called by syscall_compat_entry, on the kernel stack: a syscall in compatibility mode ends the program at @p rip. */
_Noreturn void user_compat_syscall(uint64_t rip)
{
    user_context *context = current;

    context->ending        = USER_FAULTED;
    context->fault_vector  = VECTOR_INVALID_OPCODE;
    context->fault_rip     = rip;
    context->fault_address = 0;
    context->fault_error   = 0;

    klog("user", "program ended by a syscall in compatibility mode at %llx", (unsigned long long)rip);
    user_leave(context, 0);
}

void user_fault(interrupt_frame *frame)
{
    user_context *context = current;

    // A debugged program stops, to run again when the debugger says.
    if(context->debug && user_debug_trap)
    {
        user_debug_trap(context, frame);
        context->ending = USER_DEBUG_STOP;
        user_leave(context, 0);
    }

    // So does a DPMI client, for its host to handle what it raised.
    if(context->dpmi && user_dpmi_trap)
    {
        user_dpmi_trap(context, frame, false);
        context->ending = USER_DPMI_STOP;
        user_leave(context, 0);
    }

    context->ending        = USER_FAULTED;
    context->fault_vector  = frame->vector;
    context->fault_rip     = frame->rip;
    context->fault_address = frame->vector == VECTOR_PAGE_FAULT ? read_cr2() : 0;
    context->fault_error   = frame->error_code;

    klog("user", "program ended by %s at %llx (error %llx, address %llx)", exception_name(frame->vector),
         (unsigned long long)frame->rip, (unsigned long long)frame->error_code,
         (unsigned long long)context->fault_address);

    user_leave(context, 0);
}