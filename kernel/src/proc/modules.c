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
 * @file modules.c
 * @brief Program images and the DLLs they import: loading, binding, TLS, starting and stopping.
 *
 * Images are always relocated, since every program shares one address space, and each section gets the protection it
 * asks for, never writable and executable at once. A DLL is looked for in the program's directory, then in \DOS64 on
 * the boot drive, then along the program's PATH, and must carry the DOS64 program header as programs do. Imports are
 * bound by name or ordinal, following forwarders. Thread-local storage works as on Windows, which is what the compiler
 * generates for the target: GS points to a thread block whose word at 58h points to the TLS blocks, one per module that
 * has a TLS directory, at the index the module was given. The C library's threads each get a copy of their own, made by
 * DOS64_SYS_TLS_CREATE, which the library puts at 58h while the thread runs (D276).
 */

#include <base/string.h>

#include "core/kernel.h"
#include "core/log.h"
#include "core/syscall.h"
#include "fs/drives.h"
#include "fs/vfs.h"
#include "mm/kheap.h"
#include "mm/pmm.h"
#include "proc/callback.h"
#include "proc/exec.h"
#include "proc/modules.h"
#include "proc/process.h"
#include "proc/umem.h"

#define STACK_DEFAULT (1ULL << 20)
#define STACK_MINIMUM (64ULL << 10)
#define STACK_MAXIMUM (256ULL << 20)

#define SECTION_HEADER_SIZE 40
#define SECTION_EXECUTE     0x20000000U
#define SECTION_WRITE       0x80000000U

#define MAX_DEPTH   32   ///< Of DLLs importing from DLLs.
#define MAX_MODULES 256  ///< Of a process, and of TLS slots.
#define PATH_BYTES  260

/// Reasons given to entry points and TLS callbacks, as on Windows.
#define REASON_DETACH 0
#define REASON_ATTACH 1

/// The thread block: the fields of a Windows TEB that compilers and runtimes read.
#define THREAD_STACK_BASE  0x08
#define THREAD_STACK_LIMIT 0x10
#define THREAD_SELF        0x30
#define THREAD_TLS_POINTER 0x58
#define THREAD_TLS_ARRAY   0x800  ///< The TLS block pointers, MAX_MODULES of them.

static int64_t load_dll(process *p, const char *name, int depth, module **out);

/** The file name part of a path. */
static const char *file_name(const char *path)
{
    const char *name = path;

    for(const char *c = path; *c; c++)
        if(*c == '\\' || *c == '/' || *c == ':') name = c + 1;

    return name;
}

static module *find_loaded(process *p, const char *name)
{
    for(module *m = p->modules; m; m = m->next)
        if(!base_strcasecmp(m->name, name)) return m;

    return NULL;
}

/** Makes each section's pages as the section asks: never writable and executable at once. Headers are read only. */
static void protect(const module *m, const uint8_t *file)
{
    umem_protect(m->base, m->pages, 0);

    for(uint16_t i = 0; i < m->image.section_count; i++)
    {
        const uint8_t *s               = file + m->image.section_table + (size_t)i * SECTION_HEADER_SIZE;
        uint32_t       virtual_size    = *(const uint32_t *)(s + 8);
        uint32_t       rva             = *(const uint32_t *)(s + 12);
        uint32_t       characteristics = *(const uint32_t *)(s + 36);
        uint64_t       first = rva / PAGE_SIZE, last = (rva + (uint64_t)virtual_size + PAGE_SIZE - 1) / PAGE_SIZE;
        unsigned       flags = characteristics & SECTION_WRITE     ? UMEM_WRITE
                               : characteristics & SECTION_EXECUTE ? UMEM_EXECUTE
                                                                   : 0;

        if(virtual_size && last > first && last <= m->pages)
            umem_protect(m->base + first * PAGE_SIZE, last - first, flags);
    }
}

