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
 * @file dpmidos.S
 * @brief A 32-bit DPMI client that uses DOS through INT 21h from protected mode, with its data above the first
 * megabyte, as HX's programs do: the host says it is in protected mode and has the "MS-DOS" vendor API, and translates
 * the calls, copying their data through its transfer buffer: a file created, written and read back in pieces larger
 * than the buffer, found with the DTA in extended memory, renamed and deleted, the current directory, the PSP's
 * selector, an interrupt vector set and got, and a string printed.
 *
 * Exit codes: 42 passed; 1 no host; 2 no switch; 3 not in protected mode for INT 2Fh AX=1686h; 4 no "MS-DOS" vendor
 * API; 5 descriptors or memory; 6 writing; 7 reading back; 8 finding and the DTA; 9 renaming and deleting; 10 the
 * current directory; 11 the PSP; 12 interrupt vectors.
 */

    .set BYTES, 40000          // More than the host's 16 KiB transfer buffer, so that it goes in pieces.
    .set WRITE_AT, 0
    .set READ_AT, 0x10000
    .set NAME_AT, 0x20000
    .set DTA_AT, 0x20100
    .set DIR_AT, 0x20200
    .set TEXT_AT, 0x20400
    .set BLOCK, 0x30000

    .code16
    .text
    .globl _start
_start:
    mov %cs, real_segment
    mov $0x4A00, %ax
    mov $0x1000, %bx
    int $0x21

    mov $0x1687, %ax
    int $0x2F
    test %ax, %ax
    jnz no_host
    mov %di, entry
    mov %es, entry + 2
    mov %si, %bx
    mov $0x4800, %ax
    int $0x21
    jc no_switch
    mov %ax, %es

    mov $1, %ax
    lcallw *entry
    jc no_switch
    mov %es, psp_selector

    // 32-bit code and data over this program, and a flat data segment over the whole address space.
    xor %ax, %ax
    mov $3, %cx
    int $0x31
    jc bad_descriptors
    mov %ax, code32
    mov %ax, jump32 + 2
    add $8, %ax
    mov %ax, data32
    add $8, %ax
    mov %ax, flat
    movzwl real_segment, %edx
    shll $4, %edx
    movl %edx, %esi
    shrl $16, %esi
    mov code32, %bx
    call set_base_limit
    jc bad_descriptors
    mov data32, %bx
    call set_base_limit
    jc bad_descriptors
    mov code32, %bx
    mov $0x40FA, %cx
    mov $0x0009, %ax
    int $0x31
    jc bad_descriptors
    mov data32, %bx
    mov $0x40F2, %cx
    mov $0x0009, %ax
    int $0x31
    jc bad_descriptors
    mov flat, %bx
    xor %cx, %cx
    xor %dx, %dx
    mov $0x0007, %ax
    int $0x31
    jc bad_descriptors
    mov $0xFFFF, %cx
    mov $0xFFFF, %dx
    mov $0x0008, %ax
    int $0x31
    jc bad_descriptors
    mov $0xC0F2, %cx
    mov $0x0009, %ax
    int $0x31
    jc bad_descriptors
    ljmpw *jump32

set_base_limit:
    mov %si, %cx
    mov $0x0007, %ax
    int $0x31
    jc 1f
    push %dx
    xor %cx, %cx
    mov $0xFFFF, %dx
    mov $0x0008, %ax
    int $0x31
    pop %dx
1:  ret

no_host:
    mov $0x4C01, %ax
    int $0x21
no_switch:
    mov $0x4C02, %ax
    int $0x21
bad_descriptors:
    mov $0x4C05, %ax
    int $0x21

    .code32
protected32:
    mov data32, %ax
    mov %ax, %ds
    mov %ax, %ss
    movzwl %sp, %esp
    mov flat, %ax
    mov %ax, %es

    // INT 2Fh AX=1686h: AX 0 in protected mode.
    mov $0x1686, %ax
    int $0x2F
    test %ax, %ax
    jnz bad_mode

    // The "MS-DOS" vendor API: AL 0, and its entry point in ES:EDI.
    mov $0x168A, %ax
    mov $vendor, %esi
    int $0x2F
    test %al, %al
    jnz bad_vendor
    mov flat, %ax
    mov %ax, %es

    // Extended memory for the data, above the first megabyte.
    mov $0x0501, %ax
    mov $BLOCK >> 16, %bx
    xor %cx, %cx
    int $0x31
    jc bad_memory
    shl $16, %ebx
    mov %cx, %bx
    mov %ebx, block
    cmp $0x100000, %ebx
    jb bad_memory

    // A pattern to write, the file's name, and the string to print, all in the block.
    mov block, %edi
    xor %ecx, %ecx
