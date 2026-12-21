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
 * @file sharedos.S
 * @brief SHAREDOS mode: a DOS program opening SHARE.TXT with a sharing mode, reading it and locking a range (D264).
 *
 * Opens SHARE.TXT in the current directory with INT 21h AH=3Dh, AL the mode given in hexadecimal (00 compatibility
 * mode for reading, 40 reading with deny none, 42 reading and writing with deny none), reads 40 bytes and writes
 * them, then locks bytes 0 to 4 with AH=5Ch and says "lock 0-4: ok". A call that fails says "error" and DOS's error
 * in hexadecimal: 20 for a sharing violation, 21 for a lock violation, 53 for a critical error answered Fail.
 *
 * Exit code: 0, or 1 after an error.
 */

    .code16
    .intel_syntax noprefix
    .text
    .globl _start
_start:
    cld
    mov     si, 0x82
    call    hex_in
    mov     al, bl
    mov     ah, 0x3D
    mov     dx, offset name
    int     0x21
    jc      failed
    mov     word ptr [handle], ax
    mov     bx, ax
    mov     ah, 0x3F
    mov     cx, 40
    mov     dx, offset buffer
    int     0x21
    jc      failed
    mov     cx, ax
    mov     ah, 0x40
    mov     bx, 1
    mov     dx, offset buffer
    int     0x21
    mov     ah, 9
    mov     dx, offset locking
    int     0x21
    mov     ax, 0x5C00
    mov     bx, word ptr [handle]
    xor     cx, cx
    xor     dx, dx
    xor     si, si
    mov     di, 5
    int     0x21
    jc      failed
    mov     ah, 9
    mov     dx, offset ok
    int     0x21
    mov     ax, 0x4C00
    int     0x21
failed:
    push    ax
    mov     ah, 9
    mov     dx, offset error
    int     0x21
    pop     ax
    call    hex_out
    mov     ah, 9
    mov     dx, offset crlf
    int     0x21
    mov     ax, 0x4C01
    int     0x21

// Reads hexadecimal digits at SI into BL, to the first that is not one.
hex_in:
    xor     bx, bx
hex_in_next:
    lodsb
    cmp     al, '0'
    jb      hex_in_done
    sub     al, '0'
    cmp     al, 9
    jbe     hex_in_add
    and     al, 0xDF
    sub     al, 7
hex_in_add:
    shl     bl, 4
    or      bl, al
    jmp     hex_in_next
hex_in_done:
    ret

// Writes AL in two hexadecimal digits.
hex_out:
    mov     cl, al
    shr     al, 4
    call    digit
    mov     al, cl
    and     al, 15
digit:
    add     al, '0'
    cmp     al, '9'
    jbe     digit_put
    add     al, 7
digit_put:
    mov     dl, al
    mov     ah, 2
    int     0x21
    ret

name:       .asciz "SHARE.TXT"
locking:    .ascii "\r\nlock 0-4: $"
ok:         .ascii "ok\r\n$"
error:      .ascii "error $"
crlf:       .ascii "\r\n$"
handle:     .word 0
buffer:     .fill 40, 1, 0