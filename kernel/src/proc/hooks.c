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
 * @file hooks.c
 * @brief TSR hooks and multiplex services: what hooking interrupt vectors and INT 2Fh were for DOS programs.
 *
 * A hook is a function of a program, often one that stayed resident, that the kernel calls for an event: each DOS
 * timer tick, each keystroke before programs see it, idling, Ctrl-C, before and after each syscall, and a single floppy
 * drive changing its letter, which is called where it happens, in the middle of the file operation, as INT 2Fh
 * AX=4A00h was. Mouse event
 * handlers (proc/mouse.c) are called at the same safe points. Hooks run in
 * ring 3, as their own process, at safe points: after syscalls, on the way back from an interrupt to a program, and
 * while the system waits. A timer hook is called once for each tick that went by. A multiplex service is a named
 * function other programs call through the kernel.
 *
 * Hook functions are Microsoft x64 functions: uint64_t hook(void *context, uint64_t argument). The argument is the tick
 * count, the key word, or the syscall number; keyboard and Ctrl-C hooks return 1 to swallow the event. Services are
 * int64_t service(void *context, uint64_t function, uint64_t argument).
 */

#include <base/string.h>

#include "arch/idt.h"
#include "console/keyboard.h"
#include "core/syscall.h"
#include "core/work.h"
#include "dev/timer.h"
#include "proc/callback.h"
#include "proc/hooks.h"
#include "proc/mouse.h"
#include "proc/process.h"

#define HOOKS         64
#define SERVICES      32
#define NAME_BYTES    32
#define TICKS_AT_ONCE 4  ///< Timer ticks a late safe point catches up on at most.

typedef struct
{
    uint64_t id;  ///< 0 when free.
    uint64_t owner;
    int      event;
    uint64_t function;
    uint64_t context;
} hook;

typedef struct
{
    uint64_t owner;  ///< 0 when free.
    char     name[NAME_BYTES];
    uint64_t function;
    uint64_t context;
} service;

static hook     hooks[HOOKS];
static service  services[SERVICES];
static uint64_t next_id = 1;
static bool     running;
static uint64_t last_tick;
static unsigned counts[DOS64_HOOK_FLOPPY + 1];  ///< Hooks of each event, to skip the work when there are none.

/** Calls every hook of an event; true when one returns non-zero and @p stop_at_yes. */
static bool run(int event, uint64_t argument, bool stop_at_yes)
{
    if(!counts[event]) return false;

    for(int i = 0; i < HOOKS; i++)
    {
        if(!hooks[i].id || hooks[i].event != event) continue;

        process *owner = process_find(hooks[i].owner);
        bool     returned;

        if(!owner) continue;

        int64_t answer = callback_call(owner, hooks[i].function, hooks[i].context, argument, 0, 0, &returned);

        if(stop_at_yes && returned && answer) return true;
    }

    return false;
}

static bool keyboard_filter(uint16_t word) { return run(DOS64_HOOK_KEYBOARD, word, true); }

/** A safe point: the timer ticks that went by, then the new keys. */
static void poll(void)
{
    if(running) return;

    running = true;

    uint64_t now = timer_dos_ticks();

    if(now - last_tick > TICKS_AT_ONCE) last_tick = now - TICKS_AT_ONCE;

    while(last_tick < now) run(DOS64_HOOK_TIMER, ++last_tick, false);

    if(counts[DOS64_HOOK_KEYBOARD]) keyboard_filter_new();

    mouse_deliver();
    running = false;
}

static void idle(void)
{
    poll();

    if(running || !counts[DOS64_HOOK_IDLE]) return;

    running = true;
    run(DOS64_HOOK_IDLE, 0, false);
    running = false;
}

bool hooks_floppy(int letter, int current)
{
    if(running || !counts[DOS64_HOOK_FLOPPY]) return false;

    running    = true;
    bool shown = run(DOS64_HOOK_FLOPPY, (uint64_t)letter | (uint64_t)current << 8, true);
    running    = false;
    return shown;
}

bool hooks_ctrl_c(void) { return !keyboard_secure() && run(DOS64_HOOK_CTRL_C, 0, true); }

static void before_call(uint64_t number)
{
    if(running || !counts[DOS64_HOOK_BEFORE_CALL] || number == DOS64_SYS_CALLBACK_RETURN) return;

    running = true;
    run(DOS64_HOOK_BEFORE_CALL, number, false);
    running = false;
}

static void after_call(uint64_t number)
{
    poll();

    if(running || !counts[DOS64_HOOK_AFTER_CALL] || number == DOS64_SYS_CALLBACK_RETURN) return;

    running = true;
    run(DOS64_HOOK_AFTER_CALL, number, false);
    running = false;
}

