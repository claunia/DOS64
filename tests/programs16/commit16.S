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
 * @file commit16.S
 * @brief A DOS program committing a file it keeps open, in the three ways DOS had, each checked by another open.
 *
 * Writes COMMIT16.TMP in the current directory and, while it stays open, opens it again to read its size after each
 * commit: INT 21h AH=68h, the close of a handle duplicated with AH=45h, and writes through a handle opened by AH=6Ch
 * with bit 14 of its mode, which commits after each write. It says "commit16: ok", or "error" and the number of the
 * step that failed: 1 and 2 creating and writing, 3 AH=68h, 4 the size after it and the duplicate, 5 the size after the
 * duplicate's close, 6 and 7 the auto-commit open and its write, 8 the size after that write, 9 deleting the file.
 *
 * Exit code: 0, or 1 after an error.
 */

    .code16
    .intel_syntax noprefix
    .text
    .globl _start
_start:
    cld
    // Created, to read and write, in compatibility mode, in which the same program may open it again.
    mov     byte ptr [step], 1
    mov     ax, 0x6C00
    mov     bx, 0x0002
    xor     cx, cx
    mov     dx, 0x0012
    mov     si, offset name
    int     0x21
    jc      failed
    mov     word ptr [handle], ax
    mov     byte ptr [step], 2
    mov     cx, 4
    call    write
    jc      failed

    // INT 21h AH=68h.
    mov     byte ptr [step], 3
    mov     ah, 0x68
    mov     bx, word ptr [handle]
    int     0x21
    jc      failed
    mov     byte ptr [step], 4
    mov     cx, 4
    call    check_size
    jc      failed

    // A duplicate's close.
    mov     cx, 4
    call    write
    jc      failed
    mov     ah, 0x45
    mov     bx, word ptr [handle]
    int     0x21
    jc      failed
    mov     bx, ax
    mov     ah, 0x3E
    int     0x21
    jc      failed
    mov     byte ptr [step], 5
    mov     cx, 8
    call    check_size
    jc      failed
    mov     ah, 0x3E
    mov     bx, word ptr [handle]
    int     0x21

    // Opened with bit 14: each write commits.
    mov     byte ptr [step], 6
    mov     ax, 0x6C00
    mov     bx, 0x4002
    xor     cx, cx
    mov     dx, 0x0001
    mov     si, offset name
    int     0x21
    jc      failed
    mov     word ptr [handle], ax
    mov     byte ptr [step], 7
    mov     ax, 0x4202
    mov     bx, word ptr [handle]
    xor     cx, cx
    xor     dx, dx
    int     0x21
    jc      failed
    mov     cx, 2
    call    write
    jc      failed
    mov     byte ptr [step], 8
    mov     cx, 10
    call    check_size
    jc      failed
    mov     ah, 0x3E
    mov     bx, word ptr [handle]
    int     0x21

    mov     byte ptr [step], 9
    mov     ah, 0x41
    mov     dx, offset name
    int     0x21
    jc      failed

    mov     ah, 9
    mov     dx, offset ok
    int     0x21
    mov     ax, 0x4C00
    int     0x21
failed:
    mov     ah, 9
    mov     dx, offset error
    int     0x21
    mov     dl, byte ptr [step]
    add     dl, '0'
    mov     ah, 2
    int     0x21
    mov     ah, 9
    mov     dx, offset crlf
    int     0x21
    mov     ax, 0x4C01
    int     0x21

// Writes CX bytes of the data to the file; carry set when it fails or writes fewer.
write:
    mov     ah, 0x40
    mov     bx, word ptr [handle]
    mov     dx, offset data
    push    cx
    int     0x21
    pop     cx
    jc      write_done
    cmp     ax, cx
    je      write_done
    stc
write_done:
    ret

// Opens the file again, to read in compatibility mode, and checks that its size is CX; carry set when it is not.
check_size:
    push    cx
    mov     ax, 0x3D00
    mov     dx, offset name
    int     0x21
    pop     cx
    jc      check_done
    mov     bx, ax
    push    cx
    mov     ax, 0x4202
    xor     cx, cx
    xor     dx, dx
    int     0x21
    pop     cx
    pushf
    push    ax
    mov     ah, 0x3E
    int     0x21
    pop     ax
    popf
    jc      check_done
    cmp     ax, cx
    je      check_done
    stc
check_done:
    ret

name:       .asciz "COMMIT16.TMP"
data:       .ascii "ABCD"
ok:         .ascii "commit16: ok\r\n$"
error:      .ascii "commit16: error $"
crlf:       .ascii "\r\n$"
handle:     .word 0
step:       .byte 0