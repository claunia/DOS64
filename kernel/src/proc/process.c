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
#include "audio/audio.h"
#include "console/con.h"
#include "core/kernel.h"
#include "core/log.h"
#include "core/packet.h"
#include "core/printers.h"
#include "core/sockets.h"
#include "core/syscall.h"
#include "fs/drives.h"
#include "fs/vfs.h"
#include "mm/kheap.h"
#include "mm/pmm.h"
#include "proc/dirs.h"
#include "proc/hooks.h"
#include "proc/modules.h"
#include "proc/mouse.h"
#include "proc/process.h"
#include "proc/syscalls.h"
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
    // CON speaks the program's encoding: UTF-8 unless it asked for code page bytes. A sequence the last program cut
    // short is shown as it is, unless a resident program's hook only runs in between.
    if(!(p && p->in_callback) && !(current && current->in_callback)) con_flush_text();

    current = p;
    con_set_utf8(!p || !p->console_codepage);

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

void process_release(process *p)
{
    process **link = &residents;

    while(*link && *link != p) link = &(*link)->next_resident;

    if(*link) *link = p->next_resident;

    klog("exec", "%s is unloaded", p->pib ? p->pib->program : "a resident program");
    process_destroy(p);
}

process *process_at(uint64_t index)
{
    uint64_t count = 0, running = 0;

    for(process *p = residents; p; p = p->next_resident) count++;

    // The list has the latest first.
    if(index < count)
    {
        process *p = residents;

        for(uint64_t i = count - 1 - index; i; i--) p = p->next_resident;

        return p;
    }

    index -= count;

    for(process *p = current; p; p = p->parent) running++;

    if(index >= running) return NULL;

    process *p = current;

    for(uint64_t i = running - 1 - index; i; i--) p = p->parent;

    return p;
}

/** Bytes of an environment block, its final empty string included. */
static size_t environment_length(const char *environment)
{
    size_t length = 0;

    while(environment[length]) length += base_strlen(environment + length) + 1;

    return length + 1;
}

#define INITIAL_ENVIRONMENT_BYTES 4096

/** The environment of the first program: DOS64's defaults, then what CONFIG.SYS sets. Empty until first used. */
static char initial_environment[INITIAL_ENVIRONMENT_BYTES];

static void make_initial_environment(void)
{
    if(initial_environment[0]) return;

    // The search path is DOS64's own directory alone: other directories are AUTOEXEC.BAT's to add (D214).
    char drive = (char)('A' + (drives_boot() >= 0 ? drives_boot() : 2));
    int  n     = base_snprintf(initial_environment, sizeof(initial_environment) - 1,
                               "COMSPEC=%c:\\COMMAND.COM%cPATH=%c:\\DOS64%cPROMPT=$P$G%c", drive, 0, drive, 0, 0);

    initial_environment[n] = '\0';
}

bool process_set_initial_variable(const char *name, size_t name_length, const char *value, size_t value_length)
{
    make_initial_environment();

    // Without the variable, then with it at the end, as DOS adds it.
    char  *env  = initial_environment;
    size_t used = environment_length(env), at = 0;

    while(env[at])
    {
        size_t length = base_strlen(env + at);

        if(length > name_length && env[at + name_length] == '=' && !base_strncasecmp(env + at, name, name_length))
        {
            base_memmove(env + at, env + at + length + 1, used - (at + length + 1));
            used -= length + 1;
            continue;
        }

        at += length + 1;
    }

    if(!value_length) return true;

    // NAME=value, the zero byte, and the empty string that ends the block.
    if(used - 1 + name_length + 1 + value_length + 1 + 1 > sizeof(initial_environment)) return false;

    char *out = env + used - 1;

    for(size_t i = 0; i < name_length; i++) *out++ = (char)base_toupper(name[i]);

    *out++ = '=';
    base_memcpy(out, value, value_length);
    out += value_length;
    *out++ = '\0';
    *out   = '\0';

    return true;
}

process *process_create(process *parent, const char *program, const char *command_line, const char *environment)
{
    const char *env = environment;
    size_t      env_length;

    if(!env && parent)
        env = parent->pib->environment;
    else if(!env)
    {
        make_initial_environment();
        env = initial_environment;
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
    debug_process_ended(p);
    handles_close_all(p);
    dirs_process_ended(p->id);
    hooks_process_ended(p->id);
    mouse_process_ended(p->id);
    dpmi_process_ended(p->id);
    sockets_process_ended(p->id);
    audio_process_ended(p->id);
    printers_process_ended(p->id);
    packet_process_ended(p->id);
    console_process_ended(p->id);
    vfs_process_ended(p->id);
    umem_free_owner(p->id);
    modules_free(p);
    kfree(p->environment_changes);
    kfree(p);
}

static int64_t sys_get_pib(syscall_frame *frame)
{
    (void)frame;

    return current ? (int64_t)(uint64_t)current->pib : SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);
}

