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
 * @file ne2ktest.S
 * @brief Drives the VDM's NE2000 at 300h directly, as a packet driver does: resets the DP8390, reads the card's
 * address from its PROM, sets up the receive ring, and asks with ARP, as 10.0.2.16, for 10.0.2.2, which QEMU answers
 * through the wire, and for 10.0.2.15, DOS64's own address, which DOS64's stack answers inside the computer, polling
 * the ring for the answers. NE2KTEST.VDM, beside it, turns the card on.
 *
 * Exit codes: 42 passed; 1 no card; 5 no answer from 10.0.2.2; 6 no answer from 10.0.2.15.
 */

    .set BASE, 0x300
    .set CR, BASE + 0x00        // Page 0's registers, as written.
    .set PSTART, BASE + 0x01
    .set PSTOP, BASE + 0x02
    .set BNRY, BASE + 0x03
    .set TPSR, BASE + 0x04
    .set TBCR0, BASE + 0x05
    .set TBCR1, BASE + 0x06
    .set ISR, BASE + 0x07
    .set RSAR0, BASE + 0x08
    .set RSAR1, BASE + 0x09
    .set RBCR0, BASE + 0x0A
    .set RBCR1, BASE + 0x0B
    .set RCR, BASE + 0x0C
    .set TCR, BASE + 0x0D
    .set DCR, BASE + 0x0E
    .set IMR, BASE + 0x0F
    .set PAR0, BASE + 0x01      // Page 1's.
    .set CURR, BASE + 0x07
    .set DATA, BASE + 0x10
    .set RESET, BASE + 0x1F

    .set TX_PAGE, 0x40          // The card's memory: 16 KiB from 4000h, a frame to send, then the receive ring.
    .set RX_FIRST, 0x46
    .set RX_STOP, 0x80
    .set FRAME, 60
    .set BUFFER_SIZE, 1514
    .set WAIT_TICKS, 36         // Two seconds of the BIOS's 18.2 a second.

.macro outp port, value
    mov $\port, %dx
    mov $\value, %al
    out %al, %dx
.endm

    .code16
    .text
    .globl _start
_start:
    cld

    // A reset, which sets ISR's RST bit.
    mov $RESET, %dx
    in %dx, %al
    out %al, %dx
    mov $ISR, %dx
    mov $1000, %cx
1:
    in %dx, %al
    test $0x80, %al
    jnz 2f
    loop 1b
    mov $1, %al
    jmp quit
2:
    outp CR, 0x21               // Stopped, page 0, no remote DMA.
    outp DCR, 0x48              // Bytes, normal operation, FIFO at 8.
    outp RBCR0, 0
    outp RBCR1, 0
    outp RCR, 0x04              // Broadcasts too.
    outp TCR, 0x02              // Loopback while setting up.
    outp TPSR, TX_PAGE
    outp PSTART, RX_FIRST
    outp BNRY, RX_FIRST
    outp PSTOP, RX_STOP
    outp ISR, 0xFF
    outp IMR, 0x00              // Polled.

    // The PROM's first 12 bytes: each byte of the address twice.
    xor %ax, %ax
    mov $12, %cx
    mov $prom, %di
    call read_card

    mov $prom, %si
    mov $request + 6, %di
    mov $6, %cx
1:
    lodsb
    stosb
    inc %si
    loop 1b
    mov $request + 6, %si
    mov $request + 22, %di
    mov $6, %cx
    rep movsb

    // Page 1: the address, the ring's current page, and every multicast.
    outp CR, 0x61
    mov $PAR0, %dx
    mov $request + 6, %si
    mov $6, %cx
1:
    lodsb
    out %al, %dx
    inc %dx
    loop 1b
    outp CURR, RX_FIRST + 1
    outp CR, 0x22               // Started, page 0.
    outp TCR, 0x00

    mov $mine, %dx
    call print
    mov $request + 6, %si
    call print_mac

    mov $host, %si
    call ask
    mov $5, %al
    cmpb $0, replied
    je quit

    mov $dos64, %si
    call ask
    mov $6, %al
    cmpb $0, replied
    je quit

    mov $passed, %dx
    call print
    mov $42, %al