/** Finds an export of a loaded module, following forwarders into other DLLs. */
static int64_t resolve(process *p, module *from, const char *name, uint16_t hint, uint16_t ordinal, int depth,
                       uint64_t *address)
{
    for(int hops = 0; hops < MAX_DEPTH; hops++)
    {
        uint32_t    rva;
        const char *forwarder;
        pe_status   status =
            pe_find_export(&from->image, (const void *)from->base, name, hint, ordinal, &rva, &forwarder);

        if(status != PE_OK)
        {
            if(name)
                klog("exec", "%s has no %s", from->name, name);
            else
                klog("exec", "%s has no ordinal %u", from->name, ordinal);

            return SYSCALL_ERROR(status == PE_NOT_FOUND ? DOS64_E_PROC_NOT_FOUND : DOS64_E_BAD_FORMAT);
        }

        if(!forwarder)
        {
            *address = from->base + rva;
            return 0;
        }

        // "DLL.name" or "DLL.#ordinal": the DLL's name gets its extension back.
        const char *dot = base_strrchr(forwarder, '.');
        char        dll[64];
        static char target[256];  // Only read before the next hop; loading runs one at a time.

        if(!dot || (size_t)(dot - forwarder) + 5 > sizeof(dll) || base_strlen(dot + 1) >= sizeof(target))
            return SYSCALL_ERROR(DOS64_E_BAD_FORMAT);

        base_memcpy(dll, forwarder, (size_t)(dot - forwarder));
        base_memcpy(dll + (dot - forwarder), ".DLL", 5);
        base_memcpy(target, dot + 1, base_strlen(dot + 1) + 1);

        int64_t result = load_dll(p, dll, depth + 1, &from);

        if(result < 0) return result;

        hint = 0;

        if(target[0] == '#')
        {
            ordinal = 0;
            name    = NULL;

            for(const char *c = target + 1; *c >= '0' && *c <= '9'; c++) ordinal = (uint16_t)(ordinal * 10 + *c - '0');
        }
        else
            name = target;
    }

    return SYSCALL_ERROR(DOS64_E_BAD_FORMAT);
}

/** Fills the import address tables of a laid-out module, loading the DLLs it names. */
static int64_t bind_imports(process *p, module *m, int depth)
{
    pe_import_module imported;
    pe_status        status;

    for(uint32_t i = 0; (status = pe_import_module_at(&m->image, (const void *)m->base, i, &imported)) == PE_OK; i++)
    {
        module *dll;
        int64_t result = load_dll(p, imported.dll, depth + 1, &dll);

        if(result < 0) return result;

        pe_import import;

        for(uint32_t j = 0; (status = pe_import_at(&m->image, (const void *)m->base, &imported, j, &import)) == PE_OK;
            j++)
        {
            uint64_t address;

            result = resolve(p, dll, import.name, import.hint, import.ordinal, depth, &address);

            if(result < 0) return result;

            *(uint64_t *)(m->base + import.slot_rva) = address;
        }

        if(status != PE_END) break;
    }

    return status == PE_END ? 0 : SYSCALL_ERROR(DOS64_E_BAD_FORMAT);
}

/** Gives a module with a TLS directory its index and its TLS block, copied from the template. */
static int64_t setup_tls(process *p, module *m)
{
    pe_tls    tls;
    pe_status status = pe_tls_directory(&m->image, (const void *)m->base, &tls);

    m->tls_index = -1;

    if(status == PE_NOT_FOUND) return 0;

    uint64_t end = m->base + m->pages * PAGE_SIZE;

    if(status != PE_OK || tls.start < m->base || tls.end > end || tls.index_address < m->base ||
       tls.index_address + 4 > end || (tls.callbacks && (tls.callbacks < m->base || tls.callbacks >= end)))
        return SYSCALL_ERROR(DOS64_E_BAD_FORMAT);

    if(p->tls_modules >= MAX_MODULES) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    uint64_t size  = tls.end - tls.start + tls.zero_fill;
    uint64_t block = umem_alloc((size + PAGE_SIZE - 1) / PAGE_SIZE ? (size + PAGE_SIZE - 1) / PAGE_SIZE : 1, p->id,
                                UMEM_WRITE | UMEM_SYSTEM);

    // Whole pages: aligned well beyond anything a section asks for.
    if(!block) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    base_memcpy((void *)block, (const void *)tls.start, tls.end - tls.start);

    // For the copies other threads get, which pack their blocks: as the directory asks, at least 16, at most a page.
    uint32_t alignment = tls.alignment < 16 ? 16 : tls.alignment > PAGE_SIZE ? (uint32_t)PAGE_SIZE : tls.alignment;

    m->tls_index                             = (int32_t)p->tls_modules++;
    m->tls_block                             = block;
    m->tls_template                          = tls.start;
    m->tls_data                              = tls.end - tls.start;
    m->tls_zero_fill                         = tls.zero_fill;
    m->tls_alignment                         = alignment;
    m->tls_callbacks                         = tls.callbacks;
    *(uint32_t *)(uint64_t)tls.index_address = (uint32_t)m->tls_index;

    return 0;
}

