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

#include "log.h"

/** Converts a UCS-2 string to ASCII for logging, replacing characters outside ASCII with '?'. */
static const char *ascii(const CHAR16 *text, char *buffer, size_t size)
{
    size_t i = 0;

    for(; text && text[i] && i + 1 < size; i++) buffer[i] = text[i] < 0x80 ? (char)text[i] : '?';

    buffer[i] = '\0';

    return buffer;
}

EFI_STATUS EFIAPI efi_main(EFI_HANDLE image, EFI_SYSTEM_TABLE *system_table)
{
    char vendor[64];

    (void)image;

    log_init(system_table);

    // The firmware reboots the machine if a loader runs longer than five minutes, unless the watchdog is disabled.
    system_table->BootServices->SetWatchdogTimer(0, 0, 0, NULL);

    log_console("DOS64 loader");
    log_info("firmware: %s revision %u.%u, UEFI %u.%u", ascii(system_table->FirmwareVendor, vendor, sizeof(vendor)),
             system_table->FirmwareRevision >> 16, system_table->FirmwareRevision & 0xFFFF,
             system_table->Hdr.Revision >> 16, (system_table->Hdr.Revision & 0xFFFF) / 10);

    return EFI_SUCCESS;
}