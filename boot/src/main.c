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

/** Reports a fatal error on the console and serial, waits so it can be read, and returns to the firmware. */
static EFI_STATUS fail(EFI_STATUS status)
{
    log_error("cannot start DOS64 (%s)", efi_status_text(status));
    BS->Stall(10 * 1000 * 1000);

    return status;
}

/// The FCH's SMI control and SMI status 4 registers at four points of the loader (see dos64_boot_info).
static uint32_t smi_probe[8];

/** On an AMD processor, records the FCH's SMI registers as point @p point of smi_probe. */
static void probe_smi(unsigned point)
{
    uint32_t a, b, c, d;

    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(0), "c"(0));

    if(b != 0x68747541 || d != 0x69746E65 || c != 0x444D4163) return;  // "AuthenticAMD"

    smi_probe[2 * point]     = *(volatile uint32_t *)0xFED80298;
    smi_probe[2 * point + 1] = *(volatile uint32_t *)0xFED80290;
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

    probe_smi(0);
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

    status = BS->AllocatePages(AllocateAnyPages, LOADER_MEMORY, PAGES(KERNEL_STACK_SIZE), &stack);

    if(EFI_ERROR(status))
    {
        log_error("no memory for the kernel stack");
        return fail(status);
    }

    memory_area_add(stack, PAGES(KERNEL_STACK_SIZE), DOS64_MEMORY_KERNEL_STACK);

    log_info("leaving the boot services");

    // Set first, for the squares (D077).
    info->flags = config.flags;

    probe_smi(1);
    status = exit_boot_services(&map, info);

    if(EFI_ERROR(status))
    {
        // The console may be gone once ExitBootServices has failed: a grey bar, the log on COM1, and back to the
        // firmware.
        log_mark_failure(info);
        log_boot_services_exited();
        log_error("cannot leave the boot services: %s", efi_status_text(status));
        return status;
    }

    probe_smi(2);
    log_info("boot services left");
    log_mark(info, 0, 0);

    info->memory_map_count   = memory_map_convert(&map, regions, map_capacity);
    info->memory_map_virtual = DIRECT_MAP_BASE + (uint64_t)regions;
    log_mark(info, 0, 1);

    // runtime=off leaves the firmware's runtime services alone, for firmware whose SetVirtualAddressMap fails.
    if(config.no_runtime)
        log_info("runtime services not used (runtime=off)");
    else
        info->uefi_runtime_services_virtual = set_virtual_address_map(&map);

    log_mark(info, 0, 2);
    probe_smi(3);

    for(int i = 0; i < 8; i++) info->smi_probe[i] = smi_probe[i];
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
    log_mark(info, 0, 3);

    enter_kernel(tables.pml4, DIRECT_MAP_BASE + stack + KERNEL_STACK_SIZE, kernel.entry,
                 DIRECT_MAP_BASE + (uint64_t)info);
}