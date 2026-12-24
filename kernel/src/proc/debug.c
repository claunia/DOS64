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
 * @file debug.c
 * @brief Debugging a program for DEBUG: loading it stopped, running and stepping it, its memory and the I/O ports.
 *
 * A program is loaded as EXEC loads it, but stopped at its entry. Each DEBUG_RUN runs it from the registers the
 * debugger gives, nested below the debugger's syscall as a child runs below EXEC, until an exception stops it: the
 * trap hook keeps its registers and vector registers, and it leaves as a program does, without ending, to run again
 * from there. INT 3 and single steps (TF) are exceptions like the others. When it ends, it is finished as EXEC
 * finishes a program. Memory is shared by every program, so the debugger reads and writes it through the direct map,
 * read-only code included, after checking that ring 3 may read it.
 *
 * Its watchpoints are the processor's debug registers, which user.c loads while it runs and only then (D380); a
 * watchpoint the kernel sets off while working for it stops it as its system call returns.
 */

#include <base/string.h>

#include "arch/cpu.h"
#include "arch/fpu.h"
#include "arch/user.h"
#include "arch/xstate.h"
#include "console/con.h"
#include "console/keyboard.h"
#include "core/kernel.h"
#include "core/log.h"
#include "core/syscall.h"
#include "core/work.h"
#include "mm/kheap.h"
#include "mm/pmm.h"
#include "mm/vmm.h"
#include "proc/exec.h"
#include "proc/handles.h"
#include "proc/modules.h"
#include "proc/process.h"
#include "proc/syscalls.h"
#include "proc/umem.h"

#define FLAG_TF     0x100
#define FLAG_RF     0x10000
#define EMPTY_STACK (64 * 1024)  ///< The stack of a program loaded without a file.

/** A program being debugged. */
typedef struct debug_session
{
    exec_program      program;
    user_registers    registers;
    void             *fpu;  ///< Its vector registers while it is stopped, NULL until it first stops.
    dos64_debug_event event;
    watch_set         watch;
    bool              stepping;
} debug_session;

/** The session of the program the current debugger debugs: one at a time, the debugger being single. */
static debug_session *session;
static process       *debugger;

/** The trap hook: keeps the stopped program's registers and why it stopped. */
static void trap(user_context *context, interrupt_frame *frame)
{
    debug_session *s = context->debug;

    s->registers = (user_registers){
        .rax    = frame->rax,
        .rbx    = frame->rbx,
        .rcx    = frame->rcx,
        .rdx    = frame->rdx,
        .rsi    = frame->rsi,
        .rdi    = frame->rdi,
        .rbp    = frame->rbp,
        .rsp    = frame->rsp,
        .r8     = frame->r8,
        .r9     = frame->r9,
        .r10    = frame->r10,
        .r11    = frame->r11,
        .r12    = frame->r12,
        .r13    = frame->r13,
        .r14    = frame->r14,
        .r15    = frame->r15,
        .rip    = frame->rip,
        .rflags = frame->rflags & ~(uint64_t)FLAG_TF,
    };

    if(!s->fpu) s->fpu = fpu_alloc_state();
    if(s->fpu) fpu_save(s->fpu);

    s->event = (dos64_debug_event){.vector = (uint32_t)frame->vector, .error_code = frame->error_code};

    unsigned hits = (unsigned)(context->debug_status & WATCH_DR6_HITS);

    if(context->debug_break)
    {
        // Ctrl+Break, as an interrupt or a system call returned to it: it runs on from there.
        context->debug_break = false;
        s->event             = (dos64_debug_event){.kind = DOS64_DEBUG_EVENT_BREAK};
    }
    else if(frame->vector == VECTOR_DEBUG && hits)
    {
        unsigned first = (unsigned)__builtin_ctz(hits);

        s->event.kind       = DOS64_DEBUG_EVENT_WATCHPOINT;
        s->event.error_code = context->debug_status;
        s->event.address    = s->watch.address[first];

        // An execution breakpoint is a fault, before the instruction: RF lets it run when the program runs on.
        if(!(context->debug_status & WATCH_SYSTEM) && watch_is_execute(s->watch.dr7, first))
            s->registers.rflags |= FLAG_RF;
    }
    else if(frame->vector == VECTOR_DEBUG && s->stepping && context->debug_status & WATCH_DR6_STEP)
        s->event.kind = DOS64_DEBUG_EVENT_STEP;
    else if(frame->vector == VECTOR_BREAKPOINT)
        s->event.kind = DOS64_DEBUG_EVENT_BREAKPOINT;
    else
    {
        s->event.kind = DOS64_DEBUG_EVENT_EXCEPTION;

        if(frame->vector == VECTOR_PAGE_FAULT) s->event.address = read_cr2();
    }
}

