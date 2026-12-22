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
 * @file joyport.S
 * @brief The game port as a DOS program sees it in the VDM: port 201h and INT 15h AH=84h (D349).
 *
 *     JOYPORT [L | F]
 *
 * Reads port 201h, then writes it to start the axes' timers and counts, for each of the four axes, the reads its bit
 * stays set, at most 2000h: a joystick's axis drops after a count that grows with its position, and one that is not
 * there never drops. Then asks INT 15h AH=84h for the buttons (DX=0) and the positions (DX=1), with the carry flag.
 * With L, does it again every quarter of a second until a key is pressed. With F, writes to C:\JOYPORT.TXT instead
 * of standard output, as the VDM does not take the shell's redirection of a DOS program's output.
 *
 *     PORT=F0 COUNTS=0123 0123 2000 2000
 *     BUTTONS: CF=0 AL=F0
 *     POSITIONS: CF=0 AX=0080 BX=0080 CX=0000 DX=0000
 */

    .code16
    .intel_syntax noprefix
    .text
    .globl _start
_start:
    cld
    mov     byte ptr [looping], 0
    mov     al, [0x82]
    and     al, 0xDF
    cmp     al, 'L'
    jne     not_loop
    mov     byte ptr [looping], 1
    jmp     once
not_loop:
    cmp     al, 'F'
    jne     once
    mov     ah, 0x3C                // Create C:\JOYPORT.TXT.
    xor     cx, cx
    mov     dx, offset t_file
    int     0x21
    jc      once
    mov     [handle], ax
once:
    call    report
    cmp     byte ptr [looping], 0
    je      done
    mov     ah, 0x0B                // A key pressed?
    int     0x21
    or      al, al
    jnz     key
    mov     ah, 0x86                // Wait 250 ms: CX:DX microseconds.
    mov     cx, 3
    mov     dx, 0xD090
    int     0x15
    jmp     once
key:
    mov     ah, 0x08
    int     0x21
done:
    mov     bx, [handle]
    cmp     bx, 1
    je      exit
    mov     ah, 0x3E
    int     0x21
exit:
    mov     ax, 0x4C00
    int     0x21

// One line of each: the port, the buttons, the positions.
report:
    mov     dx, offset t_port
    call    say
    mov     dx, 0x201
    in      al, dx
    xor     ah, ah
    call    hex2
    mov     dx, offset t_counts
    call    say

    mov     word ptr [counts], 0
    mov     word ptr [counts + 2], 0
    mov     word ptr [counts + 4], 0
    mov     word ptr [counts + 6], 0
    mov     dx, 0x201
    cli
    out     dx, al
    mov     cx, 0x2000
count:
    in      al, dx
    test    al, 1
    jz      count1
    inc     word ptr [counts]
count1:
    test    al, 2
    jz      count2
    inc     word ptr [counts + 2]
count2:
    test    al, 4
    jz      count3
    inc     word ptr [counts + 4]
count3:
    test    al, 8
    jz      count4
    inc     word ptr [counts + 6]
count4:
    test    al, 0x0F
    jz      counted
    loop    count
counted:
    sti
    mov     si, offset counts
    mov     bx, 4
show_count:
    lodsw
    push    si
    push    bx
    call    hex
    call    space
    pop     bx
    pop     si
    dec     bx
    jnz     show_count
    call    crlf

    mov     dx, offset t_buttons
    call    say
    mov     ah, 0x84
    xor     dx, dx
    int     0x15
    call    carry
    push    ax
    mov     dx, offset t_al
    call    say
    pop     ax
    xor     ah, ah
    call    hex2
    call    crlf

    mov     dx, offset t_positions
    call    say
    mov     ah, 0x84
    mov     dx, 1
    int     0x15
    push    dx
    push    cx
    push    bx
    push    ax
    call    carry
    mov     dx, offset t_ax
    call    say
    pop     ax
    call    hex
    mov     dx, offset t_bx
    call    say
    pop     ax
    call    hex
    mov     dx, offset t_cx
    call    say
    pop     ax
    call    hex
    mov     dx, offset t_dx
    call    say
    pop     ax
    call    hex
    jmp     crlf

// Writes "CF=0 " or "CF=1 " for the carry flag, keeping AX.
carry:
    push    ax
    mov     dx, offset t_cf0
    jnc     carry_say
    mov     dx, offset t_cf1
carry_say:
    call    say
    pop     ax
    ret

space:
    mov     dl, ' '
    jmp     put

// Writes the character in DL to the output, keeping the other registers.
put:
    push    ax
    push    bx
    push    cx
    push    dx
    mov     [character], dl
    mov     ah, 0x40
    mov     bx, [handle]
    mov     cx, 1
    mov     dx, offset character
    int     0x21
    pop     dx
    pop     cx
    pop     bx
    pop     ax
    ret

// Writes the string at DX, up to its $.
say:
    push    si
    mov     si, dx
say_next:
    lodsb
    cmp     al, '$'
    je      said
    mov     dl, al
    call    put
    jmp     say_next
said:
    pop     si
    ret

crlf:
    mov     dx, offset t_crlf
    jmp     say

// Writes AL in two hexadecimal digits.
hex2:
    mov     cx, 2
    rol     ax, 8
    jmp     hex_digit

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
    call    put
    pop     ax
    loop    hex_digit
    ret

t_port:      .ascii "PORT=$"
t_counts:    .ascii " COUNTS=$"
t_buttons:   .ascii "BUTTONS: $"
t_positions: .ascii "POSITIONS: $"
t_cf0:       .ascii "CF=0$"
t_cf1:       .ascii "CF=1$"
t_al:        .ascii " AL=$"
t_ax:        .ascii " AX=$"
t_bx:        .ascii " BX=$"
t_cx:        .ascii " CX=$"
t_dx:        .ascii " DX=$"
t_crlf:      .ascii "\r\n$"
t_file:      .asciz "C:\\JOYPORT.TXT"

looping:     .byte 0
character:   .byte 0
    .balign 2
handle:      .word 1
    .balign 2
counts:      .word 0, 0, 0, 0