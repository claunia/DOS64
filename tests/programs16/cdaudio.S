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
 * @file cdaudio.S
 * @brief CDAUDIO [track]: plays a CD's audio through MSCDEX's device driver requests, as DOS games do (D267).
 *
 * Finds the first CD drive (INT 2Fh AX=1500h) and sends it requests through AX=1510h: IOCTL input's audio disk
 * information, each track's information and the Q channel; then PLAY AUDIO of the first five seconds of the track
 * given (track 2 when none is), the Q channel each second, STOP AUDIO, which pauses it, the audio status, RESUME AUDIO,
 * and STOP AUDIO twice, the second forgetting where it was. Each request says the status word the driver gave, 0100h
 * when it is done without an error, 0300h busy with audio playing.
 */

    .code16
    .intel_syntax noprefix
    .text
    .globl _start
_start:
    cld
    // The track asked for: one or two digits.
    mov     si, 0x81
skip:
    lodsb
    cmp     al, ' '
    je      skip
    xor     bx, bx
digits:
    sub     al, '0'
    cmp     al, 9
    ja      digits_done
    mov     ah, 10
    xchg    al, bl
    mul     ah
    add     bl, al
    lodsb
    jmp     digits
digits_done:
    or      bl, bl
    jnz     have_track
    mov     bl, 2
have_track:
    mov     byte ptr [track], bl

    mov     ax, 0x1500
    xor     bx, bx
    int     0x2F
    mov     word ptr [drive], cx
    mov     word ptr [value], bx
    mov     dx, offset t_drives
    call    say
    mov     ax, word ptr [value]
    call    hex
    mov     dx, offset t_first
    call    say
    mov     ax, word ptr [drive]
    call    hex
    call    crlf
    cmp     word ptr [value], 0
    jne     found
    mov     ax, 0x4C01
    int     0x21
found:
    // The disc: its first and last tracks, and the lead-out.
    mov     byte ptr [block], 0x0A
    mov     cx, 7
    call    ioctl_in
    mov     dx, offset t_disc
    call    say
    mov     al, byte ptr [block + 1]
    xor     ah, ah
    call    hex
    mov     dx, offset t_dash
    call    say
    mov     al, byte ptr [block + 2]
    xor     ah, ah
    call    hex
    mov     dx, offset t_lead
    call    say
    mov     ax, word ptr [block + 5]
    call    hex
    mov     ax, word ptr [block + 3]
    call    hex
    call    crlf

    // Each track: where it starts, in Red Book's minutes, seconds and frames, and its control bits.
    mov     al, byte ptr [block + 1]
    mov     byte ptr [current], al
each_track:
    mov     al, byte ptr [current]
    cmp     al, byte ptr [block_last]
    ja      tracks_done
    mov     byte ptr [info], 0x0B
    mov     byte ptr [info + 1], al
    mov     ax, offset info
    mov     word ptr [request + 14], ax
    mov     word ptr [request + 16], ds
    mov     word ptr [request + 18], 7
    mov     byte ptr [request + 2], 3
    call    send
    mov     dx, offset t_track
    call    say
    mov     al, byte ptr [current]
    xor     ah, ah
    call    hex
    mov     dx, offset t_at
    call    say
    mov     ax, word ptr [info + 4]
    call    hex
    mov     ax, word ptr [info + 2]
    call    hex
    mov     dx, offset t_attr
    call    say
    mov     al, byte ptr [info + 6]
    xor     ah, ah
    call    hex
    call    crlf
    // The track asked for is played from its start.
    mov     al, byte ptr [current]
    cmp     al, byte ptr [track]
    jne     next_track
    mov     ax, word ptr [info + 2]
    mov     word ptr [start], ax
    mov     ax, word ptr [info + 4]
    mov     word ptr [start + 2], ax
next_track:
    inc     byte ptr [current]
    jmp     each_track
tracks_done:

    // PLAY AUDIO, in Red Book addressing, five seconds.
    call    clear
    mov     byte ptr [request + 2], 0x84
    mov     byte ptr [request + 13], 1
    mov     ax, word ptr [start]
    mov     word ptr [request + 14], ax
    mov     ax, word ptr [start + 2]
    mov     word ptr [request + 16], ax
    mov     word ptr [request + 18], 5 * 75
    mov     word ptr [request + 20], 0
    call    send_request
    mov     dx, offset t_play
    call    result

    mov     cx, 3
q_loop:
    push    cx
    call    second
    call    q_channel
    pop     cx
    loop    q_loop

    call    stop
    // The audio status: bit 0 of its first word, paused.
    mov     byte ptr [block], 0x0F
    mov     cx, 11
    call    ioctl_in
    mov     dx, offset t_status
    call    say
    mov     ax, word ptr [block + 1]
    call    hex
    call    crlf
    call    second
    call    q_channel

    call    clear
    mov     byte ptr [request + 2], 0x88
    call    send_request
    mov     dx, offset t_resume
    call    result
    call    second
    call    q_channel
    call    stop
    call    stop
    mov     ax, 0x4C00
    int     0x21

// The Q channel: the track, and where it plays on the disc.
q_channel:
    mov     byte ptr [block], 0x0C
    mov     cx, 11
    call    ioctl_in
    mov     dx, offset t_q
    call    say
    mov     al, byte ptr [block + 2]
    xor     ah, ah
    call    hex
    mov     dx, offset t_at
    call    say
    mov     al, byte ptr [block + 8]
    xor     ah, ah
    call    hex
    mov     al, byte ptr [block + 9]
    mov     ah, byte ptr [block + 10]
    xchg    al, ah
    call    hex
    mov     dx, offset t_word
    call    say
    mov     ax, word ptr [request + 3]
    call    hex
    jmp     crlf

stop:
    call    clear
    mov     byte ptr [request + 2], 0x85
    call    send_request
    mov     dx, offset t_stop
    jmp     result

// IOCTL input of the control block at block, CX bytes long.
ioctl_in:
    push    cx
    call    clear
    pop     cx
    mov     byte ptr [request + 2], 3
    mov     ax, offset block
    mov     word ptr [request + 14], ax
    mov     word ptr [request + 16], ds
    mov     word ptr [request + 18], cx
    jmp     send

clear:
    mov     di, offset request
    mov     cx, 26
    xor     al, al
    push    ds
    pop     es
    rep     stosb
    ret

send_request:
send:
    mov     byte ptr [request], 26
    mov     ax, 0x1510
    mov     cx, word ptr [drive]
    push    ds
    pop     es
    mov     bx, offset request
    int     0x2F
    ret

// Writes the label at DX and the request's status word.
result:
    call    say
    mov     ax, word ptr [request + 3]
    call    hex
    jmp     crlf

// Waits a second, with INT 15h AH=86h.
second:
    mov     ah, 0x86
    mov     cx, 0x000F
    mov     dx, 0x4240
    int     0x15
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

t_drives:   .ascii "MSCDEX drives $"
t_first:    .ascii ", first $"
t_disc:     .ascii "tracks $"
t_dash:     .ascii " to $"
t_lead:     .ascii ", lead-out $"
t_track:    .ascii "  track $"
t_at:       .ascii " at $"
t_attr:     .ascii " attributes $"
t_play:     .ascii "play $"
t_q:        .ascii "Q: track $"
t_word:     .ascii ", status $"
t_stop:     .ascii "stop $"
t_status:   .ascii "audio status $"
t_resume:   .ascii "resume $"
t_crlf:     .ascii "\r\n$"
track:      .byte 0
current:    .byte 0
drive:      .word 0
value:      .word 0
start:      .long 0
request:    .fill 26, 1, 0
info:       .fill 7, 1, 0
block:      .fill 11, 1, 0
block_last = block + 2