/** Whether Ctrl+Break was pressed while the debugged program ran: it stops. */
static bool take_break(user_context *context)
{
    (void)context;

    return keyboard_take_break_key();
}

static void end_session(void)
{
    if(!session) return;

    if(session->program.child)
    {
        // Ended as a program that faulted would be: its DLLs are not told.
        session->program.child->context.ending = USER_FAULTED;
        process_set_current(session->program.child);
        exec_finish(&session->program, 0);
    }

    if(session->fpu) fpu_free_state(session->fpu);

    kfree(session);
    session  = NULL;
    debugger = NULL;
}

/**
 * A program of nothing but a stack, to run code the debugger has in memory, as DEBUG runs what A assembled when no
 * program is loaded: what it does ends it, not the debugger.
 */
static int64_t load_empty(const char *command_line, exec_program *out)
{
    process *parent = process_current();
    process *child  = process_create(parent, "DEBUG", command_line, NULL);

    if(!child) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    uint64_t pages = EMPTY_STACK / PAGE_SIZE;
    uint64_t stack =
        handles_inherit(parent, child) ? umem_alloc(pages, child->id, UMEM_WRITE | UMEM_GUARD | UMEM_SYSTEM) : 0;

    if(!stack)
    {
        process_destroy(child);
        return SYSCALL_ERROR(DOS64_E_NO_MEMORY);
    }

    child->stack           = stack;
    child->pib->stack      = (void *)stack;
    child->pib->stack_size = EMPTY_STACK;

    *out = (exec_program){
        .parent = parent, .child = child, .stack_end = stack + EMPTY_STACK, .stack_top = stack + EMPTY_STACK - 40};
    return 0;
}

static int64_t sys_debug_load(syscall_frame *frame)
{
    dos64_debug_registers *registers = (dos64_debug_registers *)SYSCALL_ARG2(frame);

    if(!user_access(registers, sizeof(*registers), true)) return SYSCALL_ERROR(DOS64_E_BAD_POINTER);
    if(session) return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

    debug_session *s    = kmalloc(sizeof(*s));
    char          *path = kmalloc(PATH_MAX_BYTES), *line = kmalloc(LINE_MAX_BYTES);
    int64_t        status = s && path && line ? 0 : SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    bool empty = !SYSCALL_ARG0(frame);

    if(status == 0 && !empty) status = user_string(path, (const char *)SYSCALL_ARG0(frame), PATH_MAX_BYTES);

    if(status >= 0)
    {
        if(SYSCALL_ARG1(frame))
            status = user_string(line, (const char *)SYSCALL_ARG1(frame), LINE_MAX_BYTES);
        else
            line[0] = '\0';
    }

    process *self = process_current();

    if(status >= 0)
    {
        base_memset(s, 0, sizeof(*s));
        status = empty ? load_empty(line, &s->program) : exec_load(path, line, NULL, &s->program);
    }

    kfree(path);
    kfree(line);

    // The debugger runs on: the program waits.
    process_set_current(self);

    if(status != 0)
    {
        kfree(s);
        return status;
    }

    // As EXEC starts it: the PIB in RCX, the stack after a call.
    s->registers = (user_registers){
        .rcx = (uint64_t)s->program.child->pib, .rsp = s->program.stack_top, .rip = s->program.entry, .rflags = 0x202};
    s->program.child->context.debug = s;
    s->program.child->context.watch = &s->watch;
    session                         = s;
    debugger                        = self;

    base_memcpy(registers, &s->registers, sizeof(*registers));
    klog("debug", "%s loaded at %llx", s->program.child->pib->program, (unsigned long long)s->program.entry);
    return (int64_t)(uint64_t)s->program.child->pib;
}

