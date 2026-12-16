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
 * @file main.c
 * @brief DOS64 loader entry point.
 *
 * The loader finds and loads the kernel, collects what the kernel needs to know about the machine, leaves the UEFI
 * boot services and jumps to the kernel. See docs/ARCHITECTURE.md, section 3.
 */

#include <efi.h>

#include "loader.h"
#include "log.h"

EFI_SYSTEM_TABLE  *ST;
EFI_BOOT_SERVICES *BS;
EFI_HANDLE         IMAGE;

/** Converts a UCS-2 string to ASCII for logging, replacing characters outside ASCII with '?'. */
static const char *ascii(const CHAR16 *text, char *buffer, size_t size)
{
    size_t i = 0;

    for(; text && text[i] && i + 1 < size; i++) buffer[i] = text[i] < 0x80 ? (char)text[i] : '?';

    buffer[i] = '\0';

    return buffer;
}

#define KERNEL_STACK_SIZE (64 * 1024)

/**
 * Switches to the kernel's page tables and stack and calls its entry point, following the Microsoft x64 ABI: the
 * argument in RCX, 32 bytes of shadow space, and the stack 16-byte aligned before the call. Never returns.
 */
static _Noreturn void enter_kernel(uint64_t pml4, uint64_t stack_top, uint64_t entry, uint64_t boot_info)
{
    __asm__ volatile("cli\n"
                     "mov %0, %%cr3\n"
                     "mov %1, %%rsp\n"
                     "xor %%ebp, %%ebp\n"
                     "sub $32, %%rsp\n"
                     "call *%2\n"
                     "1: hlt\n"
                     "jmp 1b\n"
                     :
                     : "a"(pml4), "d"(stack_top), "r"(entry), "c"(boot_info)
                     : "memory");
    __builtin_unreachable();
}

/**
 * With log=screen, paints square @p step of a row at the top of the screen, straight into the framebuffer: after the
 * boot services are left nothing else can show how far start-up goes on a machine without a serial port. The kernel
 * paints the squares after these (D077).
 */
static void progress(const dos64_boot_info *info, unsigned step)
{
    const dos64_framebuffer *fb = &info->framebuffer;

    if(!(info->flags & DOS64_BOOT_LOG_SCREEN) || !fb->base || fb->width < 24 * (step + 1) + 8 || fb->height < 24)
        return;

    for(uint32_t y = 4; y < 20; y++)
    {
        uint32_t *row = (uint32_t *)(uintptr_t)(fb->base + (uint64_t)y * fb->pitch);

        for(uint32_t x = 8 + 24 * step; x < 24 + 24 * step; x++) row[x] = 0x00FFFFFF;
    }
}

/** Reports a fatal error on the console and serial, waits so it can be read, and returns to the firmware. */
static EFI_STATUS fail(EFI_STATUS status)
{
    log_error("cannot start DOS64 (%s)", efi_status_text(status));
    BS->Stall(10 * 1000 * 1000);

    return status;
}

