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
 * @file format_common.c
 * @brief What formatting FAT and exFAT volumes shares.
 */

#include <base/string.h>

#include "format_common.h"

static const uint8_t boot_program[] = {
    0xFA,              // cli
    0x31, 0xC0,        // xor ax, ax
    0x8E, 0xD8,        // mov ds, ax
    0x8E, 0xD0,        // mov ss, ax
    0xBC, 0x00, 0x7C,  // mov sp, 0x7C00
    0xFB,              // sti
    0xBE, 0x00, 0x00,  // mov si, message (patched)
    0xBB, 0x07, 0x00,  // mov bx, 7
    0xAC,              // next: lodsb
    0x84, 0xC0,        // test al, al
    0x74, 0x06,        // jz wait
    0xB4, 0x0E,        // mov ah, 0x0E
    0xCD, 0x10,        // int 0x10
    0xEB, 0xF5,        // jmp next
    0x31, 0xC0,        // wait: xor ax, ax
    0xCD, 0x16,        // int 0x16
    0xCD, 0x19,        // int 0x19
    0xEB, 0xFE,        // jmp $
};

static const char boot_message[] = "\r\nThis disk does not start on a BIOS computer. DOS64 starts from UEFI firmware."
                                   "\r\nPress any key to restart.\r\n";

size_t fs_boot_program(uint8_t *code, uint32_t offset)
{
    uint32_t message = 0x7C00 + offset + (uint32_t)sizeof(boot_program);

    base_memcpy(code, boot_program, sizeof(boot_program));
    code[12] = (uint8_t)message;
    code[13] = (uint8_t)(message >> 8);
    base_memcpy(code + sizeof(boot_program), boot_message, sizeof(boot_message));

    return sizeof(boot_program) + sizeof(boot_message);
}

uint32_t fs_serial_from_time(const fs_device *device)
{
    fs_time t = {2026, 1, 1, 0, 0, 0, 0};

    if(device->now) device->now(&t);

    uint32_t low  = (uint32_t)(t.month << 8 | t.day) + (uint32_t)(t.second << 8 | t.hundredths);
    uint32_t high = (uint32_t)(t.hour << 8 | t.minute) + t.year;

    return (high & 0xFFFF) << 16 | (low & 0xFFFF);
}