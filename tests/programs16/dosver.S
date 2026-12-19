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
 * @file dosver.S
 * @brief Shows the DOS version INT 21h AH=30h tells the program, which SETVER's table may change (D194), and the true
 * version that AX=3306h gives, as "DOS 5.00, true 5.00".
 *
 * Exit code: the major version AH=30h gave.
 */

    .code16
    .text
    .globl _start
_start:
    cld
    mov     $0x3000, %ax
    int     $0x21
    mov     %al, reported_major
    mov     %ah, reported_minor

    mov     $0x3306, %ax
    int     $0x21
    mov     %bl, true_major
    mov     %bh, true_minor

    mov     $prefix, %dx
    call    say
    mov     reported_major, %al
    mov     reported_minor, %ah
    call    version
    mov     $middle, %dx
    call    say
    mov     true_major, %al
    mov     true_minor, %ah
    call    version
    mov     $ending, %dx
    call    say

    mov     reported_major, %al
    mov     $0x4C, %ah
    int     $0x21

// Writes the $-ended text at DX.
say:
    mov     $0x09, %ah
    int     $0x21
    ret

// Writes AL.AH as n.nn.
version:
    push    %ax
    add     $'0', %al
    mov     %al, %dl
    mov     $0x02, %ah
    int     $0x21
    mov     $'.', %dl
    int     $0x21
    pop     %ax
    mov     %ah, %al
    xor     %ah, %ah
    mov     $10, %bl
    div     %bl
    push    %ax
    add     $'0', %al
    mov     %al, %dl
    mov     $0x02, %ah
    int     $0x21
    pop     %ax
    mov     %ah, %dl
    add     $'0', %dl
    mov     $0x02, %ah
    int     $0x21
    ret

prefix:         .ascii "DOS $"
middle:         .ascii ", true $"
ending:         .ascii "\r\n$"
reported_major: .byte 0
reported_minor: .byte 0
true_major:     .byte 0
true_minor:     .byte 0