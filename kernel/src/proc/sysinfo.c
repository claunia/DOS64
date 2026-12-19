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
 * @file sysinfo.c
 * @brief The system information syscalls MEM uses: memory statistics, the firmware's memory map, the free runs, what
 * is loaded, the blocks of program memory (D045) and the disk buffers.
 *
 * Nothing here keeps state but what the VDM measured for MEM (D110): each list is walked again for every index asked
 * for, which is cheap for the few dozen items there are, and lets a list change between calls without anything to
 * invalidate.
 */

#include <base/format.h>
#include <base/string.h>

#include "block/bcache.h"
#include "block/block.h"
#include "core/drivers.h"
#include "core/kernel.h"
#include "core/syscall.h"
#include "dev/chardev.h"
#include "fs/drives.h"
#include "mm/kheap.h"
#include "mm/pmm.h"
#include "proc/modules.h"
#include "proc/process.h"
#include "proc/syscalls.h"
#include "proc/umem.h"

#define KERNEL_NAME "DOS64.SYS"

static const dos64_memory_region *firmware_map(void)
{ return (const dos64_memory_region *)boot_info->memory_map_virtual; }

/** Whether a region of the firmware's map is RAM the firmware keeps for itself. */
static bool firmware_keeps(uint32_t type)
{ return type == DOS64_MEMORY_RUNTIME_CODE || type == DOS64_MEMORY_RUNTIME_DATA || type == DOS64_MEMORY_ACPI_NVS; }

/** Whether a region of the firmware's map is RAM at all, rather than device memory or a reserved hole. */
static bool is_ram(uint32_t type)
{ return type != DOS64_MEMORY_MMIO && type != DOS64_MEMORY_RESERVED && type != DOS64_MEMORY_PERSISTENT; }

/** Bytes and blocks of program memory @p owner holds, mapped kernel memory left out. */
static uint64_t owned_bytes(uint64_t owner, uint64_t *blocks)
{
    umem_block block;
    uint64_t   bytes = 0;

    *blocks = 0;

    for(uint64_t i = 0; umem_at(i, &block); i++)
    {
        if(block.owner != owner) continue;

        ++*blocks;

        if(!(block.flags & UMEM_PHYSICAL)) bytes += block.pages * PAGE_SIZE;
    }

    return bytes;
}

static int64_t sys_memory_info(syscall_frame *frame)
{
    dos64_memory_info info = {0};

    info.size      = sizeof(info);
    info.page_size = PAGE_SIZE;

    for(uint32_t i = 0; i < boot_info->memory_map_count; i++)
    {
        const dos64_memory_region *r = &firmware_map()[i];

        if(is_ram(r->type)) info.installed += r->pages * PAGE_SIZE;

        if(firmware_keeps(r->type)) info.firmware += r->pages * PAGE_SIZE;
    }

    info.map_regions = boot_info->memory_map_count;
    info.total       = pmm_total_pages() * PAGE_SIZE;
    info.free        = pmm_free_pages() * PAGE_SIZE;
    info.largest_run = pmm_largest_run() * PAGE_SIZE;

    uint64_t base, pages;

    while(pmm_free_run(info.free_runs, &base, &pages)) info.free_runs++;

    info.kernel           = boot_info->kernel_size;
    info.kernel_heap      = kheap_pages() * PAGE_SIZE;
    info.kernel_heap_used = kheap_bytes_in_use();

    const loaded_driver *d;

    for(unsigned i = 0; (d = driver_at(i)) != NULL; i++) info.drivers += d->pages * PAGE_SIZE;

    process *p;

    for(uint64_t i = 0; (p = process_at(i)) != NULL; i++)
    {
        uint64_t blocks, bytes = owned_bytes(p->id, &blocks);

        if(p->resident)
            info.resident += bytes;
        else
            info.programs += bytes;
    }

    uint64_t accounted = info.free + info.kernel + info.kernel_heap + info.drivers + info.programs + info.resident;

    // Whatever no one above holds: page tables, the kernel's stacks, buffers for devices, video surfaces.
    info.system = info.total > accounted ? info.total - accounted : 0;

    return user_write((void *)SYSCALL_ARG0(frame), &info, sizeof(info));
}

static int64_t sys_memory_map(syscall_frame *frame)
{
    uint64_t index = SYSCALL_ARG0(frame);

    if(index >= boot_info->memory_map_count) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    const dos64_memory_region *r     = &firmware_map()[index];
    dos64_memory_range         range = {r->base, r->pages * PAGE_SIZE, r->type};

    return user_write((void *)SYSCALL_ARG1(frame), &range, sizeof(range));
}

