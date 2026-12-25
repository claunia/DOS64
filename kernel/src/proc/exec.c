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
 * @file exec.c
 * @brief EXEC: loading a program and running it to its end.
 *
 * The file is read into memory of the new process, checked, and laid out with the DLLs it imports (proc/modules.c).
 * The stack has the size the image asks for, with a guard page below. The DLLs start, then the program starts at its
 * entry point with its PIB in RCX and a stack aligned as for a function call. When it ends, its DLLs hear of it and
 * everything it owns is freed.
 */

#include <base/string.h>
#include <pe/pe.h>

#include "arch/idt.h"
#include "block/bcache.h"
#include "core/kernel.h"
#include "core/log.h"
#include "core/syscall.h"
#include "fs/drives.h"
#include "fs/vfs.h"
#include "mm/kheap.h"
#include "mm/pmm.h"
#include "proc/append.h"
#include "proc/dirs.h"
#include "proc/exec.h"
#include "proc/modules.h"
#include "proc/process.h"
#include "proc/umem.h"

#define ENVIRONMENT_MAX   65536
#define PROGRAM_MAX_BYTES (256ULL << 20)

#define SECTION_HEADER_SIZE 40

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p) { return (uint32_t)get16(p) | (uint32_t)get16(p + 2) << 16; }

static uint64_t get64(const uint8_t *p) { return (uint64_t)get32(p) | (uint64_t)get32(p + 4) << 32; }

/** True when a PE file has a .dos64 section holding the DOS64 program header. */
static bool has_dos64_header(const uint8_t *file, size_t size)
{
    pe_image image;

    if(pe_parse(&image, file, size) != PE_OK) return false;

    for(uint16_t i = 0; i < image.section_count; i++)
    {
        const uint8_t *s   = file + image.section_table + (size_t)i * SECTION_HEADER_SIZE;
        uint32_t       raw = get32(s + 20), raw_size = get32(s + 16);

        if(base_memcmp(s, ".dos64\0", 8) || raw_size < sizeof(dos64_program_header) || raw > size ||
           size - raw < sizeof(dos64_program_header))
            continue;

        const dos64_program_header *h = (const dos64_program_header *)(file + raw);

        return !base_memcmp(h->magic, DOS64_PROGRAM_MAGIC, 8) && h->abi_major == DOS64_ABI_MAJOR;
    }

    return false;
}

static bool extension_is(const char *path, const char *extension)
{
    const char *dot = base_strrchr(path, '.');

    return dot && !base_strcasecmp(dot + 1, extension);
}

exec_type exec_detect(const uint8_t *file, size_t size, const char *path)
{
    // MZ or ZM, as DOS accepted both; anything else is a .COM image, if the name says so.
    if(size < 2 || !((file[0] == 'M' && file[1] == 'Z') || (file[0] == 'Z' && file[1] == 'M')))
        return extension_is(path, "COM") ? EXEC_DOS16 : EXEC_UNKNOWN;

    uint32_t lfanew = size >= 0x40 ? get32(file + 0x3C) : 0;

    if(lfanew && lfanew <= size - 6 && size - lfanew >= 6)
    {
        const uint8_t *h = file + lfanew;

        if(!base_memcmp(h, "PE\0\0", 4))
        {
            uint16_t machine = get16(h + 4);

            if(machine == 0x8664) return has_dos64_header(file, size) ? EXEC_NATIVE : EXEC_WINDOWS;

            // A 32-bit PE behind an MZ stub is a DOS extender's (PE32 for DOS/4G-style or HX), not Windows': let the
            // DPMI host decide.
            return machine == 0x14C ? EXEC_DPMI : EXEC_UNKNOWN;
        }

        if((h[0] == 'L' && (h[1] == 'E' || h[1] == 'X')) || (h[0] == 'P' && h[1] == 'X')) return EXEC_DPMI;
    }

    return EXEC_DOS16;
}

int64_t exec_read_file(const char *path, uint64_t owner, uint64_t *region, size_t *size)
{
    fs_entry  entry;
    fs_status status = vfs_lookup(path, &entry);

    if(status != FS_OK) return syscall_fs_error(status);

    if(entry.attributes & FS_ATTR_DIRECTORY) return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

    if(entry.size > PROGRAM_MAX_BYTES || entry.size < 2) return SYSCALL_ERROR(DOS64_E_BAD_FORMAT);

    *region = umem_alloc((entry.size + PAGE_SIZE - 1) / PAGE_SIZE, owner, UMEM_WRITE | UMEM_SYSTEM);

    if(!*region) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    size_t done;

    status = vfs_read_file(path, (void *)*region, (size_t)entry.size, &done);

    if(status != FS_OK || done != entry.size)
    {
        umem_free(*region);
        return status != FS_OK ? syscall_fs_error(status) : SYSCALL_ERROR(DOS64_E_READ_FAULT);
    }

    *size = (size_t)entry.size;

    return 0;
}

/**
 * Loads the VDM to run a 16-bit DOS program, or until the DPMI host (M13) a DOS-extended one: \DOS64\VDM\VDM.EXE on
 * the boot drive, with the program's short path and its command line after it, as DOSBox takes them.
 */
