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
 * @file dpminest.S
 * @brief Nested DPMI clients: a 16-bit client that, in protected mode, runs DPMI16.COM, itself a client, with INT 21h
 * AX=4B00h; it checks that the child ended with code 42 and that it is still a client, and exits with code 42.
 *
 * Exit codes: 42 passed; 1 no host; 2 no switch; 3 the EXEC failed; 4 the child's code was wrong; 5 no longer a
 * client.
 */

    .code16
    .text
    .globl _start
_start:
    mov %cs, real_segment
    mov $0x4A00, %ax
    mov $0x1000, %bx
    int $0x21

    mov $0x1687, %ax
    int $0x2F
    test %ax, %ax
    jnz no_host
    mov %di, entry
    mov %es, entry + 2
    mov %si, %bx
    mov $0x4800, %ax
    int $0x21
    jc no_switch
    mov %ax, %es

    xor %ax, %ax
    lcallw *entry
    jc no_switch

    // The EXEC's parameter block names real-mode segments: this program's.
    mov real_segment, %ax
    mov %ax, parameters + 4
    mov %ax, parameters + 8
    mov %ax, parameters + 12
    push %ds
    pop %es
    mov $child, %dx
    mov $parameters, %bx
    mov $0x4B00, %ax
    int $0x21
    jc bad_exec

    mov $0x4D00, %ax
    int $0x21
    cmp $42, %al
    jne bad_code

    mov $0x0400, %ax
    int $0x31
    cmp $0x005A, %ax
    jne not_client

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
bad_exec:
    mov $0x4C03, %ax
    int $0x21
bad_code:
    mov $0x4C04, %ax
    int $0x21
not_client:
    mov $0x4C05, %ax
    int $0x21

    .data
entry:
    .word 0, 0
real_segment:
    .word 0
child:
    .asciz "DPMI16.COM"
// The environment (0, the parent's), then the command tail and the two FCBs, each offset:segment.
parameters:
    .word 0
    .word tail, 0
    .word fcb, 0
    .word fcb, 0
tail:
    .byte 0, 0x0D
fcb:
    .fill 16, 1, 0
passed:
    .ascii "DPMINEST: all passed\r\n$"