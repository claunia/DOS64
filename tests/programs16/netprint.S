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
 * @file netprint.S
 * @brief Tries DOS's network printer and redirection calls in the VDM (D266), against the M23 scenario's Samba.
 *
 * Lists the redirection list (INT 21h AX=5F02h); connects LPT2: to \\10.0.2.100\printer and Y: to
 * \\10.0.2.100\share (AX=5F03h, with the password Dos64Test! and NET LOGON's user), with user data 1234h for LPT2:;
 * gives LPT2: the setup string <S> and binary mode, and reads them back (AX=5E02h to 5E05h); reads the job mode
 * (AX=5D07h); prints "INT17" on LPT2 through INT 17h and "file<TAB>tab" through a file of LPT2, which its closing
 * prints; prints "P" on PRN through AH=05h, which the program's end prints; reads Y:\LONGFI~1.TXT; and disconnects
 * LPT2: and Y: (AX=5F04h). Each step says what it gave.
 */

    .code16
    .intel_syntax noprefix
    .text
    .globl _start
_start:
    cld
    mov     dx, offset t_list
    call    say
    xor     bp, bp
list:
    mov     ax, 0x5F02
    mov     bx, bp
    mov     si, offset local
    mov     di, offset remote
    int     0x21
    jc      listed
    push    bx
    mov     dx, offset local
    call    sayz
    mov     dx, offset arrow
    call    say
    mov     dx, offset remote
    call    sayz
    mov     dx, offset t_type
    call    say
    pop     ax
    call    hex
    call    crlf
    inc     bp
    jmp     list
listed:
    // LPT2: to the printer share, Y: to the disk share.
    mov     ax, 0x5F03
    mov     bl, 3
    mov     cx, 0x1234
    mov     si, offset n_lpt2
    mov     di, offset n_printer
    int     0x21
    mov     dx, offset t_5f03p
    call    result
    mov     ax, 0x5F03
    mov     bl, 4
    xor     cx, cx
    mov     si, offset n_y
    mov     di, offset n_share
    int     0x21
    mov     dx, offset t_5f03d
    call    result

    // LPT2:'s entry in the list.
    xor     bp, bp
find:
    mov     ax, 0x5F02
    mov     bx, bp
    mov     si, offset local
    mov     di, offset remote
    int     0x21
    jc      found
    cmp     word ptr [local + 2], 0x3254    // "T2"
    jne     next
    mov     word ptr [entry], bp
    mov     word ptr [udata], cx
next:
    inc     bp
    jmp     find
found:
    mov     dx, offset t_entry
    call    say
    mov     ax, word ptr [entry]
    call    hex
    mov     dx, offset t_udata
    call    say
    mov     ax, word ptr [udata]
    call    hex
    call    crlf

    // Its setup string and binary mode.
    mov     ax, 0x5E02
    mov     bx, word ptr [entry]
    mov     cx, 3
    mov     si, offset setup
    int     0x21
    mov     dx, offset t_5e02
    call    result
    mov     ax, 0x5E03
    mov     bx, word ptr [entry]
    mov     di, offset got
    int     0x21
    mov     word ptr [value], cx
    mov     dx, offset t_5e03
    call    say
    mov     ax, word ptr [value]
    call    hex
    call    crlf
    mov     ax, 0x5E04
    mov     bx, word ptr [entry]
    mov     dx, 1
    int     0x21
    mov     ax, 0x5E05
    mov     bx, word ptr [entry]
    int     0x21
    mov     word ptr [value], dx
    mov     dx, offset t_5e05
    call    say
    mov     ax, word ptr [value]
    call    hex
    call    crlf
    mov     ax, 0x5D07
    int     0x21
    mov     byte ptr [value], dl
    mov     byte ptr [value + 1], 0
    mov     dx, offset t_5d07
    call    say
    mov     ax, word ptr [value]
    call    hex
    call    crlf

    // INT 17h on LPT2, then its status.
    mov     si, offset bios
bios_next:
    lodsb
    or      al, al
    jz      bios_done
    mov     ah, 0
    mov     dx, 1
    int     0x17
    jmp     bios_next
bios_done:
    mov     ah, 2
    mov     dx, 1
    int     0x17
    mov     byte ptr [value], ah
    mov     byte ptr [value + 1], 0
    mov     dx, offset t_int17
    call    say
    mov     ax, word ptr [value]
    call    hex
    call    crlf

    // A file of LPT2, a tab in it: closing it prints the job.
    mov     ax, 0x3D01
    mov     dx, offset n_lpt2
    int     0x21
    jc      no_file
    mov     bx, ax
    mov     ah, 0x40
    mov     cx, offset filetext_end
    sub     cx, offset filetext
    mov     dx, offset filetext
    int     0x21
    mov     ah, 0x3E
    int     0x21
no_file:
    // AH=05h on PRN: the program's end prints it.
    mov     ah, 5
    mov     dl, 'P'
    int     0x21
    mov     ah, 5
    mov     dl, 13
    int     0x21
    mov     ah, 5
    mov     dl, 10
    int     0x21

    // A file through Y:.
    mov     ax, 0x3D00
    mov     dx, offset n_file
    int     0x21
    jc      no_read
    mov     bx, ax
    mov     ah, 0x3F
    mov     cx, 18
    mov     dx, offset got
    int     0x21
    mov     cx, ax
    push    bx
    mov     ah, 0x40
    mov     bx, 1
    mov     dx, offset got
    int     0x21
    pop     bx
    mov     ah, 0x3E
    int     0x21
no_read:
    mov     dx, offset t_read
    call    result

    // Disconnects both.
    mov     ax, 0x5F04
    mov     si, offset n_lpt2
    int     0x21
    mov     dx, offset t_5f04p
    call    result
    mov     ax, 0x5F04
    mov     si, offset n_y
    int     0x21
    mov     dx, offset t_5f04d
    call    result
    mov     ax, 0x4C00
    int     0x21

// Writes the label at DX, then "ok", or "error" and AX, from CF.
result:
    pushf
    push    ax
    call    say
    pop     ax
    popf
    jc      failed
    mov     dx, offset t_ok
    jmp     say
failed:
    push    ax
    mov     dx, offset t_err
    call    say
    pop     ax
    call    hex
    jmp     crlf

// Writes the $-ended text at DX.
say:
    mov     ah, 9
    int     0x21
    ret

// Writes the zero-ended text at DX.
sayz:
    mov     si, dx
sayz_next:
    lodsb
    or      al, al
    jz      sayz_done
    mov     dl, al
    mov     ah, 2
    int     0x21
    jmp     sayz_next
sayz_done:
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

t_list:     .ascii "Redirection list:\r\n$"
arrow:      .ascii " = $"
t_type:     .ascii " BX=$"
t_5f03p:    .ascii "5F03 LPT2: $"
t_5f03d:    .ascii "5F03 Y: $"
t_entry:    .ascii "LPT2 entry $"
t_udata:    .ascii " user data $"
t_5e02:     .ascii "5E02: $"
t_5e03:     .ascii "5E03 length $"
t_5e05:     .ascii "5E05 mode $"
t_5d07:     .ascii "5D07 jobs $"
t_int17:    .ascii "INT 17h status $"
t_read:     .ascii "\r\nread Y: $"
t_5f04p:    .ascii "5F04 LPT2: $"
t_5f04d:    .ascii "5F04 Y: $"
t_ok:       .ascii "ok\r\n$"
t_err:      .ascii "error $"
t_crlf:     .ascii "\r\n$"
n_lpt2:     .asciz "LPT2"
n_y:        .asciz "Y:"
n_file:     .asciz "Y:\\LONGFI~1.TXT"
n_printer:  .asciz "\\\\10.0.2.100\\printer"
            .asciz "Dos64Test!"
n_share:    .asciz "\\\\10.0.2.100\\share"
            .asciz "Dos64Test!"
setup:      .ascii "<S>"
bios:       .asciz "INT17\r\n"
filetext:   .ascii "file\ttab\r\n"
filetext_end:
entry:      .word 0
udata:      .word 0
value:      .word 0
local:      .fill 16, 1, 0
remote:     .fill 128, 1, 0
got:        .fill 64, 1, 0