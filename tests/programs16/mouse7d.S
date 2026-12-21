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
 * @file mouse7d.S
 * @brief MS Mouse 6 and 7's later INT 33h functions in the VDM (D272).
 *
 *     MOUSE7D
 *
 * Resets the mouse and shows the sensitivity (AX=001Bh), the profile in use and its name (AX=002Dh BX=FFFFh), and the
 * first step of the profiles in use (AX=002Ch); chooses profile 3 and shows what AX=002Dh answers. Sets an event
 * handler for movement (AX=000Ch) and an alternate handler for movement with Shift (AX=0018h, mask 21h), finds it
 * again (AX=0019h), then for 10 seconds says each second how many times each was called, and where the pointer
 * is. Resets the mouse at the end.
 */

    .code16
    .intel_syntax noprefix
    .text
    .globl _start
_start:
    cld
    xor     ax, ax
    int     0x33
    mov     dx, offset t_sens
    call    say
    mov     ax, 0x1B
    int     0x33
    push    dx
    push    cx
    mov     ax, bx
    call    hex
    call    space
    pop     ax
    call    hex
    call    space
    pop     ax
    call    hex
    call    crlf
    mov     bx, 0xFFFF
    call    profile
    mov     dx, offset t_steps
    call    say
    mov     ax, 0x2C
    int     0x33
    push    bx
    call    hex
    call    space
    pop     ax
    call    hex
    call    space
    dec     ax
    mov     bx, ax
    mov     al, es:[si + bx]
    xor     ah, ah
    call    hex
    call    crlf
    mov     bx, 3
    call    profile
    mov     bx, 9
    call    profile
    mov     ax, 0x0C
    mov     cx, 1
    push    cs
    pop     es
    mov     dx, offset on_main
    int     0x33
    mov     ax, 0x18
    mov     cx, 0x21
    mov     dx, offset on_shift
    int     0x33
    push    ax
    mov     dx, offset t_alt
    call    say
    pop     ax
    call    hex
    call    space
    mov     ax, 0x19
    mov     cx, 0x20
    int     0x33
    push    dx
    push    bx
    mov     ax, cx
    call    hex
    call    space
    pop     ax
    call    hex
    mov     dl, ':'
    mov     ah, 2
    int     0x21
    pop     ax
    call    hex
    call    crlf
    mov     si, 10
count:
    // A second, 18 ticks of the BIOS's count at 0040h:006Ch.
    push    es
    mov     ax, 0x40
    mov     es, ax
    mov     bx, es:[0x6C]
    add     bx, 18
wait:
    sti
    hlt
    mov     ax, es:[0x6C]
    sub     ax, bx
    js      wait
    pop     es
    mov     dx, offset t_moved
    call    say
    mov     ax, [main_calls]
    call    hex
    mov     dx, offset t_shift
    call    say
    mov     ax, [shift_calls]
    call    hex
    mov     dx, offset t_at
    call    say
    mov     ax, 3
    int     0x33
    push    dx
    mov     ax, cx
    call    hex
    call    space
    pop     ax
    call    hex
    call    crlf
    dec     si
    jnz     count
    xor     ax, ax
    int     0x33
    mov     ax, 0x4C00
    int     0x21

/* AX=002Dh with BX: says what it answered, and the profile's name. */
profile:
    push    bx
    mov     dx, offset t_profile
    call    say
    pop     ax
    call    hex
    call    space
    mov     ax, 0x2D
    int     0x33
    push    bx
    call    hex
    call    space
    pop     ax
    push    ax
    call    hex
    call    space
    pop     ax
    mov     cx, 16
name:
    mov     dl, es:[si]
    mov     ah, 2
    int     0x21
    inc     si
    loop    name
    jmp     crlf

// The handlers return with a far return of 16 bits: clang gives retf an operand size prefix, as a 32-bit one.
on_main:
    inc     word ptr cs:[main_calls]
    .byte   0xCB

on_shift:
    inc     word ptr cs:[shift_calls]
    .byte   0xCB

space:
    mov     dl, ' '
    mov     ah, 2
    int     0x21
    ret

say:
    mov     ah, 9
    int     0x21
    ret

crlf:
    mov     dx, offset t_crlf
    jmp     say

// Writes AX in four hexadecimal digits.
hex:
    mov     cx, 4
hex_digit:
    rol     ax, 4
    push    ax
    and     al, 0x0F
    add     al, '0'
    cmp     al, '9'
    jbe     hex_put
    add     al, 7
hex_put:
    mov     dl, al
    push    cx
    mov     ah, 2
    int     0x21
    pop     cx
    pop     ax
    loop    hex_digit
    ret

    .data
t_sens:    .ascii "sensitivity $"
t_steps:   .ascii "profiles status, in use, first step $"
t_profile: .ascii "profile $"
t_alt:     .ascii "alternate set, found $"
t_moved:   .ascii "moved $"
t_shift:   .ascii ", with Shift $"
t_at:      .ascii ", at $"
t_crlf:    .ascii "\r\n$"
main_calls:  .word 0
shift_calls: .word 0