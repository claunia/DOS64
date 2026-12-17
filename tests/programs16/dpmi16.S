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
 * @file dpmi16.S
 * @brief A 16-bit DPMI client: finds the host, switches to protected mode, prints from there through a reflected
 * INT 21h, checks INT 31h's version and that CLI and STI do not end it, and exits with code 42.
 *
 * Exit codes: 42 when every check passed, 1 without a DPMI host, 2 when the switch failed, 3 for a wrong version.
 */

    .code16
    .text
    .globl _start
_start:
    // A .COM owns all memory: keep 64 KiB, so that the host's private area can be allocated.
    mov $0x4A00, %ax
    mov $0x1000, %bx
    int $0x21

    mov $0x1687, %ax
    int $0x2F
    test %ax, %ax
    jnz no_host
    mov %di, entry
    mov %es, entry + 2

    // The host's private data.
    mov %si, %bx
    mov $0x4800, %ax
    int $0x21
    jc no_switch
    mov %ax, %es

    xor %ax, %ax                // A 16-bit client.
    lcallw *entry
    jc no_switch

    // Protected mode: DS is a selector for the same memory.
    mov $in_protected_mode, %dx
    mov $0x0900, %ax
    int $0x21

    mov $0x0400, %ax
    int $0x31
    cmp $0x0100, %ax
    jne wrong_version

    cli
    sti

    mov $passed, %dx
    mov $0x0900, %ax
    int $0x21
    mov $0x4C2A, %ax
    int $0x21

no_host:
    mov $0x4C01, %ax
    int $0x21
no_switch:
    mov $0x4C02, %ax
    int $0x21
wrong_version:
    mov $0x4C03, %ax
    int $0x21

entry:
    .word 0, 0
in_protected_mode:
    .ascii "DPMI16: in protected mode\r\n$"
passed:
    .ascii "DPMI16: all passed\r\n$"