/**
 * Lays out an image for @p p and binds it; the module joins the process's list as soon as it is laid out.
 * @p subsystem is 0 for a program or DLL (the PE_FILE_DLL characteristic must match @p dll), or the PE subsystem the
 * image must have, as PE_SUBSYSTEM_SAPPHIRE for a .APP loaded with DOS64_SYS_LOAD_MODULE (D403): then the DLL
 * characteristic is not checked, the entry point is always kept, and the module is not put in the start order.
 */
static int64_t load_image(process *p, const char *path, const uint8_t *file, size_t size, bool dll, int depth,
                          uint16_t subsystem, module **out)
{
    pe_image image;

    if(pe_parse(&image, file, size) != PE_OK) return SYSCALL_ERROR(DOS64_E_BAD_FORMAT);

    if(subsystem)
    {
        if(image.subsystem != subsystem || !image.entry_rva) return SYSCALL_ERROR(DOS64_E_BAD_FORMAT);
    }
    else
    {
        /* A Sapphire .APP/.ACC (subsystem 5341h) is not a program COMMAND.COM runs: only SAPPHIRE.EXE loads it,
         * through DOS64_SYS_LOAD_MODULE (D343). */
        if(image.subsystem == PE_SUBSYSTEM_SAPPHIRE)
        {
            klog("exec", "%s is a Sapphire program; start it with SAPPHIRE", path);
            return SYSCALL_ERROR(DOS64_E_BAD_FORMAT);
        }

        if((!dll && !image.entry_rva) || !(image.characteristics & PE_FILE_DLL) != !dll)
            return SYSCALL_ERROR(DOS64_E_BAD_FORMAT);
    }

    module *m = kzalloc(sizeof(*m));

    if(!m) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    m->pages    = (image.image_size + PAGE_SIZE - 1) / PAGE_SIZE;
    m->base     = umem_alloc(m->pages, p->id, UMEM_WRITE | UMEM_SYSTEM);
    m->dll      = dll;
    m->refcount = 1;

    const char *name = file_name(path);

    base_memcpy(m->name, name, base_strlen(name) < sizeof(m->name) ? base_strlen(name) : sizeof(m->name) - 1);
    base_memcpy(m->path, path, base_strlen(path) < sizeof(m->path) ? base_strlen(path) : sizeof(m->path) - 1);

    if(!m->base)
    {
        kfree(m);
        return SYSCALL_ERROR(DOS64_E_NO_MEMORY);
    }

    // Joins the list now, so that DLLs importing from each other find it.
    m->next       = p->modules;
    p->modules    = m;
    m->image      = image;
    m->image.file = NULL;

    pe_status pe = pe_load(&image, (void *)m->base, m->pages * PAGE_SIZE);

    if(pe == PE_OK) pe = pe_relocate(&image, (void *)m->base, m->base);

    if(pe != PE_OK)
    {
        klog("exec", "cannot lay out %s: %s", name, pe_status_text(pe));
        return SYSCALL_ERROR(pe == PE_NO_RELOCATIONS ? DOS64_E_BAD_FORMAT : DOS64_E_INVALID_DATA);
    }

    int64_t result = bind_imports(p, m, depth);

    if(result == 0) result = setup_tls(p, m);

    if(result < 0) return result;

    protect(m, file);

    if((dll || subsystem) && image.entry_rva) m->entry = m->base + image.entry_rva;

    m->ready = true;

    if(!subsystem)
    {
        // Starts after everything it imports from, which finished loading before it.
        module **link = &p->init_order;

        while(*link) link = &(*link)->init_next;

        *link = m;
    }

    *out = m;

    return 0;
}