static int64_t sys_debug_run(syscall_frame *frame)
{
    dos64_debug_registers *registers = (dos64_debug_registers *)SYSCALL_ARG0(frame);
    uint64_t               flags     = SYSCALL_ARG1(frame);
    dos64_debug_event     *event     = (dos64_debug_event *)SYSCALL_ARG2(frame);

    if(!session || debugger != process_current()) return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);
    if(!user_access(registers, sizeof(*registers), true) || !user_access(event, sizeof(*event), true))
        return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    debug_session *s    = session;
    process       *self = process_current();

    base_memcpy(&s->registers, registers, sizeof(s->registers));
    s->stepping = flags & DOS64_DEBUG_STEP;

    user_registers entry = s->registers;

    if(s->stepping) entry.rflags |= FLAG_TF;

    // A Ctrl+Break pressed while the debugger waited is not for the program.
    keyboard_take_break_key();
    process_set_current(s->program.child);

    uint64_t code = user_resume(&s->program.child->context, &entry, s->fpu);

    if(s->program.child->context.ending == USER_DEBUG_STOP)
    {
        process_set_current(self);
        base_memcpy(registers, &s->registers, sizeof(*registers));
        base_memcpy(event, &s->event, sizeof(*event));

        // The break stopped the program: the debugger does not take it too, as ^C, once its own work has run.
        if(s->event.kind == DOS64_DEBUG_EVENT_BREAK)
        {
            work_run_pending();
            con_check_break();
        }

        return s->event.kind;
    }

    // It ended: finished as EXEC finishes a program.
    int64_t result = exec_finish(&s->program, code);

    process_set_current(self);
    *event = (dos64_debug_event){.kind = DOS64_DEBUG_EVENT_ENDED, .exit_code = result < 0 ? 0 : (uint64_t)result};
    end_session();
    return DOS64_DEBUG_EVENT_ENDED;
}

/** Copies between program memory and a buffer, a page at a time, through the direct map. */
static int64_t copy_memory(uint64_t address, uint8_t *buffer, uint64_t bytes, bool write)
{
    uint64_t done = 0;

    while(done < bytes)
    {
        uint64_t at      = address + done;
        uint64_t in_page = PAGE_SIZE - (at & (PAGE_SIZE - 1));
        uint64_t n       = bytes - done < in_page ? bytes - done : in_page;
        uint64_t physical;

        if(!vmm_user_access(at, false) || !vmm_translate(at, &physical)) break;

        uint8_t *mapped = phys_to_virt(physical);

        if(write)
            base_memcpy(mapped, buffer + done, n);
        else
            base_memcpy(buffer + done, mapped, n);

        done += n;
    }

    return (int64_t)done;
}

static int64_t sys_debug_read(syscall_frame *frame)
{
    uint64_t address = SYSCALL_ARG0(frame), bytes = SYSCALL_ARG2(frame);
    uint8_t *buffer = (uint8_t *)SYSCALL_ARG1(frame);

    if(!user_access(buffer, bytes, true)) return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    return copy_memory(address, buffer, bytes, false);
}

static int64_t sys_debug_write(syscall_frame *frame)
{
    uint64_t address = SYSCALL_ARG0(frame), bytes = SYSCALL_ARG2(frame);
    uint8_t *buffer = (uint8_t *)SYSCALL_ARG1(frame);

    if(!user_access(buffer, bytes, false)) return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    return copy_memory(address, buffer, bytes, true);
}

static int64_t sys_debug_end(syscall_frame *frame)
{
    (void)frame;

    if(!session || debugger != process_current()) return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);

    process *self = process_current();

    end_session();
    process_set_current(self);
    return 0;
}