static int64_t sys_log(syscall_frame *frame)
{
    char    tag[16], text[256];
    int64_t status = user_string(tag, (const char *)SYSCALL_ARG0(frame), sizeof(tag));

    if(status < 0) return status;
    if((status = user_string(text, (const char *)SYSCALL_ARG1(frame), sizeof(text))) < 0) return status;

    klog(tag, "%s", text);
    return 0;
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

static int64_t sys_release_resident(syscall_frame *frame)
{
    (void)frame;

    // Only a resident program, from its own callback: a running one ends by exiting.
    if(!current || !current->resident || !current->in_callback) return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

    // Nothing calls it any more; it is freed once its callback returns (callback.c).
    current->releasing = true;
    hooks_process_ended(current->id);
    return 0;
}

static int64_t sys_return_code(syscall_frame *frame)
{
    (void)frame;

    return current ? current->child_code : 0;
}

static int64_t sys_last_fault(syscall_frame *frame)
{
    if(!current || (current->child_code >> 8) != DOS64_ENDED_FAULT) return SYSCALL_ERROR(DOS64_E_FILE_NOT_FOUND);

    return user_write((void *)SYSCALL_ARG0(frame), &current->child_fault, sizeof(current->child_fault));
}

#define CHANGES_MAX (32 * 1024)

static int64_t sys_parent_setenv(syscall_frame *frame)
{
    char    name[256], value[4096] = "";
    int64_t status;

    if(!current || !current->parent) return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);

    if((status = user_string(name, (const char *)SYSCALL_ARG0(frame), sizeof(name))) < 0) return status;

    if(SYSCALL_ARG1(frame) && (status = user_string(value, (const char *)SYSCALL_ARG1(frame), sizeof(value))) < 0)
        return status;

    if(!name[0] || base_strchr(name, '=')) return SYSCALL_ERROR(DOS64_E_INVALID_NAME);

    process *parent = current->parent;
    size_t   names = base_strlen(name), values = base_strlen(value);
    size_t   length = parent->changes_length + names + 1 + values + 1;

    if(length > CHANGES_MAX) return SYSCALL_ERROR(DOS64_E_BAD_ENVIRONMENT);

    char *changes = kmalloc(length);

    if(!changes) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    // NAME=value after those waiting: the parent applies them in order, so the last one of a name wins.
    char *at = changes;

    if(parent->changes_length) base_memcpy(at, parent->environment_changes, parent->changes_length);

    at += parent->changes_length;
    base_memcpy(at, name, names);
    at[names] = '=';
    base_memcpy(at + names + 1, value, values + 1);

    kfree(parent->environment_changes);
    parent->environment_changes = changes;
    parent->changes_length      = (uint32_t)length;
    return 0;
}

static int64_t sys_environment_changes(syscall_frame *frame)
{
    char    *buffer = (char *)SYSCALL_ARG0(frame);
    uint64_t size   = SYSCALL_ARG1(frame);

    if(!current || !current->changes_length) return 0;

    uint64_t needed = current->changes_length + 1;

    if(!buffer) return (int64_t)needed;

    if(size < needed) return SYSCALL_ERROR(DOS64_E_BUFFER_TOO_SMALL);

    static const char end = '\0';
    int64_t           status;

    if((status = user_write(buffer, current->environment_changes, current->changes_length)) < 0) return status;

    if((status = user_write(buffer + current->changes_length, &end, 1)) < 0) return status;

    kfree(current->environment_changes);
    current->environment_changes = NULL;
    current->changes_length      = 0;
    return (int64_t)needed;
}

void process_init(void)
{
    syscall_register(DOS64_SYS_PARENT_SETENV, sys_parent_setenv);
    syscall_register(DOS64_SYS_ENVIRONMENT_CHANGES, sys_environment_changes);
    syscall_register(DOS64_SYS_GET_PIB, sys_get_pib);
    syscall_register(DOS64_SYS_LOG, sys_log);
    syscall_register(DOS64_SYS_RETURN_CODE, sys_return_code);
    syscall_register(DOS64_SYS_LAST_FAULT, sys_last_fault);
    syscall_register(DOS64_SYS_SET_HANDLER, sys_set_handler);
    syscall_register(DOS64_SYS_KEEP_RESIDENT, sys_keep_resident);
    syscall_register(DOS64_SYS_RELEASE_RESIDENT, sys_release_resident);
}