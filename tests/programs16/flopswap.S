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
 * @file flopswap.S
 * @brief A single floppy drive's letters in the VDM (D268).
 *
 *     FLOPSWAP [H]
 *
 * Reads HELLO.TXT through B:, A: and B: again, saying after each what it read and the letter DOS keeps at 0050h:0004h.
 * Each change of letter asks for the other diskette with DOS's line on the VDM's screen. With H, the program's INT 2Fh
 * answers AX=4A00h itself, as a full-screen program would: it says "FLOPSWAP: diskette for B: (was A:)" through the
 * BIOS and returns CX=FFFFh, so that DOS's line does not show.
 */

    .code16
    .intel_syntax noprefix
    .text
    .globl _start
_start:
    cld
    cmp     byte ptr [0x80], 0
    je      reads
    mov     ax, 0x352F
    int     0x21
    mov     word ptr [old], bx
    mov     word ptr [old + 2], es
    mov     ax, 0x252F
    mov     dx, offset handler
    int     0x21
    mov     byte ptr [hooked], 1
reads:
    mov     byte ptr [path], 'B'
    call    readone
    mov     byte ptr [path], 'A'
    call    readone
    mov     byte ptr [path], 'B'
    call    readone
    cmp     byte ptr [hooked], 0
    je      done
    push    ds
    lds     dx, [old]
    mov     ax, 0x252F
    int     0x21
    pop     ds
done:
    mov     ax, 0x4C00
    int     0x21

/* Reads HELLO.TXT through the letter in path and says what it read and the letter at 0050h:0004h. */
readone:
    mov     dx, offset t_read
    call    say
    mov     dx, offset path
    mov     ah, 9
    mov     byte ptr [path + 12], '$'
    int     0x21
    mov     byte ptr [path + 12], 0
    mov     dx, offset t_colon
    call    say
    mov     ax, 0x3D00
    mov     dx, offset path
    int     0x21
    jc      notopen
    mov     bx, ax
    mov     ah, 0x3F
    mov     cx, 23
    mov     dx, offset data
    int     0x21
    mov     ah, 0x3E
    int     0x21
    mov     bx, offset data
show:
    mov     al, [bx]
    cmp     al, 13
    je      shown
    or      al, al
    je      shown
    mov     dl, al
    mov     ah, 2
    int     0x21
    inc     bx
    jmp     show
notopen:
    mov     dx, offset t_cannot
    call    say
shown:
    mov     dx, offset t_now
    call    say
    push    es
    xor     ax, ax
    mov     es, ax
    mov     dl, es:[0x504]
    pop     es
    add     dl, 'A'
    mov     ah, 2
    int     0x21
    mov     dx, offset t_end
    jmp     say

say:
    mov     ah, 9
    int     0x21
    ret

/* INT 2Fh: AX=4A00h is answered here, the rest goes on to the handler before. */
handler:
    cmp     ax, 0x4A00
    je      floppy
    jmp     dword ptr cs:[old]
floppy:
    push    ax
    push    bx
    push    si
    mov     si, offset t_hook
    call    bios
    mov     al, dh
    add     al, 'A'
    call    putc
    mov     si, offset t_was
    call    bios
    mov     al, dl
    add     al, 'A'
    call    putc
    mov     si, offset t_close
    call    bios
    pop     si
    pop     bx
    pop     ax
    mov     cx, 0xFFFF
    iret

/* Writes the string at CS:SI, ended by 0, through the BIOS. */
bios:
    mov     al, cs:[si]
    or      al, al
    je      1f
    call    putc
    inc     si
    jmp     bios
1:
    ret

putc:
    mov     ah, 0x0E
    xor     bx, bx
    int     0x10
    ret

    .data
t_read:   .ascii "FLOPSWAP: $"
t_colon:  .ascii ": $"
t_cannot: .ascii "cannot open$"
t_now:    .ascii ", now $"
t_end:    .ascii ":\r\n$"
t_hook:   .asciz "FLOPSWAP: diskette for "
t_was:    .asciz ": (was "
t_close:  .asciz ":)\r\n"
path:     .asciz "X:\\HELLO.TXT"
data:     .space 24
hooked:   .byte 0
old:      .long 0