static int64_t sys_debug_watch(syscall_frame *frame)
{
    if(!session || debugger != process_current()) return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);

    uint64_t index = SYSCALL_ARG0(frame), kind = SYSCALL_ARG3(frame);

    // Loaded when the program runs again.
    if(index >= WATCH_COUNT || kind > DOS64_WATCH_ACCESS ||
       !watch_set_one(&session->watch, (unsigned)index, SYSCALL_ARG1(frame), SYSCALL_ARG2(frame), (unsigned)kind))
        return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    return 0;
}

static int64_t sys_debug_port(syscall_frame *frame)
{
    uint16_t port  = (uint16_t)SYSCALL_ARG0(frame);
    uint64_t bytes = SYSCALL_ARG1(frame), value = SYSCALL_ARG2(frame);
    bool     write = SYSCALL_ARG3(frame) != 0;

    switch(bytes)
    {
        case 1:
            if(write)
                outb(port, (uint8_t)value);
            else
                value = inb(port);

            return (int64_t)value;
        case 2:
            if(write)
                outw(port, (uint16_t)value);
            else
                value = inw(port);

            return (int64_t)value;
        case 4:
            if(write)
                outl(port, (uint32_t)value);
            else
                value = inl(port);

            return (int64_t)value;
        default:
            return SYSCALL_ERROR(DOS64_E_INVALID_DATA);
    }
}

static int64_t sys_debug_module(syscall_frame *frame)
{
    if(!session || debugger != process_current()) return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);

    dos64_module_info info;

    if(!modules_describe(session->program.child, SYSCALL_ARG0(frame), &info))
        return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    return user_write((void *)SYSCALL_ARG1(frame), &info, sizeof(info));
}

static int64_t sys_debug_vectors(syscall_frame *frame)
{
    if(!session || debugger != process_current()) return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);

    dos64_debug_vectors *user  = (dos64_debug_vectors *)SYSCALL_ARG0(frame);
    bool                 write = SYSCALL_ARG1(frame) != 0;

    if(!user_access(user, sizeof(*user), !write)) return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    // Before the program first stops, the initial state it starts with: kept from now on, so that a write holds.
    if(!session->fpu)
    {
        if(!(session->fpu = fpu_alloc_state())) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

        xstate_initial(fpu_layout(), session->fpu);
    }

    dos64_debug_vectors *copy   = kmalloc(sizeof(*copy));
    int64_t              status = 0;

    if(!copy) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    if(write)
    {
        base_memcpy(copy, user, sizeof(*copy));

        if(!xstate_write(fpu_layout(), session->fpu, copy)) status = SYSCALL_ERROR(DOS64_E_INVALID_DATA);
    }
    else
    {
        xstate_read(fpu_layout(), session->fpu, copy);
        base_memcpy(user, copy, sizeof(*copy));
    }

    kfree(copy);
    return status;
}

void debug_process_ended(struct process *p)
{
    // A debugger that ends takes its program with it.
    if(session && debugger == p) end_session();
}

void debug_syscalls_init(void)
{
    user_debug_trap  = trap;
    user_debug_break = take_break;
    syscall_register(DOS64_SYS_DEBUG_LOAD, sys_debug_load);
    syscall_register(DOS64_SYS_DEBUG_RUN, sys_debug_run);
    syscall_register(DOS64_SYS_DEBUG_READ, sys_debug_read);
    syscall_register(DOS64_SYS_DEBUG_WRITE, sys_debug_write);
    syscall_register(DOS64_SYS_DEBUG_END, sys_debug_end);
    syscall_register(DOS64_SYS_DEBUG_PORT, sys_debug_port);
    syscall_register(DOS64_SYS_DEBUG_WATCH, sys_debug_watch);
    syscall_register(DOS64_SYS_DEBUG_MODULE, sys_debug_module);
    syscall_register(DOS64_SYS_DEBUG_VECTORS, sys_debug_vectors);
}