static int64_t sys_free_memory(syscall_frame *frame)
{
    uint64_t base, pages;

    if(SYSCALL_ARG0(frame) > UINT32_MAX || !pmm_free_run((uint32_t)SYSCALL_ARG0(frame), &base, &pages))
        return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    dos64_memory_range range = {base, pages * PAGE_SIZE, 0};

    return user_write((void *)SYSCALL_ARG1(frame), &range, sizeof(range));
}

/** The file name of a path, after its last backslash. */
static const char *file_name(const char *path)
{
    const char *name = base_strrchr(path, '\\');

    return name ? name + 1 : path;
}

static void describe_process(const process *p, dos64_module_info *info)
{
    info->kind      = p->resident ? DOS64_MODULE_RESIDENT : DOS64_MODULE_PROGRAM;
    info->flags     = p == process_current() ? DOS64_MODULE_CALLER : 0;
    info->id        = p->id;
    info->parent_id = p->parent ? p->parent->id : 0;
    info->address   = p->image;
    info->bytes     = owned_bytes(p->id, &info->blocks);

    base_snprintf(info->name, sizeof(info->name), "%s", file_name(p->pib->program));
    base_snprintf(info->path, sizeof(info->path), "%s", p->pib->program);
    base_snprintf(info->arguments, sizeof(info->arguments), "%s", p->pib->command_line);
}

/** Fills @p info with module @p index, in the order DOS64_SYS_MODULE_INFO gives them. False past the last. */
static bool module_at(uint64_t index, dos64_module_info *info)
{
    base_memset(info, 0, sizeof(*info));

    // The kernel.
    if(index-- == 0)
    {
        int boot = drives_boot();

        info->kind    = DOS64_MODULE_KERNEL;
        info->address = boot_info->kernel_virtual;
        info->bytes   = boot_info->kernel_size;
        base_snprintf(info->name, sizeof(info->name), KERNEL_NAME);
        base_snprintf(info->path, sizeof(info->path), "%c:\\" KERNEL_NAME, boot >= 0 ? 'A' + boot : 'C');

        return true;
    }

    // The drivers loaded.
    const loaded_driver *d;

    for(unsigned i = 0; (d = driver_at(i)) != NULL; i++)
        if(index-- == 0)
        {
            info->kind    = DOS64_MODULE_DRIVER;
            info->address = d->base;
            info->bytes   = d->pages * PAGE_SIZE;
            base_snprintf(info->name, sizeof(info->name), "%s", d->name);
            base_snprintf(info->path, sizeof(info->path), "%s", d->path);
            base_snprintf(info->arguments, sizeof(info->arguments), "%s", d->arguments);

            return true;
        }

    // The character devices, in the order names are looked up, and the disks.
    const char_device *c;

    for(unsigned i = 0; (c = chardev_at(i)) != NULL; i++)
        if(index-- == 0)
        {
            const loaded_driver *owner = c->driver ? driver_owning(c->driver) : NULL;

            info->kind    = DOS64_MODULE_DEVICE;
            info->address = owner ? owner->base : boot_info->kernel_virtual;
            base_snprintf(info->name, sizeof(info->name), "%s", c->name);
            base_snprintf(info->path, sizeof(info->path), "%s", owner ? owner->name : KERNEL_NAME);

            return true;
        }

    for(uint32_t i = 0; i < block_count(); i++)
    {
        const block_device *b = block_get(i);

        if(!b || b->parent || index-- != 0) continue;

        const loaded_driver *owner = b->driver ? driver_owning(b->driver) : NULL;

        info->kind    = DOS64_MODULE_DEVICE;
        info->flags   = DOS64_MODULE_BLOCK_DEVICE;
        info->address = owner ? owner->base : boot_info->kernel_virtual;
        base_snprintf(info->name, sizeof(info->name), "%s", b->name);
        base_snprintf(info->path, sizeof(info->path), "%s", owner ? owner->name : KERNEL_NAME);

        return true;
    }

    // The programs, resident and running, each with its DLLs.
    process *p;

    for(uint64_t i = 0; (p = process_at(i)) != NULL; i++)
    {
        if(index-- == 0)
        {
            describe_process(p, info);
            return true;
        }

        for(const module *m = p->modules; m; m = m->next)
        {
            if(!m->dll || index-- != 0) continue;

            info->kind    = DOS64_MODULE_DLL;
            info->id      = p->id;
            info->address = m->base;
            info->bytes   = m->pages * PAGE_SIZE;
            base_snprintf(info->name, sizeof(info->name), "%s", m->name);
            base_snprintf(info->path, sizeof(info->path), "%s", m->name);

            return true;
        }
    }

    return false;
}

