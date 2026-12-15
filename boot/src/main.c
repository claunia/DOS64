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

    status = file_read(root, u"\\DOS64.SYS", &kernel_file, &kernel_file_size);

    if(EFI_ERROR(status))
    {
        log_error("cannot read \\DOS64.SYS: %s", efi_status_text(status));
        return fail(status);
    }

    log_info("read \\DOS64.SYS, %llu bytes", (unsigned long long)kernel_file_size);

    status = kernel_load(kernel_file, kernel_file_size, &kernel);
    BS->FreePool(kernel_file);

    if(EFI_ERROR(status)) return fail(status);

    return EFI_SUCCESS;
}