quit:
    mov $0x4C, %ah
    int $0x21

/** Reads CX bytes of the card's memory from AX into ES:DI, through remote DMA. */
read_card:
    push %cx
    push %ax
    mov $RSAR0, %dx
    out %al, %dx
    mov %ah, %al
    inc %dx
    out %al, %dx
    mov %cl, %al
    inc %dx
    out %al, %dx
    mov %ch, %al
    inc %dx
    out %al, %dx
    outp CR, 0x0A               // Remote read.
    pop %ax
    pop %cx
    mov $DATA, %dx
    rep insb
    outp ISR, 0x40              // Remote DMA done.
    ret

/** Asks with ARP for the address at DS:SI, and polls the ring for the answer until replied is set or time runs out. */
ask:
    mov $request + 38, %di
    mov $4, %cx
    rep movsb
    movb $0, replied

    // The frame into the card's memory, then out.
    outp RSAR0, 0
    outp RSAR1, TX_PAGE
    outp RBCR0, FRAME
    outp RBCR1, 0
    outp CR, 0x12               // Remote write.
    mov $DATA, %dx
    mov $request, %si
    mov $FRAME, %cx
    rep outsb
    outp ISR, 0x40
    outp TPSR, TX_PAGE
    outp TBCR0, FRAME
    outp TBCR1, 0
    outp CR, 0x26               // Transmit.

    push %es
    mov $0x40, %ax
    mov %ax, %es
    mov %es:0x6C, %ax
    mov %ax, start
    pop %es
1:
    call receive
    cmpb $0, replied
    jne 2f
    push %es
    mov $0x40, %ax
    mov %ax, %es
    mov %es:0x6C, %ax
    pop %es
    sub start, %ax
    cmp $WAIT_TICKS, %ax
    jb 1b
    ret
2:
    mov $answer_text, %dx
    call print
    mov $buffer + 22, %si
    jmp print_mac

/** Takes the frames the ring holds, and sets replied for an ARP reply from the address asked for. */
receive:
    outp CR, 0x62               // Page 1, for CURR.
    mov $CURR, %dx
    in %dx, %al
    mov %al, %bl
    outp CR, 0x22
    cmp next, %bl
    je 3f

    // Each frame begins with 4 bytes: its status, the next frame's page, and its length with them.
    xor %al, %al
    mov next, %ah
    mov %ax, %bx
    mov $4, %cx
    mov $header, %di
    call read_card
    mov header + 2, %cx
    sub $4, %cx
    cmp $BUFFER_SIZE, %cx
    jbe 1f
    mov $BUFFER_SIZE, %cx
1:
    mov %bx, %ax
    add $4, %ax
    mov $buffer, %di
    call read_card

    mov header + 1, %al
    mov %al, next
    dec %al
    cmp $RX_FIRST, %al
    jae 2f
    mov $RX_STOP - 1, %al
2:
    mov $BNRY, %dx
    out %al, %dx

    cmpw $0x0608, buffer + 12   // ARP
    jne receive
    cmpw $0x0200, buffer + 20   // A reply
    jne receive
    mov buffer + 28, %ax
    cmp request + 38, %ax
    jne receive
    mov buffer + 30, %ax
    cmp request + 40, %ax
    jne receive
    movb $1, replied
3:
    ret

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

host:        .byte 10, 0, 2, 2
dos64:       .byte 10, 0, 2, 15
mine:        .ascii "NE2KTEST: this card is $"
answer_text: .ascii "NE2KTEST: answered by $"
passed:      .ascii "NE2KTEST: passed\r\n$"
newline:     .ascii "\r\n$"

// An ARP request, from 10.0.2.16, padded to Ethernet's least.
request:
    .byte 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 0, 0, 0, 0, 0x08, 0x06
    .byte 0x00, 0x01, 0x08, 0x00, 6, 4, 0x00, 0x01
    .byte 0, 0, 0, 0, 0, 0, 10, 0, 2, 16
    .byte 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
    .space FRAME - 42

next:    .byte RX_FIRST + 1
replied: .byte 0
start:   .word 0
header:  .space 4
prom:    .space 12
buffer:  .space BUFFER_SIZE