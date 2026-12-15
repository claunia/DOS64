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
 * @file callback.c
 * @brief Calling into programs: Ctrl-C and critical-error handlers, and TSR hooks.
 *
 * A callback runs in ring 3 on its process's hook stack, below the kernel code that calls it. Its return address is a
 * read-only page of code every program can run: it hands RAX to DOS64_SYS_CALLBACK_RETURN, which ends the callback
 * and gives the value back. The vector registers of the code that was interrupted are saved around it, as for any
 * nested run.
 */

#include <base/string.h>

#include "core/log.h"
#include "core/syscall.h"
#include "mm/pmm.h"
#include "proc/callback.h"
#include "proc/process.h"
#include "proc/umem.h"

#define HOOK_STACK_BYTES (64ULL << 10)

static uint64_t trampoline;

static int64_t sys_callback_return(syscall_frame *frame) { user_end(USER_RETURNED, SYSCALL_ARG0(frame)); }

void callback_init(void)
{
    static const uint8_t code[] = {
        0x48, 0x89, 0xC7,              // mov rdi, rax
        0xB8, 0x07, 0x00, 0x00, 0x00,  // mov eax, DOS64_SYS_CALLBACK_RETURN
        0x0F, 0x05,                    // syscall
        0x0F, 0x0B,                    // ud2
    };

    // Owned by no process, so it stays.
    trampoline = umem_alloc(1, 0, UMEM_WRITE | UMEM_SYSTEM);

    if(!trampoline)
    {
        klog("user", "no memory for the callback trampoline");
        return;
    }

    base_memcpy((void *)trampoline, code, sizeof(code));
    umem_protect(trampoline, 1, UMEM_EXECUTE);
    syscall_register(DOS64_SYS_CALLBACK_RETURN, sys_callback_return);
}

int64_t callback_call(process *p, uint64_t function, uint64_t a, uint64_t b, uint64_t c, uint64_t d, bool *returned)
{
    *returned = false;

    if(!trampoline || !function || p->in_callback) return 0;

    if(!p->hook_stack)
    {
        p->hook_stack = umem_alloc(HOOK_STACK_BYTES / PAGE_SIZE, p->id, UMEM_WRITE | UMEM_GUARD | UMEM_SYSTEM);

        if(!p->hook_stack) return 0;
    }

    // As after a call: the return address, then 32 bytes of home space, with RSP + 8 aligned to 16.
    uint64_t       rsp          = p->hook_stack + HOOK_STACK_BYTES - 40;
    const uint64_t arguments[4] = {a, b, c, d};
    user_context   context;

    // The callback acts as its own process: a TSR's hook allocates memory and opens files as the TSR.
    process *running = process_current();

    *(uint64_t *)rsp = trampoline;
    p->in_callback   = true;
    process_set_current(p);

    int64_t result = (int64_t)user_call(&context, function, rsp, arguments);

    process_set_current(running);
    p->in_callback = false;
    *returned      = context.ending == USER_RETURNED;

    return result;
}