/** Tries a directory for a DLL: true, with the full path, when the file is there. */
static bool try_directory(const char *directory, size_t length, const char *name, char *path)
{
    if(!length || length + 1 + base_strlen(name) >= PATH_BYTES) return false;

    base_memcpy(path, directory, length);

    size_t at = length;

    if(path[at - 1] != '\\' && path[at - 1] != '/') path[at++] = '\\';

    base_memcpy(path + at, name, base_strlen(name) + 1);

    fs_entry entry;

    return vfs_lookup(path, &entry) == FS_OK && !(entry.attributes & FS_ATTR_DIRECTORY);
}

/** Looks for a DLL in the program's directory, \DOS64 on the boot drive, then the PATH. */
static bool find_dll(process *p, const char *name, char *path)
{
    const char *program = p->pib->program;

    if(try_directory(program, (size_t)(file_name(program) - program), name, path)) return true;

    int boot = drives_boot();

    if(boot >= 0)
    {
        char system[] = "?:\\DOS64";

        system[0] = (char)('A' + boot);

        if(try_directory(system, sizeof(system) - 1, name, path)) return true;
    }

    for(const char *e = p->pib->environment; e && *e; e += base_strlen(e) + 1)
    {
        if(base_strncasecmp(e, "PATH=", 5)) continue;

        for(const char *d = e + 5; *d;)
        {
            const char *end = d;

            while(*end && *end != ';') end++;

            if(try_directory(d, (size_t)(end - d), name, path)) return true;

            d = *end ? end + 1 : end;
        }
    }

    return false;
}

static int64_t load_dll(process *p, const char *name, int depth, module **out)
{
    module *loaded = find_loaded(p, name);

    if(loaded)
    {
        *out = loaded;
        return 0;
    }

    if(depth > MAX_DEPTH) return SYSCALL_ERROR(DOS64_E_BAD_FORMAT);

    uint32_t count = 0;

    for(module *m = p->modules; m; m = m->next) count++;

    if(count >= MAX_MODULES) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    char *path = kmalloc(PATH_BYTES);

    if(!path) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    if(!find_dll(p, name, path))
    {
        klog("exec", "%s needs %s, which is not there", p->pib->program, name);
        kfree(path);
        return SYSCALL_ERROR(DOS64_E_MODULE_NOT_FOUND);
    }

    uint64_t file;
    size_t   size;
    int64_t  result = exec_read_file(path, p->id, &file, &size);

    if(result == 0)
    {
        if(exec_detect((const uint8_t *)file, size, path) != EXEC_NATIVE)
        {
            klog("exec", "%s is not a DOS64 DLL", path);
            result = SYSCALL_ERROR(DOS64_E_BAD_FORMAT);
        }
        else
            result = load_image(p, path, (const uint8_t *)file, size, true, depth, 0, out);

        umem_free(file);
    }

    kfree(path);

    return result;
}

int64_t modules_load_program(process *p, const uint8_t *file, size_t size, uint64_t *entry, uint64_t *stack_bytes)
{
    module *m;
    int64_t result = load_image(p, p->pib->program, file, size, false, 0, 0, &m);

    if(result < 0) return result;

    uint64_t stack = m->image.stack_reserve;

    *stack_bytes       = stack < STACK_MINIMUM ? STACK_DEFAULT : stack > STACK_MAXIMUM ? STACK_MAXIMUM : stack;
    *entry             = m->base + m->image.entry_rva;
    p->image           = m->base;
    p->pib->image      = (void *)m->base;
    p->pib->image_size = m->image.image_size;

    return 0;
}

/** Runs a module's TLS callbacks and, for a DLL, its entry point. False when the entry point refused or did not return.
 */