EFI_STATUS EFIAPI efi_main(EFI_HANDLE image, EFI_SYSTEM_TABLE *system_table)
{
    char               vendor[64];
    EFI_STATUS         status;
    EFI_FILE_PROTOCOL *root;
    void              *kernel_file;
    UINTN              kernel_file_size;
    loaded_kernel      kernel;
    loader_config      config;

    ST    = system_table;
    BS    = system_table->BootServices;
    IMAGE = image;

    log_init(system_table);

    // The firmware reboots the machine if a loader runs longer than five minutes, unless the watchdog is disabled.
    BS->SetWatchdogTimer(0, 0, 0, NULL);

    log_console("DOS64 loader");
    log_info("firmware: %s revision %u.%u, UEFI %u.%u", ascii(system_table->FirmwareVendor, vendor, sizeof(vendor)),
             system_table->FirmwareRevision >> 16, system_table->FirmwareRevision & 0xFFFF,
             system_table->Hdr.Revision >> 16, (system_table->Hdr.Revision & 0xFFFF) / 10);

    status = file_open_boot_volume(&root);

    if(EFI_ERROR(status))
    {
        log_error("cannot open the boot volume: %s", efi_status_text(status));
        return fail(status);
    }

    config_load(root, &config);
    log_set_verbose(config.flags & DOS64_BOOT_LOG_SCREEN);

    status = file_read(root, u"\\DOS64.SYS", &kernel_file, &kernel_file_size);

    // Not on the volume the loader came from: on another FAT volume, such as the DOS partition beside the EFI System
    // Partition the firmware started the loader from, or on one only DOS64 reads, such as the ISO9660 tree of a CD.
    if(status == EFI_NOT_FOUND)
    {
        EFI_HANDLE source;

        status = volume_read_firmware_file(u"\\DOS64.SYS", &kernel_file, &kernel_file_size, &source);

        if(status == EFI_NOT_FOUND) status = volume_read_file("\\DOS64.SYS", &kernel_file, &kernel_file_size, &source);

        if(!EFI_ERROR(status)) info_set_boot_device(source);
    }

    if(EFI_ERROR(status))
    {
        log_error("cannot read \\DOS64.SYS: %s", efi_status_text(status));
        return fail(status);
    }

    log_info("read \\DOS64.SYS, %llu bytes", (unsigned long long)kernel_file_size);

    status = kernel_load(kernel_file, kernel_file_size, &kernel);
    BS->FreePool(kernel_file);

    if(EFI_ERROR(status)) return fail(status);

    // The map is fetched once here to size the boot information; the final one is taken right before leaving the
    // boot services.
    static const EFI_GUID         gop_guid = EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID;
    efi_memory_map                map      = {0};
    dos64_boot_info              *info     = NULL;
    EFI_GRAPHICS_OUTPUT_PROTOCOL *gop      = NULL;

    status = memory_map_get(&map);

    // Room for the final map, which has a few more descriptors after the loader's own allocations.
    uint32_t map_capacity = (uint32_t)MEMORY_DESCRIPTOR_COUNT(&map) + 64;

    if(!EFI_ERROR(status)) status = info_create(map_capacity, &info);

    if(EFI_ERROR(status))
    {
        log_error("cannot collect the memory map: %s", efi_status_text(status));
        return fail(status);
    }

    if(EFI_ERROR(BS->LocateProtocol(&gop_guid, NULL, (void **)&gop))) gop = NULL;

    if(gop) gop_select_mode(gop, &config);

    info_set_framebuffer(info, gop);

    dos64_memory_region *regions = (dos64_memory_region *)(info + 1);
    uint32_t             count   = memory_map_convert(&map, regions, map_capacity);
    uint64_t             free    = 0;

    for(uint32_t i = 0; i < count; i++)
        if(regions[i].type == DOS64_MEMORY_USABLE || regions[i].type == DOS64_MEMORY_RECLAIMABLE)
            free += regions[i].pages;

    log_info("memory map: %llu descriptors, %u regions, %llu MiB usable",
             (unsigned long long)MEMORY_DESCRIPTOR_COUNT(&map), count, (unsigned long long)(free / 256));

    page_tables tables;

    status = paging_build(&map, &kernel, &info->framebuffer, &tables);

    if(EFI_ERROR(status)) return fail(status);

    EFI_PHYSICAL_ADDRESS stack;

    status = BS->AllocatePages(AllocateAnyPages, LOADER_MEMORY_KERNEL_STACK, PAGES(KERNEL_STACK_SIZE), &stack);

    if(EFI_ERROR(status))
    {
        log_error("no memory for the kernel stack");
        return fail(status);
    }

    log_info("leaving the boot services");

    status = exit_boot_services(&map);

    if(EFI_ERROR(status))
    {
        log_error("cannot leave the boot services: %s", efi_status_text(status));
        return fail(status);
    }

    log_info("boot services left");

    info->flags = config.flags;
    progress(info, 0);

    info->memory_map_count   = memory_map_convert(&map, regions, map_capacity);
    info->memory_map_virtual = DIRECT_MAP_BASE + (uint64_t)regions;
    progress(info, 1);

    // runtime=off leaves the firmware's runtime services alone, for firmware whose SetVirtualAddressMap fails.
    if(config.no_runtime)
        log_info("runtime services not used (runtime=off)");
    else
        info->uefi_runtime_services_virtual = set_virtual_address_map(&map);

    progress(info, 2);
    log_info("final memory map: %u regions", info->memory_map_count);

    info->kernel_physical    = kernel.physical;
    info->kernel_virtual     = kernel.virtual_;
    info->kernel_size        = kernel.size;
    info->stack_physical     = stack;
    info->stack_size         = KERNEL_STACK_SIZE;
    info->direct_map_virtual = DIRECT_MAP_BASE;
    info->direct_map_size    = tables.mapped;
    info->page_tables        = tables.pml4;

    log_info("jumping to the kernel at %llx", (unsigned long long)kernel.entry);
    progress(info, 3);

    enter_kernel(tables.pml4, DIRECT_MAP_BASE + stack + KERNEL_STACK_SIZE, kernel.entry,
                 DIRECT_MAP_BASE + (uint64_t)info);
}