static int64_t load_in_vdm(const char *canonical, const char *command_line, const char *environment, exec_program *out)
{
    char    vdm[32], program[PATH_MAX_BYTES];
    int     boot   = drives_boot();
    int64_t status = dirs_true_path(canonical, true, program, sizeof(program));

    if(status < 0) return status;

    base_strlcpy(vdm, "C:\\DOS64\\VDM\\VDM.EXE", sizeof(vdm));

    if(boot >= 0) vdm[0] = (char)('A' + boot);

    size_t size = 1 + base_strlen(program) + 1 + base_strlen(command_line) + 1;
    char  *line = kmalloc(size);

    if(!line) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    // A DOS program's command tail starts with the space that ended its name, as COMMAND.COM gave it.
    base_strlcpy(line, " ", size);
    base_strlcat(line, program, size);

    if(*command_line && *command_line != ' ' && *command_line != '\t') base_strlcat(line, " ", size);

    base_strlcat(line, command_line, size);

    status = exec_load(vdm, line, environment, out);
    kfree(line);

    // Without the VDM the program cannot run, as before there was one.
    return status == SYSCALL_ERROR(DOS64_E_FILE_NOT_FOUND) || status == SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND)
               ? SYSCALL_ERROR(DOS64_E_NOT_A_PROGRAM)
               : status;
}

int64_t exec_load(const char *path, const char *command_line, const char *environment, exec_program *out)
{
    char     canonical[PATH_MAX_BYTES], typed[PATH_MAX_BYTES];
    int      drive;
    process *parent = process_current();

    // A program a program runs is read, which its password and those of its directories must let it do (D239).
    if(parent)
    {
        passwords_given given;

        base_strlcpy(typed, path, sizeof(typed));

        if(!vfs_take_passwords(typed, sizeof(typed), &given)) return SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND);

        fs_status allowed = vfs_check_passwords(typed, FS_DRDOS_NEEDS_READ, &given, true, false);

        if(allowed != FS_OK) return syscall_fs_error(allowed);

        path = typed;
    }

    fs_status resolved = vfs_resolve_unc(path, &drive, canonical, sizeof(canonical));
    fs_entry  found;
    char      appended[PATH_MAX_BYTES];

    // With APPEND /X, a program that is not there is looked for in its directories (D179).
    if(resolved == FS_OK && vfs_lookup(canonical, &found) == FS_NOT_FOUND && parent &&
       append_find(path, true, appended, sizeof(appended)))
        resolved = vfs_resolve_unc(appended, &drive, canonical, sizeof(canonical));

    if(resolved != FS_OK) return syscall_fs_error(resolved);

    // The program is told its path by its long names, which keep naming it when its aliases change (D392).
    char *real = kmalloc(PATH_MAX_BYTES);

    if(real && dirs_true_path(canonical, false, real, PATH_MAX_BYTES) > 0)
        base_strlcpy(canonical, real, sizeof(canonical));

    kfree(real);

    process *child = process_create(parent, canonical, command_line, environment);

    if(!child) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    if(!handles_inherit(parent, child))
    {
        process_destroy(child);
        return SYSCALL_ERROR(DOS64_E_TOO_MANY_OPEN);
    }

    uint64_t file;
    size_t   size;
    int64_t  status = exec_read_file(canonical, child->id, &file, &size);
    uint64_t entry = 0, stack_bytes = 0;

    if(status == 0)
    {
        exec_type type = exec_detect((const uint8_t *)file, size, canonical);

        switch(type)
        {
            case EXEC_NATIVE:
                status = modules_load_program(child, (const uint8_t *)file, size, &entry, &stack_bytes);
                break;
            case EXEC_DPMI:
            case EXEC_DOS16:
                break;
            default:
                status = SYSCALL_ERROR(DOS64_E_BAD_FORMAT);
                break;
        }

        umem_free(file);

        // DOS programs run in the VDM, which is started in their place.
        if(type == EXEC_DOS16 || type == EXEC_DPMI)
        {
            process_destroy(child);
            return load_in_vdm(canonical, command_line ? command_line : "", environment, out);
        }
    }

    uint64_t stack = 0;

    if(status == 0)
    {
        uint64_t pages = stack_bytes / PAGE_SIZE;

        stack = umem_alloc(pages, child->id, UMEM_WRITE | UMEM_GUARD | UMEM_SYSTEM);

        if(!stack) status = SYSCALL_ERROR(DOS64_E_NO_MEMORY);

        child->stack           = stack;
        child->pib->stack      = (void *)stack;
        child->pib->stack_size = pages * PAGE_SIZE;
    }

    if(status != 0)
    {
        process_destroy(child);
        return status;
    }

    // The DLLs and TLS callbacks start first, on the program's stack.
    status = modules_start(child, stack + stack_bytes);

    if(status != 0)
    {
        process_set_current(parent);
        process_destroy(child);
        return status;
    }

    *out = (exec_program){.parent    = parent,
                          .child     = child,
                          .entry     = entry,
                          .stack_end = stack + stack_bytes,
                          // As after a call: 32 bytes of home space and a return address slot, RSP + 8 aligned to 16.
                          .stack_top = stack + stack_bytes - 40};
    return 0;
}