static int64_t sys_module_info(syscall_frame *frame)
{
    dos64_module_info info;

    if(!module_at(SYSCALL_ARG0(frame), &info)) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    return user_write((void *)SYSCALL_ARG1(frame), &info, sizeof(info));
}

/** What a block of program memory is for, from what its owner keeps track of. */
static uint8_t block_use(const umem_block *block)
{
    if(block->flags & UMEM_PHYSICAL) return DOS64_BLOCK_MAPPED;

    const process *p = block->owner ? process_find(block->owner) : NULL;

    if(!p) return block->flags & UMEM_SYSTEM ? DOS64_BLOCK_SYSTEM : DOS64_BLOCK_DATA;

    if(block->address == p->image) return DOS64_BLOCK_PROGRAM;

    if(block->address == (uint64_t)p->pib) return DOS64_BLOCK_ENVIRONMENT;

    if(block->address == p->stack) return DOS64_BLOCK_STACK;

    for(const module *m = p->modules; m; m = m->next)
        if(m->base == block->address) return m->dll ? DOS64_BLOCK_DLL : DOS64_BLOCK_PROGRAM;

    return block->flags & UMEM_SYSTEM ? DOS64_BLOCK_SYSTEM : DOS64_BLOCK_DATA;
}

static int64_t sys_memory_block(syscall_frame *frame)
{
    umem_block block;

    if(!umem_at(SYSCALL_ARG0(frame), &block)) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    dos64_memory_block out = {
        .address    = block.address,
        .bytes      = block.pages * PAGE_SIZE,
        .owner      = block.owner,
        .use        = block_use(&block),
        .writable   = (block.flags & UMEM_WRITE) != 0,
        .executable = (block.flags & UMEM_EXECUTE) != 0,
    };

    return user_write((void *)SYSCALL_ARG1(frame), &out, sizeof(out));
}

/** Disk @p index: the registered devices that are no partition, in order. */
static block_device *disk_at(uint64_t index)
{
    block_device *device;

    for(uint32_t i = 0; (device = block_get(i)) != NULL; i++)
        if(!device->parent && index-- == 0) return device;

    return NULL;
}

static int64_t sys_buffer_info(syscall_frame *frame)
{
    bcache_usage      usage;
    dos64_buffer_info info = {.size = sizeof(info), .buffers = bcache_size(), .buffer_bytes = BCACHE_SECTOR_MAX};

    bcache_usage_of(NULL, &usage);
    info.held    = usage.held;
    info.dirty   = usage.dirty;
    info.address = usage.address;
    info.hits    = usage.hits;
    info.misses  = usage.misses;
    info.writes  = usage.writes;

    while(disk_at(info.disks)) info.disks++;

    return user_write((void *)SYSCALL_ARG0(frame), &info, sizeof(info));
}

static int64_t sys_buffer_set(syscall_frame *frame)
{
    dos64_buffer_settings settings;
    int64_t               status = user_read(&settings, (const void *)SYSCALL_ARG0(frame), sizeof(settings));

    if(status < 0) return status;

    if(settings.buffers && (settings.buffers < 16 || settings.buffers > BCACHE_MAX_BUFFERS))
        return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if(settings.buffers && !bcache_resize(settings.buffers)) status = SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    if(settings.write_delay != DOS64_BUFFER_KEEP_DELAY) bcache_set_delay(settings.write_delay);

    if(settings.flush_at_exit != DOS64_BUFFER_KEEP_FLAG) bcache_set_flush_at_exit(settings.flush_at_exit != 0);

    settings = (dos64_buffer_settings){.buffers       = bcache_size(),
                                       .buffer_bytes  = BCACHE_SECTOR_MAX,
                                       .write_delay   = bcache_delay(),
                                       .flush_at_exit = bcache_flushes_at_exit()};

    int64_t written = user_write((void *)SYSCALL_ARG0(frame), &settings, sizeof(settings));

    return status < 0 ? status : written;
}

static int64_t sys_buffer_mode(syscall_frame *frame)
{
    block_device *disk = disk_at(SYSCALL_ARG0(frame));
    int64_t       mode = (int64_t)SYSCALL_ARG1(frame);

    if(!disk) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    if(mode != -1 && (mode < DOS64_CACHE_NONE || mode > DOS64_CACHE_WRITE))
        return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    int64_t old = disk->cache_mode;

    if(mode != -1) bcache_set_mode(disk, (uint8_t)mode);

    return old;
}

