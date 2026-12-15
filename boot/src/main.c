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
 * For now this only proves that the toolchain produces a bootable UEFI application: it greets on COM1 and on the
 * UEFI console, then returns to the firmware. The real loader is built here during milestone M1.
 */

#include <efi.h>

/** Writes one byte to the COM1 UART, waiting until the transmitter is ready. */
static void serial_putc(char c)
{
    uint8_t status;

    do __asm__ volatile("inb %1, %0" : "=a"(status) : "Nd"((uint16_t)0x3FD));
    while(!(status & 0x20));

    __asm__ volatile("outb %0, %1" : : "a"((uint8_t)c), "Nd"((uint16_t)0x3F8));
}

static void serial_puts(const char *s)
{
    for(; *s; s++)
    {
        if(*s == '\n') serial_putc('\r');

        serial_putc(*s);
    }
}

EFI_STATUS EFIAPI efi_main(EFI_HANDLE image, EFI_SYSTEM_TABLE *system_table)
{
    (void)image;

    serial_puts("[boot] DOS64 loader: hello\n");
    system_table->ConOut->OutputString(system_table->ConOut, u"DOS64 loader: hello\r\n");

    return EFI_SUCCESS;
}