int64_t exec_finish(exec_program *program, uint64_t code)
{
    // What the program wrote goes to the disks before its parent goes on, unless the cache is set otherwise.
    bcache_program_ended();

    process *parent = program->parent, *child = program->child;
    int64_t  status = 0;
    int      ending = DOS64_ENDED_NORMALLY;

    dos64_fault fault;

    base_memset(&fault, 0, sizeof(fault));

    if(child->context.ending == USER_FAULTED)
    {
        ending = DOS64_ENDED_FAULT;

        fault.vector     = (uint32_t)child->context.fault_vector;
        fault.error_code = (uint32_t)child->context.fault_error;
        fault.address    = child->context.fault_rip;
        fault.accessed   = child->context.fault_address;
        base_strlcpy(fault.name, exception_name(child->context.fault_vector), sizeof(fault.name));

        // Where it faulted, as an offset in the program or the DLL, which a map or a disassembly of the file finds.
        for(module *m = child->modules; m; m = m->next)
            if(child->context.fault_rip >= m->base && child->context.fault_rip < m->base + m->pages * PAGE_SIZE)
            {
                klog("exec", "the fault is in %s at offset %llx", m->name,
                     (unsigned long long)(child->context.fault_rip - m->base));
                base_strlcpy(fault.module, m->name, sizeof(fault.module));
                fault.offset = child->context.fault_rip - m->base;
                break;
            }
    }
    else if(child->context.ending == USER_BREAK)
        ending = DOS64_ENDED_CTRL_C;
    else if(child->context.ending == USER_CRITICAL)
        ending = DOS64_ENDED_CRITICAL;
    else if(child->context.ending == USER_NOT_STARTED)
        status = SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    // Its DLLs hear of the end, unless it stays resident with them or did not end by itself.
    if(ending == DOS64_ENDED_NORMALLY && !child->resident && child->context.ending != USER_NOT_STARTED)
        modules_stop(child, program->stack_end);

    process_set_current(parent);

    // A resident program keeps everything but its stack, and its image up to what it asked to keep.
    if(child->resident && ending == DOS64_ENDED_NORMALLY)
    {
        ending = DOS64_ENDED_RESIDENT;
        umem_free(child->stack);

        uint64_t pages = (child->keep_bytes + PAGE_SIZE - 1) / PAGE_SIZE;

        if(pages && pages < umem_pages(child->image)) umem_resize(child->image, pages);

        child->parent = NULL;
        process_keep(child);
        klog("exec", "%s stays resident", child->pib->program);
    }
    else
        process_destroy(child);

    program->child = NULL;

    if(status != 0) return status;

    uint16_t result = (uint16_t)((code & 0xFF) | (uint16_t)ending << 8);

    if(parent)
    {
        parent->child_code  = result;
        parent->child_fault = fault;
    }

    return result;
}

int64_t exec_run(const char *path, const char *command_line, const char *environment)
{
    exec_program program;
    int64_t      status = exec_load(path, command_line, environment, &program);

    if(status != 0) return status;

    uint64_t code = user_run(&program.child->context, program.entry, program.stack_top, (uint64_t)program.child->pib);

    return exec_finish(&program, code);
}

static int64_t sys_exec(syscall_frame *frame)
{
    char   *path = kmalloc(PATH_MAX_BYTES), *line = kmalloc(LINE_MAX_BYTES);
    char   *environment = NULL;
    int64_t status      = path && line ? 0 : SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    if(status == 0) status = user_string(path, (const char *)SYSCALL_ARG0(frame), PATH_MAX_BYTES);

    if(status >= 0)
    {
        if(SYSCALL_ARG1(frame))
            status = user_string(line, (const char *)SYSCALL_ARG1(frame), LINE_MAX_BYTES);
        else
            line[0] = '\0';
    }

    // An environment block: strings up to an empty one.
    if(status >= 0 && SYSCALL_ARG2(frame))
    {
        const char *from = (const char *)SYSCALL_ARG2(frame);
        size_t      at   = 0;

        environment = kmalloc(ENVIRONMENT_MAX);
        status      = environment ? 0 : SYSCALL_ERROR(DOS64_E_NO_MEMORY);

        while(status >= 0)
        {
            status = user_string(environment + at, from + at, ENVIRONMENT_MAX - at - 1);

            if(status == 0) break;

            if(status > 0) at += (size_t)status + 1;
        }

        if(status == SYSCALL_ERROR(DOS64_E_INVALID_NAME)) status = SYSCALL_ERROR(DOS64_E_BAD_ENVIRONMENT);
    }

    if(status >= 0) status = exec_run(path, line, environment);

    kfree(path);
    kfree(line);
    kfree(environment);

    return status;
}

void exec_init(void) { syscall_register(DOS64_SYS_EXEC, sys_exec); }