void hooks_process_ended(uint64_t process_id)
{
    for(int i = 0; i < HOOKS; i++)
        if(hooks[i].id && hooks[i].owner == process_id)
        {
            counts[hooks[i].event]--;
            hooks[i].id = 0;
        }

    for(int i = 0; i < SERVICES; i++)
        if(services[i].owner == process_id) services[i].owner = 0;
}

static int64_t sys_hook(syscall_frame *frame)
{
    process *p     = process_current();
    int      event = (int)SYSCALL_ARG0(frame);

    if(!p || event < DOS64_HOOK_TIMER || event > DOS64_HOOK_FLOPPY) return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);

    if(!SYSCALL_ARG1(frame)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    for(int i = 0; i < HOOKS; i++)
        if(!hooks[i].id)
        {
            hooks[i] = (hook){next_id++, p->id, event, SYSCALL_ARG1(frame), SYSCALL_ARG2(frame)};
            counts[event]++;

            if(event == DOS64_HOOK_TIMER && counts[event] == 1) last_tick = timer_dos_ticks();

            return (int64_t)hooks[i].id;
        }

    return SYSCALL_ERROR(DOS64_E_NO_MEMORY);
}

static int64_t sys_unhook(syscall_frame *frame)
{
    for(int i = 0; i < HOOKS; i++)
        if(hooks[i].id && hooks[i].id == SYSCALL_ARG0(frame))
        {
            counts[hooks[i].event]--;
            hooks[i].id = 0;
            return 0;
        }

    return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);
}

static service *find_service(const char *name)
{
    for(int i = 0; i < SERVICES; i++)
        if(services[i].owner && !base_strcasecmp(services[i].name, name)) return &services[i];

    return NULL;
}

static int64_t sys_service_add(syscall_frame *frame)
{
    char     name[NAME_BYTES];
    process *p      = process_current();
    int64_t  status = user_string(name, (const char *)SYSCALL_ARG0(frame), sizeof(name));

    if(status < 0) return status;

    if(!p || !SYSCALL_ARG1(frame) || !name[0]) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if(find_service(name)) return SYSCALL_ERROR(DOS64_E_FILE_EXISTS);

    for(int i = 0; i < SERVICES; i++)
        if(!services[i].owner)
        {
            services[i].owner = p->id;
            base_strlcpy(services[i].name, name, sizeof(services[i].name));
            services[i].function = SYSCALL_ARG1(frame);
            services[i].context  = SYSCALL_ARG2(frame);
            return 0;
        }

    return SYSCALL_ERROR(DOS64_E_NO_MEMORY);
}

static int64_t sys_service_remove(syscall_frame *frame)
{
    char     name[NAME_BYTES];
    int64_t  status = user_string(name, (const char *)SYSCALL_ARG0(frame), sizeof(name));
    service *s;

    if(status < 0) return status;

    if(!(s = find_service(name))) return SYSCALL_ERROR(DOS64_E_FILE_NOT_FOUND);

    s->owner = 0;

    return 0;
}

static int64_t sys_service_call(syscall_frame *frame)
{
    char     name[NAME_BYTES];
    int64_t  status = user_string(name, (const char *)SYSCALL_ARG0(frame), sizeof(name));
    service *s;

    if(status < 0) return status;

    if(!(s = find_service(name))) return SYSCALL_ERROR(DOS64_E_FILE_NOT_FOUND);

    process *owner = process_find(s->owner);
    bool     returned;

    if(!owner) return SYSCALL_ERROR(DOS64_E_FILE_NOT_FOUND);

    int64_t answer =
        callback_call(owner, s->function, s->context, SYSCALL_ARG1(frame), SYSCALL_ARG2(frame), 0, &returned);

    return returned ? answer : SYSCALL_ERROR(DOS64_E_GENERAL_FAILURE);
}

void hooks_init(void)
{
    syscall_before        = before_call;
    syscall_after_hooks   = after_call;
    work_idle_hook        = idle;
    interrupt_return_hook = poll;
    keyboard_set_filter(keyboard_filter);
    syscall_register(DOS64_SYS_HOOK, sys_hook);
    syscall_register(DOS64_SYS_UNHOOK, sys_unhook);
    syscall_register(DOS64_SYS_SERVICE_ADD, sys_service_add);
    syscall_register(DOS64_SYS_SERVICE_REMOVE, sys_service_remove);
    syscall_register(DOS64_SYS_SERVICE_CALL, sys_service_call);
}