static bool notify(process *p, module *m, uint64_t reason, uint64_t stack_top)
{
    bool returned;

    if(m->tls_callbacks)
        for(const uint64_t *callback = (const uint64_t *)m->tls_callbacks; *callback; callback++)
        {
            callback_call_on_stack(p, stack_top, *callback, m->base, reason, 0, &returned);

            if(!returned) return false;
        }

    if(!m->entry) return true;

    int64_t result = callback_call_on_stack(p, stack_top, m->entry, m->base, reason, 0, &returned);

    return returned && (reason != REASON_ATTACH || (uint32_t)result != 0);
}

int64_t modules_start(process *p, uint64_t stack_top)
{
    uint64_t block = umem_alloc(1, p->id, UMEM_WRITE | UMEM_SYSTEM);

    if(!block) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    uint8_t *t = (uint8_t *)block;

    *(uint64_t *)(t + THREAD_STACK_BASE)  = stack_top;
    *(uint64_t *)(t + THREAD_STACK_LIMIT) = p->stack;
    *(uint64_t *)(t + THREAD_SELF)        = block;
    *(uint64_t *)(t + THREAD_TLS_POINTER) = block + THREAD_TLS_ARRAY;

    for(module *m = p->modules; m; m = m->next)
        if(m->tls_index >= 0) ((uint64_t *)(t + THREAD_TLS_ARRAY))[m->tls_index] = m->tls_block;

    p->thread_block = block;
    process_set_current(p);

    for(module *m = p->init_order; m; m = m->init_next)
    {
        if(!notify(p, m, REASON_ATTACH, stack_top))
        {
            klog("exec", "%s did not start", m->name);
            return SYSCALL_ERROR(DOS64_E_DLL_INIT_FAILED);
        }

        m->started = true;
    }

    return 0;
}

void modules_stop(process *p, uint64_t stack_top)
{
    // Backwards: each module before those it imports from.
    module *order[MAX_MODULES];
    int     count = 0;

    for(module *m = p->init_order; m && count < MAX_MODULES; m = m->init_next)
        if(m->started) order[count++] = m;

    while(count--) notify(p, order[count], REASON_DETACH, stack_top);
}

void modules_free(process *p)
{
    while(p->modules)
    {
        module *next = p->modules->next;

        kfree(p->modules);
        p->modules = next;
    }

    p->init_order = NULL;
}

static int64_t sys_find_module(syscall_frame *frame)
{
    process *p       = process_current();
    uint64_t address = SYSCALL_ARG0(frame);

    for(module *m = p ? p->modules : NULL; m; m = m->next)
        if(address >= m->base && address - m->base < m->pages * PAGE_SIZE)
        {
            frame->rdx = m->pages * PAGE_SIZE;
            return (int64_t)m->base;
        }

    return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);
}

/** Where a module's block goes in a copy of the TLS, the first byte free being @p at. */
static uint64_t tls_place(const module *m, uint64_t at)
{
    uint64_t alignment = m->tls_alignment;

    return (at + alignment - 1) & ~(alignment - 1);
}

/**
 * A copy of the program's TLS for another of its threads (D276): the array first, as the thread block has it, then each
 * module's block, made from its template. Pages of the program's own: freed with it, or by DOS64_SYS_TLS_FREE.
 */
static int64_t sys_tls_create(syscall_frame *frame)
{
    (void)frame;

    process *p = process_current();

    if(!p || !p->thread_block) return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);

    uint64_t bytes = MAX_MODULES * sizeof(uint64_t);

    for(module *m = p->modules; m; m = m->next)
        if(m->tls_index >= 0) bytes = tls_place(m, bytes) + m->tls_data + m->tls_zero_fill;

    // Fresh pages are zeroed: the zero fill, and the slots of indexes no module has.
    uint64_t region = umem_alloc((bytes + PAGE_SIZE - 1) / PAGE_SIZE, p->id, UMEM_WRITE);

    if(!region) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    uint64_t *array = (uint64_t *)region;
    uint64_t  at    = MAX_MODULES * sizeof(uint64_t);

    for(module *m = p->modules; m; m = m->next)
        if(m->tls_index >= 0)
        {
            at = tls_place(m, at);
            base_memcpy((void *)(region + at), (const void *)m->tls_template, m->tls_data);
            array[m->tls_index] = region + at;
            at += m->tls_data + m->tls_zero_fill;
        }

    return (int64_t)region;
}

