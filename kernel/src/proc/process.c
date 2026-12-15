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
 * @file process.c
 * @brief Processes: what the kernel keeps of each program, and its Process Info Block.
 *
 * The PIB, the program's path, its command line and its environment share one region of the program's memory, which
 * the process owns.
 */

#include <base/format.h>
#include <base/string.h>

#include "arch/cpu.h"
#include "core/kernel.h"
#include "core/syscall.h"
#include "fs/drives.h"
#include "mm/kheap.h"
#include "mm/pmm.h"
#include "proc/dirs.h"
#include "proc/hooks.h"
#include "proc/modules.h"
#include "proc/process.h"
#include "proc/umem.h"

#define PIB_VERSION         1
#define ENVIRONMENT_MINIMUM 4096  ///< Bytes of environment every program gets at least, for its SET commands.

static process *current;
static process *residents;
static uint64_t next_id = 1;

process *process_current(void) { return current; }

#define MSR_GS_BASE 0xC0000101

void process_set_current(process *p)
{
    current = p;

    // The kernel leaves GS alone, so the program's thread block stays in it across interrupts and syscalls.
    wrmsr(MSR_GS_BASE, p ? p->thread_block : 0);
}

process *process_find(uint64_t id)
{
    for(process *p = current; p; p = p->parent)
        if(p->id == id) return p;

    for(process *p = residents; p; p = p->next_resident)
        if(p->id == id) return p;

    return NULL;
}

void process_keep(process *p)
{
    p->next_resident = residents;
    residents        = p;
}

/** Bytes of an environment block, its final empty string included. */
static size_t environment_length(const char *environment)
{
    size_t length = 0;

    while(environment[length]) length += base_strlen(environment + length) + 1;

    return length + 1;
}

/** The environment of the first program, until CONFIG.SYS and AUTOEXEC.BAT give one. */
static size_t default_environment(char *out, size_t size)
{
    char drive = (char)('A' + (drives_boot() >= 0 ? drives_boot() : 2));
    int  n = base_snprintf(out, size, "COMSPEC=%c:\\COMMAND.COM%cPATH=%c:\\DOS64;%c:\\%cPROMPT=$P$G%c", drive, 0, drive,
                           drive, 0, 0);

    out[n] = '\0';

    return (size_t)n + 1;
}

process *process_create(process *parent, const char *program, const char *command_line, const char *environment)
{
    char        defaults[256];
    const char *env = environment;
    size_t      env_length;

    if(!env && parent)
        env = parent->pib->environment;
    else if(!env)
    {
        default_environment(defaults, sizeof(defaults));
        env = defaults;
    }

    env_length = environment_length(env);

    size_t program_length = base_strlen(program) + 1, line_length = base_strlen(command_line) + 1;
    size_t env_size = env_length + ENVIRONMENT_MINIMUM;
    size_t total    = sizeof(dos64_pib) + program_length + line_length + env_size;

    process *p = kzalloc(sizeof(*p));

    if(!p) return NULL;

    p->id     = next_id++;
    p->parent = parent;

    uint64_t region = umem_alloc((total + PAGE_SIZE - 1) / PAGE_SIZE, p->id, UMEM_WRITE | UMEM_SYSTEM);

    if(!region)
    {
        kfree(p);
        return NULL;
    }

    // The region is mapped and zeroed; the kernel writes it through the program's own mapping.
    dos64_pib *pib  = (dos64_pib *)region;
    char      *text = (char *)(pib + 1);

    pib->size      = sizeof(*pib);
    pib->version   = PIB_VERSION;
    pib->id        = p->id;
    pib->parent_id = parent ? parent->id : 0;

    base_memcpy(text, program, program_length);
    pib->program = text;
    text += program_length;

    base_memcpy(text, command_line, line_length);
    pib->command_line = text;
    text += line_length;

    base_memcpy(text, env, env_length);
    pib->environment      = text;
    pib->environment_size = env_size;

    p->pib = pib;

    return p;
}

void process_destroy(process *p)
{
    handles_close_all(p);
    dirs_process_ended(p->id);
    hooks_process_ended(p->id);
    umem_free_owner(p->id);
    modules_free(p);
    kfree(p);
}

static int64_t sys_get_pib(syscall_frame *frame)
{
    (void)frame;

    return current ? (int64_t)(uint64_t)current->pib : SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);
}

static int64_t sys_set_handler(syscall_frame *frame)
{
    process  *p = current;
    uint64_t *slot;

    if(!p) return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);

    switch(SYSCALL_ARG0(frame))
    {
        case DOS64_HANDLER_CTRL_C:
            slot = &p->ctrl_c_handler;
            break;
        case DOS64_HANDLER_CRITICAL_ERROR:
            slot = &p->critical_handler;
            break;
        default:
            return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);
    }

    uint64_t previous = *slot;

    *slot = SYSCALL_ARG1(frame);

    return (int64_t)previous;
}

static int64_t sys_keep_resident(syscall_frame *frame)
{
    if(!current) return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);

    current->resident   = true;
    current->keep_bytes = SYSCALL_ARG1(frame);
    user_exit(SYSCALL_ARG0(frame));
}

static int64_t sys_return_code(syscall_frame *frame)
{
    (void)frame;

    return current ? current->child_code : 0;
}

void process_init(void)
{
    syscall_register(DOS64_SYS_GET_PIB, sys_get_pib);
    syscall_register(DOS64_SYS_RETURN_CODE, sys_return_code);
    syscall_register(DOS64_SYS_SET_HANDLER, sys_set_handler);
    syscall_register(DOS64_SYS_KEEP_RESIDENT, sys_keep_resident);
}