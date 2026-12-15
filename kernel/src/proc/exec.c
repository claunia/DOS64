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
 * The file is read into memory of the new process, checked, and laid out at a free place of the native program space,
 * since every program shares one address space: images are always relocated. Each section then gets the protection
 * it asks for, never both writable and executable. The stack has the size the image asks for, with a guard page below.
 * The program starts at its entry point with its PIB in RCX and a stack aligned as for a function call. When it ends,
 * everything it owns is freed.
 */

#include <base/string.h>
#include <pe/pe.h>

#include "core/kernel.h"
#include "core/log.h"
#include "core/syscall.h"
#include "fs/vfs.h"
#include "mm/kheap.h"
#include "mm/pmm.h"
#include "proc/exec.h"
#include "proc/process.h"
#include "proc/umem.h"

#define PATH_MAX_BYTES    512
#define LINE_MAX_BYTES    32768
#define ENVIRONMENT_MAX   65536
#define PROGRAM_MAX_BYTES (256ULL << 20)

#define STACK_DEFAULT (1ULL << 20)
#define STACK_MINIMUM (64ULL << 10)
#define STACK_MAXIMUM (256ULL << 20)

#define SECTION_HEADER_SIZE 40
#define SECTION_EXECUTE     0x20000000U
#define SECTION_WRITE       0x80000000U

#define DIRECTORY_IMPORT 1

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

/** Reads a whole file into a fresh region of the program space owned by @p owner. */
static int64_t read_program(const char *path, uint64_t owner, uint64_t *region, size_t *size)
{
    fs_volume *volume;
    fs_entry   entry;
    fs_status  status = vfs_lookup(path, &volume, &entry);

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

/** Lays out, relocates and protects a native image for @p p. */
static int64_t load_image(process *p, const uint8_t *file, size_t size, uint64_t *entry, uint64_t *stack_bytes)
{
    pe_image image;

    if(pe_parse(&image, file, size) != PE_OK || !image.entry_rva) return SYSCALL_ERROR(DOS64_E_BAD_FORMAT);

    // The optional header gives the stack size and the data directories.
    const uint8_t *optional    = file + get32(file + 0x3C) + 24;
    uint32_t       directories = get32(optional + 108);

    if(directories > DIRECTORY_IMPORT && get32(optional + 112 + 8 * DIRECTORY_IMPORT + 4))
    {
        klog("exec", "%s imports from DLLs, which DOS64 does not have yet", p->pib->program);
        return SYSCALL_ERROR(DOS64_E_BAD_FORMAT);
    }

    uint64_t stack = get64(optional + 72);

    *stack_bytes = stack < STACK_MINIMUM ? STACK_DEFAULT : stack > STACK_MAXIMUM ? STACK_MAXIMUM : stack;

    uint64_t pages = (image.image_size + PAGE_SIZE - 1) / PAGE_SIZE;
    uint64_t base  = umem_alloc(pages, p->id, UMEM_WRITE | UMEM_SYSTEM);

    if(!base) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    pe_status pe = pe_load(&image, (void *)base, pages * PAGE_SIZE);

    if(pe == PE_OK) pe = pe_relocate(&image, (void *)base, base);

    if(pe != PE_OK)
    {
        klog("exec", "cannot lay out %s: %s", p->pib->program, pe_status_text(pe));
        umem_free(base);
        return SYSCALL_ERROR(pe == PE_NO_RELOCATIONS ? DOS64_E_BAD_FORMAT : DOS64_E_INVALID_DATA);
    }

    // Headers read only, then each section as it asks; never writable and executable at once.
    umem_protect(base, pages, 0);

    for(uint16_t i = 0; i < image.section_count; i++)
    {
        const uint8_t *s            = file + image.section_table + (size_t)i * SECTION_HEADER_SIZE;
        uint32_t       virtual_size = get32(s + 8), rva = get32(s + 12), characteristics = get32(s + 36);
        uint64_t       first = rva / PAGE_SIZE, last = (rva + (uint64_t)virtual_size + PAGE_SIZE - 1) / PAGE_SIZE;
        unsigned       flags = characteristics & SECTION_WRITE     ? UMEM_WRITE
                               : characteristics & SECTION_EXECUTE ? UMEM_EXECUTE
                                                                   : 0;

        if(virtual_size && last > first && last <= pages) umem_protect(base + first * PAGE_SIZE, last - first, flags);
    }

    p->image           = base;
    p->pib->image      = (void *)base;
    p->pib->image_size = image.image_size;
    *entry             = base + image.entry_rva;

    return 0;
}

int64_t exec_run(const char *path, const char *command_line, const char *environment)
{
    char     canonical[PATH_MAX_BYTES];
    int      drive;
    process *parent = process_current();

    fs_status resolved = vfs_resolve(path, &drive, canonical, sizeof(canonical));

    if(resolved != FS_OK) return syscall_fs_error(resolved);

    process *child = process_create(parent, canonical, command_line, environment);

    if(!child) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    if(!handles_inherit(parent, child))
    {
        process_destroy(child);
        return SYSCALL_ERROR(DOS64_E_TOO_MANY_OPEN);
    }

    uint64_t file;
    size_t   size;
    int64_t  status = read_program(canonical, child->id, &file, &size);
    uint64_t entry = 0, stack_bytes = 0;

    if(status == 0)
    {
        switch(exec_detect((const uint8_t *)file, size, canonical))
        {
            case EXEC_NATIVE:
                status = load_image(child, (const uint8_t *)file, size, &entry, &stack_bytes);
                break;
            case EXEC_DPMI:
            case EXEC_DOS16:
                status = SYSCALL_ERROR(DOS64_E_NOT_A_PROGRAM);  // Until the VDM and the DPMI host (M12, M13).
                break;
            default:
                status = SYSCALL_ERROR(DOS64_E_BAD_FORMAT);
                break;
        }

        umem_free(file);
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

    // As after a call: 32 bytes of home space for the callee and a return address slot, RSP + 8 aligned to 16.
    uint64_t top = stack + stack_bytes - 40;

    process_set_current(child);

    uint64_t code   = user_run(&child->context, entry, top, (uint64_t)child->pib);
    int      ending = DOS64_ENDED_NORMALLY;

    if(child->context.ending == USER_FAULTED)
        ending = DOS64_ENDED_FAULT;
    else if(child->context.ending == USER_BREAK)
        ending = DOS64_ENDED_CTRL_C;
    else if(child->context.ending == USER_CRITICAL)
        ending = DOS64_ENDED_CRITICAL;
    else if(child->context.ending == USER_NOT_STARTED)
        status = SYSCALL_ERROR(DOS64_E_NO_MEMORY);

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

    if(status != 0) return status;

    uint16_t result = (uint16_t)((code & 0xFF) | (uint16_t)ending << 8);

    if(parent) parent->child_code = result;

    return result;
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