static int64_t sys_buffer_commit(syscall_frame *frame)
{
    block_status status = SYSCALL_ARG0(frame) & DOS64_BUFFER_EMPTY ? bcache_empty() : bcache_flush(NULL);

    return status == BLOCK_OK ? 0 : SYSCALL_ERROR(DOS64_E_WRITE_FAULT);
}

static int64_t sys_buffer_disk(syscall_frame *frame)
{
    block_device *disk = disk_at(SYSCALL_ARG0(frame));

    if(!disk) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    bcache_usage      usage;
    dos64_buffer_disk out     = {.sector_size = disk->sector_size, .sectors = disk->sectors};
    size_t            letters = 0;

    bcache_usage_of(disk, &usage);
    out.held  = usage.held;
    out.dirty = usage.dirty;
    base_strlcpy(out.name, disk->name, sizeof(out.name));

    for(int i = 0; i < DRIVE_COUNT; i++)
    {
        const drive *d = drives_get(i);

        if(!d || d->kind == DRIVE_SUBST || !d->device) continue;

        const block_device *root = d->device;

        while(root->parent) root = root->parent;

        if(root == disk && letters + 1 < sizeof(out.drives)) out.drives[letters++] = (char)('A' + i);
    }

    return user_write((void *)SYSCALL_ARG1(frame), &out, sizeof(out));
}

/** What the VDM last measured (D110). */
static struct
{
    bool             known;
    dos64_vdm_memory memory;
    dos64_vdm_block  blocks[DOS64_VDM_BLOCKS_MAX];
} vdm;

static int64_t sys_set_vdm_memory(syscall_frame *frame)
{
    dos64_vdm_memory memory;
    const uint64_t   count = SYSCALL_ARG2(frame);
    int64_t          result;

    if(count > DOS64_VDM_BLOCKS_MAX) return SYSCALL_ERROR(DOS64_E_INVALID_DATA);

    if((result = user_read(&memory, (const void *)SYSCALL_ARG0(frame), sizeof(memory))) < 0) return result;

    if(memory.size != sizeof(memory)) return SYSCALL_ERROR(DOS64_E_INVALID_DATA);

    if(count && (result = user_read(vdm.blocks, (const void *)SYSCALL_ARG1(frame), count * sizeof(vdm.blocks[0]))) < 0)
    {
        vdm.known = false;
        return result;
    }

    for(uint64_t i = 0; i < count; i++) vdm.blocks[i].name[sizeof(vdm.blocks[i].name) - 1] = '\0';

    vdm.memory        = memory;
    vdm.memory.blocks = (uint32_t)count;
    vdm.known         = true;
    return 0;
}

static int64_t sys_vdm_memory_info(syscall_frame *frame)
{
    if(!vdm.known) return SYSCALL_ERROR(DOS64_E_NOT_READY);

    return user_write((void *)SYSCALL_ARG0(frame), &vdm.memory, sizeof(vdm.memory));
}

static int64_t sys_vdm_memory_block(syscall_frame *frame)
{
    const uint64_t index = SYSCALL_ARG0(frame);

    if(!vdm.known || index >= vdm.memory.blocks) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    return user_write((void *)SYSCALL_ARG1(frame), &vdm.blocks[index], sizeof(vdm.blocks[0]));
}

void sysinfo_syscalls_init(void)
{
    syscall_register(DOS64_SYS_MEMORY_INFO, sys_memory_info);
    syscall_register(DOS64_SYS_MEMORY_MAP, sys_memory_map);
    syscall_register(DOS64_SYS_FREE_MEMORY, sys_free_memory);
    syscall_register(DOS64_SYS_MODULE_INFO, sys_module_info);
    syscall_register(DOS64_SYS_MEMORY_BLOCK, sys_memory_block);
    syscall_register(DOS64_SYS_BUFFER_INFO, sys_buffer_info);
    syscall_register(DOS64_SYS_BUFFER_DISK, sys_buffer_disk);
    syscall_register(DOS64_SYS_BUFFER_SET, sys_buffer_set);
    syscall_register(DOS64_SYS_BUFFER_MODE, sys_buffer_mode);
    syscall_register(DOS64_SYS_BUFFER_COMMIT, sys_buffer_commit);
    syscall_register(DOS64_SYS_SET_VDM_MEMORY, sys_set_vdm_memory);
    syscall_register(DOS64_SYS_VDM_MEMORY_INFO, sys_vdm_memory_info);
    syscall_register(DOS64_SYS_VDM_MEMORY_BLOCK, sys_vdm_memory_block);
}