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
 * @file entry.c
 * @brief Kernel entry point.
 *
 * For now the kernel is a stub: it checks the boot information, reports it on COM1 and halts. The kernel proper is
 * built during milestone M2.
 */

#include <stdarg.h>

#include <base/format.h>
#include <bootinfo.h>

#define COM1 0x3F8

static inline void outb(uint16_t port, uint8_t value) { __asm__ volatile("outb %0, %1" : : "a"(value), "Nd"(port)); }

static inline uint8_t inb(uint16_t port)
{
    uint8_t value;

    __asm__ volatile("inb %1, %0" : "=a"(value) : "Nd"(port));

    return value;
}

static void serial_putc(void *context, char c)
{
    (void)context;

    if(c == '\n') serial_putc(NULL, '\r');

    for(int i = 0; i < 100000 && !(inb(COM1 + 5) & 0x20); i++) __asm__ volatile("pause");

    outb(COM1, (uint8_t)c);
}

static void log(const char *format, ...) __attribute__((format(printf, 1, 2)));

static void log(const char *format, ...)
{
    va_list args;

    va_start(args, format);
    base_format(serial_putc, NULL, "[kernel] ");
    base_vformat(serial_putc, NULL, format, args);
    serial_putc(NULL, '\n');
    va_end(args);
}

static _Noreturn void halt(void)
{
    for(;;) __asm__ volatile("cli; hlt");
}

__attribute__((ms_abi)) _Noreturn void kernel_entry(dos64_boot_info *boot_info)
{
    log("DOS64 kernel stub");

    if(boot_info->magic != DOS64_BOOTINFO_MAGIC || boot_info->version < DOS64_BOOTINFO_VERSION)
    {
        log("invalid boot information (magic %llx, version %u)", (unsigned long long)boot_info->magic,
            boot_info->version);
        halt();
    }

    uint64_t usable = 0;

    const dos64_memory_region *map = (const dos64_memory_region *)boot_info->memory_map_virtual;

    for(uint32_t i = 0; i < boot_info->memory_map_count; i++)
        if(map[i].type == DOS64_MEMORY_USABLE || map[i].type == DOS64_MEMORY_RECLAIMABLE) usable += map[i].pages;

    log("kernel at %p (physical %llx), %u memory regions, %llu MiB usable", (void *)boot_info->kernel_virtual,
        (unsigned long long)boot_info->kernel_physical, boot_info->memory_map_count,
        (unsigned long long)(usable / 256));
    log("framebuffer %ux%u at %llx, ACPI %u at %llx", boot_info->framebuffer.width, boot_info->framebuffer.height,
        (unsigned long long)boot_info->framebuffer.base, boot_info->acpi_version,
        (unsigned long long)boot_info->acpi_rsdp);
    log("halted");

    halt();
}