static int64_t sys_tls_free(syscall_frame *frame)
{
    process *p       = process_current();
    uint64_t address = SYSCALL_ARG0(frame);

    if(!p || !umem_pages(address) || umem_owner(address) != p->id ||
       (umem_flags(address) & (UMEM_SYSTEM | UMEM_PHYSICAL)))
        return SYSCALL_ERROR(DOS64_E_INVALID_BLOCK);

    // The copy in use: the thread running would find its variables gone.
    if(p->thread_block && *(const uint64_t *)(p->thread_block + THREAD_TLS_POINTER) == address)
        return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

    umem_free(address);

    return 0;
}

/** Finds a loaded module by its base address. */
static module *find_by_base(process *p, uint64_t base)
{
    for(module *m = p->modules; m; m = m->next)
        if(m->base == base) return m;

    return NULL;
}

/**
 * DOS64_SYS_LOAD_MODULE (D403): maps a PE32+ image of the sapphire subsystem (5341h) into the caller's address space.
 * Returns the image base; RDX holds the entry point. The image size is read from the PE header at the base.
 */
static int64_t sys_load_module(syscall_frame *frame)
{
    process    *p   = process_current();
    const char *path = (const char *)SYSCALL_ARG0(frame);

    if(!p || !path) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    // The path must be readable from the caller's address space.
    uint64_t file;
    size_t   size;

    int64_t result = exec_read_file(path, p->id, &file, &size);

    if(result < 0) return result;

    module *m;

    result = load_image(p, path, (const uint8_t *)file, size, false, 0, PE_SUBSYSTEM_SAPPHIRE, &m);

    umem_free(file);

    if(result < 0) return result;

    frame->rdx = m->entry;

    return (int64_t)m->base;
}

/**
 * DOS64_SYS_UNLOAD_MODULE (D403): drops one reference to a module DOS64_SYS_LOAD_MODULE mapped; when the count reaches
 * zero the image is unmapped and its memory freed.
 */
static int64_t sys_unload_module(syscall_frame *frame)
{
    process *p    = process_current();
    uint64_t base = SYSCALL_ARG0(frame);

    if(!p) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    module *m = find_by_base(p, base);

    if(!m) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if(--m->refcount > 0) return 0;

    // Last reference: take the module out of the process's lists and free its memory.
    module **link = &p->modules;

    while(*link && *link != m) link = &(*link)->next;

    if(*link) *link = m->next;

    link = &p->init_order;

    while(*link && *link != m) link = &(*link)->init_next;

    if(*link) *link = m->init_next;

    if(m->tls_block) umem_free(m->tls_block);

    umem_free(m->base);
    kfree(m);

    return 0;
}

void modules_init(void)
{
    syscall_register(DOS64_SYS_FIND_MODULE, sys_find_module);
    syscall_register(DOS64_SYS_TLS_CREATE, sys_tls_create);
    syscall_register(DOS64_SYS_TLS_FREE, sys_tls_free);
    syscall_register(DOS64_SYS_LOAD_MODULE, sys_load_module);
    syscall_register(DOS64_SYS_UNLOAD_MODULE, sys_unload_module);
}

bool modules_describe(process *p, uint64_t index, dos64_module_info *info)
{
    base_memset(info, 0, sizeof(*info));

    uint64_t dlls = 0;

    for(const module *m = p->modules; m; m = m->next)
        if(m->dll) dlls++;

    // The list holds the most recent first.
    const module *found       = NULL;
    uint64_t      from_newest = index ? dlls - index : 0;

    for(const module *m = p->modules; m && !found; m = m->next)
        if(index == 0 ? !m->dll : m->dll && index <= dlls && from_newest-- == 0) found = m;

    if(!found) return false;

    info->kind    = found->dll ? DOS64_MODULE_DLL : DOS64_MODULE_PROGRAM;
    info->id      = p->id;
    info->address = found->base;
    info->bytes   = found->pages * PAGE_SIZE;
    base_memcpy(info->name, found->name, sizeof(found->name));
    base_memcpy(info->path, found->path, sizeof(found->path));

    return true;
}