1:  mov %ecx, %eax
    xor %ch, %al
    mov %al, %es:WRITE_AT(%edi, %ecx)
    inc %ecx
    cmp $BYTES, %ecx
    jb 1b
    mov $file_name, %esi
    lea NAME_AT(%edi), %edi
    mov $file_name_end - file_name, %ecx
    rep movsb
    mov block, %edi
    mov $passed, %esi
    lea TEXT_AT(%edi), %edi
    mov $passed_end - passed, %ecx
    rep movsb

    // From here on, DS is the flat segment: every pointer DOS gets is above the first megabyte. EBP holds the block's
    // address, so its operands name DS.
    mov flat, %ax
    mov %ax, %ds
    mov %ss:block, %ebp

    // Create the file and write the pattern to it.
    mov $0x3C00, %ax
    xor %ecx, %ecx
    lea NAME_AT(%ebp), %edx
    int $0x21
    jc bad_write
    mov %ax, %ss:handle
    mov %ax, %bx
    mov $0x4000, %ax
    mov $BYTES, %ecx
    lea WRITE_AT(%ebp), %edx
    int $0x21
    jc bad_write
    cmp $BYTES, %eax
    jne bad_write

    // Back to its start, and read it back elsewhere.
    mov $0x4200, %ax
    mov %ss:handle, %bx
    xor %cx, %cx
    xor %dx, %dx
    int $0x21
    jc bad_read
    mov $0x3F00, %ax
    mov %ss:handle, %bx
    mov $BYTES + 100, %ecx
    lea READ_AT(%ebp), %edx
    int $0x21
    jc bad_read
    cmp $BYTES, %eax
    jne bad_read
    mov $0x3E00, %ax
    mov %ss:handle, %bx
    int $0x21
    lea WRITE_AT(%ebp), %esi
    lea READ_AT(%ebp), %edi
    mov $BYTES, %ecx
    repe cmpsb
    jne bad_read

    // Find it, with the DTA in the block too.
    mov $0x1A00, %ax
    lea DTA_AT(%ebp), %edx
    int $0x21
    mov $0x2F00, %ax
    int $0x21
    mov %es, %ax
    cmp %ss:flat, %ax
    jne bad_find
    lea DTA_AT(%ebp), %eax
    cmp %eax, %ebx
    jne bad_find
    mov %ds, %ax
    mov %ax, %es
    mov $0x4E00, %ax
    xor %ecx, %ecx
    lea NAME_AT(%ebp), %edx
    int $0x21
    jc bad_find
    cmpl $BYTES, %ds:DTA_AT + 0x1A(%ebp)
    jne bad_find
    cmpl $0x4D504444, %ds:DTA_AT + 0x1E(%ebp)    // "DDPM"
    jne bad_find
    mov $0x4F00, %ax
    int $0x21
    jnc bad_find                             // There is no other.

    // Rename it to a name in this program's data, then delete it.
    mov $0x5600, %ax
    lea NAME_AT(%ebp), %edx
    mov %ss, %di
    mov %di, %es
    mov $new_name, %edi
    int $0x21
    jc bad_rename
    mov %ss, %ax
    mov %ax, %ds
    mov $0x4100, %ax
    mov $new_name, %edx
    int $0x21
    jc bad_rename
    mov flat, %ax
    mov %ax, %ds
    mov %ax, %es
    mov $0x4100, %ax
    lea NAME_AT(%ebp), %edx
    int $0x21
    jnc bad_rename                           // It is gone.

    // The current directory, into the block.
    movb $0xFF, %ds:DIR_AT(%ebp)
    mov $0x4700, %ax
    xor %dl, %dl
    lea DIR_AT(%ebp), %esi
    int $0x21
    jc bad_directory
    cmpb $0xFF, %ds:DIR_AT(%ebp)
    je bad_directory

    // The PSP: the selector the switch gave.
    mov $0x6200, %ax
    int $0x21
    cmp %ss:psp_selector, %bx
    jne bad_psp

    // Vector 60h set to a handler here, got back, and called.
    mov %ss, %ax
    mov %ax, %ds
    mov $0x2560, %ax
    push %ds
    mov code32, %dx
    mov %dx, %ds
    mov $handler60, %edx
    int $0x21
    pop %ds
    mov $0x3560, %ax
    int $0x21
    mov %es, %ax
    cmp code32, %ax
    jne bad_vectors
    cmp $handler60, %ebx
    jne bad_vectors
    int $0x60
    cmpb $1, called
    jne bad_vectors

    // Printed from the block.
    mov flat, %ax
    mov %ax, %ds
    mov $0x0900, %ax
    lea TEXT_AT(%ebp), %edx
    int $0x21
    mov $0x4C2A, %ax
    int $0x21

handler60:
    push %ds
    push %eax
    mov %ss:data32, %ax
    mov %ax, %ds
    movb $1, called
    pop %eax
    pop %ds
    iretl

bad_mode:
    mov $0x4C03, %ax
    int $0x21
bad_vendor:
    mov $0x4C04, %ax
    int $0x21
bad_memory:
    mov $0x4C05, %ax
    int $0x21
bad_write:
    mov $0x4C06, %ax
    int $0x21
bad_read:
    mov $0x4C07, %ax
    int $0x21
bad_find:
    mov $0x4C08, %ax
    int $0x21
bad_rename:
    mov $0x4C09, %ax
    int $0x21
bad_directory:
    mov $0x4C0A, %ax
    int $0x21
bad_psp:
    mov $0x4C0B, %ax
    int $0x21
bad_vectors:
    mov $0x4C0C, %ax
    int $0x21

    .data
entry:
    .word 0, 0
jump32:
    .word protected32, 0
real_segment:
    .word 0
code32:
    .word 0
data32:
    .word 0
flat:
    .word 0
psp_selector:
    .word 0
handle:
    .word 0
block:
    .long 0
called:
    .byte 0
vendor:
    .asciz "MS-DOS"
file_name:
    .asciz "DDPMIDOS.TMP"
file_name_end:
new_name:
    .asciz "DDPMIDOS.TM2"
passed:
    .ascii "DPMIDOS: all passed\r\n$"
passed_end: