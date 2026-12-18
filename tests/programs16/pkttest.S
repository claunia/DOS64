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
 * @file pkttest.S
 * @brief Uses the VDM's packet driver as a DOS TCP/IP stack does: finds it by its signature on INT 60h, asks for
 * ARP's frames with a receiver, gets the card's address, and asks with ARP, as 10.0.2.16, for 10.0.2.2, which QEMU
 * answers through the wire, and for 10.0.2.15, DOS64's own address, which DOS64's stack answers inside the computer.
 * It shows each answer's card address.
 *
 * Exit codes: 42 passed; 1 no packet driver; 2 access_type failed; 3 get_address failed; 4 send_pkt failed; 5 no
 * answer from 10.0.2.2; 6 no answer from 10.0.2.15; 7 release_type failed.
 */

    .set VECTOR, 0x60
    .set BUFFER_SIZE, 1514
    .set WAIT_TICKS, 36         // Two seconds of the BIOS's 18.2 a second.

    .code16
    .text
    .globl _start
_start:
    cld

    // The driver: "PKT DRVR" three bytes into its handler.
    xor %ax, %ax
    mov %ax, %es
    les %es:(VECTOR * 4), %di
    add $3, %di
    mov $signature, %si
    mov $8, %cx
    repe cmpsb
    mov $1, %al
    jne quit

    mov $found, %dx
    call print

    // ARP's frames, to the receiver.
    mov $0x0201, %ax            // access_type, for Ethernet
    mov $0xFFFF, %bx            // of any type
    xor %dl, %dl                // the first card
    mov $arp_type, %si
    mov $2, %cx
    push %cs
    pop %es
    mov $receiver, %di
    int $VECTOR
    mov %ax, handle
    mov $2, %al
    jc quit

    // The card's address, as the frame's source and ARP's sender.
    mov $0x0600, %ax            // get_address
    mov handle, %bx
    mov $request + 6, %di
    mov $6, %cx
    int $VECTOR
    mov $3, %al
    jc quit
    mov $request + 6, %si
    mov $request + 22, %di
    mov $6, %cx
    rep movsb

    mov $mine, %dx
    call print
    mov $request + 6, %si
    call print_mac

    mov $host, %si
    call ask
    jc quit
    mov $5, %al
    cmpb $0, replied
    je quit

    mov $dos64, %si
    call ask
    jc quit
    mov $6, %al
    cmpb $0, replied
    je quit

    mov $0x0300, %ax            // release_type
    mov handle, %bx
    int $VECTOR
    mov $7, %al
    jc quit

    mov $passed, %dx
    call print
    mov $42, %al
quit:
    mov $0x4C, %ah
    int $0x21

/** Asks with ARP for the address at DS:SI, and waits for the answer: CF and AL = 4 when it cannot be sent. */
ask:
    push %si
    mov $request + 38, %di
    mov $4, %cx
    rep movsb
    movb $0, replied

    mov $0x0400, %ax            // send_pkt
    mov $request, %si
    mov $42, %cx                // The driver pads it to 60 bytes.
    int $VECTOR
    pop %si
    mov $4, %al
    jc 3f

    push %es
    mov $0x40, %ax
    mov %ax, %es
    mov %es:0x6C, %bx
1:
    sti
    cmpb $0, replied
    jne 2f
    mov %es:0x6C, %ax
    sub %bx, %ax
    cmp $WAIT_TICKS, %ax
    jb 1b
2:
    pop %es
    cmpb $0, replied
    je 4f
    mov $answer_text, %dx
    call print
    mov $answer, %si
    call print_mac
4:
    clc
3:
    ret

/**
 * The receiver, called from the driver's interrupt: AX = 0 asks for a buffer for CX bytes in ES:DI, AX = 1 says the
 * frame is in DS:SI.
 */
receiver:
    test %ax, %ax
    jnz 1f
    cmp $BUFFER_SIZE, %cx
    ja 2f
    push %cs
    pop %es
    mov $buffer, %di
    lret
2:
    xor %di, %di                // No buffer: the frame is not wanted.
    mov %di, %es
    lret
1:
    // An ARP reply from the address asked for.
    cmpw $0x0200, %cs:buffer + 20
    jne 3f
    mov %cs:buffer + 28, %ax
    cmp %cs:request + 38, %ax
    jne 3f
    mov %cs:buffer + 30, %ax
    cmp %cs:request + 40, %ax
    jne 3f
    mov %cs:buffer + 22, %ax
    mov %ax, %cs:answer
    mov %cs:buffer + 24, %ax
    mov %ax, %cs:answer + 2
    mov %cs:buffer + 26, %ax
    mov %ax, %cs:answer + 4
    movb $1, %cs:replied
3:
    lret

/** Prints the '$'-ended text at DS:DX. */
print:
    mov $0x09, %ah
    int $0x21
    ret

/** Prints the card address at DS:SI, and a new line. */
print_mac:
    mov $6, %cx
1:
    lodsb
    call print_byte
    dec %cx
    jz 2f
    mov $':', %dl
    mov $0x02, %ah
    int $0x21
    jmp 1b
2:
    mov $newline, %dx
    jmp print

/** Prints AL in hexadecimal. */
print_byte:
    push %ax
    shr $4, %al
    call print_digit
    pop %ax
    and $0x0F, %al
print_digit:
    add $'0', %al
    cmp $'9', %al
    jbe 1f
    add $7, %al
1:
    mov %al, %dl
    mov $0x02, %ah
    int $0x21
    ret

signature:   .ascii "PKT DRVR"
arp_type:    .byte 0x08, 0x06
host:        .byte 10, 0, 2, 2
dos64:       .byte 10, 0, 2, 15
found:       .ascii "PKTTEST: packet driver found\r\n$"
mine:        .ascii "PKTTEST: this card is $"
answer_text: .ascii "PKTTEST: answered by $"
passed:      .ascii "PKTTEST: passed\r\n$"
newline:     .ascii "\r\n$"

// An ARP request, from 10.0.2.16.
request:
    .byte 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 0, 0, 0, 0, 0x08, 0x06
    .byte 0x00, 0x01, 0x08, 0x00, 6, 4, 0x00, 0x01
    .byte 0, 0, 0, 0, 0, 0, 10, 0, 2, 16
    .byte 0, 0, 0, 0, 0, 0, 0, 0, 0, 0

handle:  .word 0
replied: .byte 0
answer:  .space 6
buffer:  .space BUFFER_SIZE