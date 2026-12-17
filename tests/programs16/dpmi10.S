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
 * @file dpmi10.S
 * @brief A 32-bit DPMI client that uses the DPMI 1.0 services the host offers: the version, capabilities, multiple
 * descriptors, linear memory blocks at an address of its choosing, their size and memory information, resized with
 * its descriptors following, page attributes, an exception handler returning from DPMI 1.0's expanded frame, the
 * coprocessor's status, shared memory and its serialization, a resident service provider, the VESA linear framebuffer
 * mapped and filled, XMS memory locked and mapped, and ends as a resident one, through 0C01h.
 *
 * Exit codes: 42 passed; 1 no host; 2 no switch; 4 descriptors; 5 capabilities; 6 multiple descriptors; 7 linear
 * blocks; 8 block size and base; 9 page attributes; 10 resize; 11 expanded exception frame; 12 coprocessor; 13 shared
 * memory; 14 serialization; 15 resident service provider; 16 the linear framebuffer; 17 XMS memory; 18 a version other
 * than 1.0; 19 memory information.
 */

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
    cmp $0x0100, %dx
    jne bad_version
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

    // 32-bit code and data over this program, and one more for the linear block.
    xor %ax, %ax
    mov $3, %cx
    int $0x31
    jc bad_descriptors
    mov %ax, code32
    mov %ax, jump32 + 2
    add $8, %ax
    mov %ax, data32
    add $8, %ax
    mov %ax, block_selector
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
    mov $0x4C04, %ax
    int $0x21
bad_version:
    mov $0x4C12, %ax
    int $0x21

    .code32
protected32:
    mov data32, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %ss
    movzwl %sp, %esp

    // Version 1.0 in INT 31h too, and a 32-bit host.
    mov $0x0400, %ax
    int $0x31
    cmp $0x0100, %ax
    jne bad_version32
    test $1, %bl
    jz bad_version32

    // Capabilities: version 1.0, named DOS64.
    mov $0x0401, %ax
    mov $capabilities, %edi
    int $0x31
    jc bad_capabilities
    cmpw $0x0001, capabilities
    jne bad_capabilities
    cmpl $0x36534F44, capabilities + 2       // "DOS6"
    jne bad_capabilities

    // Multiple descriptors: the block selector set through 000Fh, read back through 000Eh.
    mov block_selector, %ax
    mov %ax, set_list
    mov %ax, get_list
    mov $0x000F, %ax
    mov $1, %cx
    mov $set_list, %edi
    int $0x31
    jc bad_multiple
    mov $0x000E, %ax
    mov $1, %cx
    mov $get_list, %edi
    int $0x31
    jc bad_multiple
    mov get_list + 2, %eax
    cmp set_list + 2, %eax
    jne bad_multiple
    mov get_list + 6, %eax
    cmp set_list + 6, %eax
    jne bad_multiple

    // A linear block at 50000000h, and one anywhere.
    mov $0x0504, %ax
    mov $0x50000000, %ebx
    mov $0x3000, %ecx
    mov $1, %edx
    int $0x31
    jc bad_linear
    cmp $0x50000000, %ebx
    jne bad_linear
    mov %esi, fixed_handle
    mov $0x0504, %ax
    xor %ebx, %ebx
    mov $0x1000, %ecx
    mov $1, %edx
    int $0x31
    jc bad_linear
    test %ebx, %ebx
    jz bad_linear
    cmp $0x50000000, %ebx
    je bad_linear

    // Its size and base.
    mov fixed_handle, %edi
    mov %edi, %esi
    shr $16, %esi
    mov $0x050A, %ax
    int $0x31
    jc bad_size
    cmp $0x5000, %bx
    jne bad_size
    test %cx, %cx
    jnz bad_size
    cmp $0x3000, %di
    jne bad_size

    // Memory information: at least the two blocks allocated, in 4 KiB units.
    mov $0x050B, %ax
    mov $capabilities, %edi
    int $0x31
    jc bad_information
    cmpl $0x4000, capabilities + 0x14
    jb bad_information
    cmpl $4096, capabilities + 0x2C
    jne bad_information

    // Page attributes: three committed, writable pages.
    mov $0x0506, %ax
    mov fixed_handle, %esi
    xor %ebx, %ebx
    mov $3, %ecx
    mov $attributes, %edx
    int $0x31
    jc bad_attributes
    cmpw $0x0009, attributes
    jne bad_attributes
    cmpw $0x0009, attributes + 4
    jne bad_attributes

    // A selector over the block, a mark written through it; the block resized with the selector following it.
    mov $0x0007, %ax
    mov block_selector, %bx
    mov $0x5000, %cx
    xor %dx, %dx
    int $0x31
    jc bad_resize
    mov block_selector, %ax
    mov %ax, %fs
    movl $0x600DCAFE, %fs:0x10
    xor %ax, %ax
    mov %ax, %fs
    mov block_selector, %ax
    mov %ax, resize_list
    mov $0x0505, %ax
    mov fixed_handle, %esi
    mov $0x10000, %ecx
    mov $3, %edx
    mov $resize_list, %ebx
    mov $1, %edi
    int $0x31
    jc bad_resize
    mov %ebx, new_base
    mov block_selector, %bx
    mov $0x0006, %ax
    int $0x31
    jc bad_resize
    shl $16, %ecx
    mov %dx, %cx
    cmp new_base, %ecx
    jne bad_resize
    mov block_selector, %ax
    mov %ax, %fs
    cmpl $0x600DCAFE, %fs:0x10
    jne bad_resize
    xor %ax, %ax
    mov %ax, %fs

    // A divide error handled through 0212h, returning from the expanded frame.
    mov $0x0212, %ax
    mov $0, %bl
    mov %cs, %cx
    mov $handler_divide, %edx
    int $0x31
    jc bad_expanded
    xor %ecx, %ecx
    mov $1, %eax
    xor %edx, %edx
    div %ecx
    cmpb $1, divided
    jne bad_expanded

    // The coprocessor: a 486's.
    mov $0x0E00, %ax
    int $0x31
    jc bad_coprocessor
    and $0xF0, %al
    cmp $0x40, %al
    jne bad_coprocessor

    // Shared memory: the same named block twice, its first paragraph zeroed; serialized, released, freed.
    mov data32, %ax
    mov %ax, data_selector_for_name
    mov $0x0D00, %ax
    mov $share_request, %edi
    int $0x31
    jc bad_shared
    mov share_request + 8, %eax
    mov %eax, first_share
    mov share_request + 12, %eax
    mov %eax, share_linear
    cmpl $0x2000, share_request + 4
    jne bad_shared
    mov $0x0D00, %ax
    mov $share_request, %edi
    int $0x31
    jc bad_shared
    mov share_request + 12, %eax
    cmp share_linear, %eax
    jne bad_shared
    mov $0x0007, %ax
    mov block_selector, %bx
    mov share_linear + 2, %cx
    mov share_linear, %dx
    int $0x31
    jc bad_shared
    mov block_selector, %ax
    mov %ax, %fs
    cmpl $0, %fs:0
    jne bad_shared
    cmpl $0, %fs:12
    jne bad_shared
    xor %ax, %ax
    mov %ax, %fs
    mov first_share, %edi
    mov %edi, %esi
    shr $16, %esi
    mov $0x0D02, %ax
    xor %dx, %dx
    int $0x31
    jc bad_serialization
    mov $0x0D03, %ax
    xor %dx, %dx
    int $0x31
    jc bad_serialization
    mov $0x0D03, %ax
    xor %dx, %dx
    int $0x31
    jnc bad_serialization
    cmp $0x8002, %ax
    jne bad_serialization
    mov $0x0D01, %ax
    int $0x31
    jc bad_shared
    mov share_request + 8, %edi
    mov %edi, %esi
    shr $16, %esi
    mov $0x0D01, %ax
    int $0x31
    jc bad_shared

    // The linear framebuffer: mode 101h's address from VBE, mapped with 0800h, the mode set with it, the screen
    // filled with REP STOSB and a byte read back, then text mode again.
    mov $0x0100, %ax
    mov $16, %bx
    int $0x31
    jc bad_framebuffer
    mov %dx, info_selector
    mov %ax, vbe_call + 34
    movl $0x4F01, vbe_call + 28
    movl $0x0101, vbe_call + 24
    movl $0, vbe_call + 0
    mov $0x0300, %ax
    mov $0x10, %bx
    xor %cx, %cx
    mov $vbe_call, %edi
    int $0x31
    jc bad_framebuffer
    cmpw $0x004F, vbe_call + 28
    jne bad_framebuffer
    mov info_selector, %ax
    mov %ax, %fs
    mov %fs:0x28, %eax
    xor %bx, %bx
    mov %bx, %fs
    mov %eax, framebuffer
    mov %eax, %ebx
    shr $16, %ebx
    mov %ax, %cx
    mov $0x0004, %si
    mov $0xB000, %di
    mov $0x0800, %ax
    int $0x31
    jc bad_framebuffer
    mov %bx, %si
    mov %cx, %dx
    mov block_selector, %bx
    mov %si, %cx
    mov $0x0007, %ax
    int $0x31
    jc bad_framebuffer
    mov $0x0004, %cx
    mov $0xAFFF, %dx
    mov $0x0008, %ax
    int $0x31
    jc bad_framebuffer
    movl $0x4F02, vbe_call + 28
    movl $0x4101, vbe_call + 16
    mov $0x0300, %ax
    mov $0x10, %bx
    xor %cx, %cx
    mov $vbe_call, %edi
    int $0x31
    jc bad_framebuffer
    cmpw $0x004F, vbe_call + 28
    jne bad_framebuffer
    mov block_selector, %ax
    mov %ax, %es
    xor %edi, %edi
    mov $0x4B000, %ecx
    mov $0x2A, %al
    cld
    rep stosb
    cmpb $0x2A, %es:0x1000
    jne bad_framebuffer
    mov data32, %ax
    mov %ax, %es
    mov $0x0003, %ax
    int $0x10
    mov $0x0101, %ax
    mov info_selector, %dx
    int $0x31

    // XMS: its entry from INT 2Fh AX=4310h, 64 KiB allocated and locked through far calls to it, the physical address
    // mapped with 0800h, written and read through a selector, then unlocked and freed.
    movl $0x4310, xms_call + 28
    mov $0x0300, %ax
    mov $0x2F, %bx
    xor %cx, %cx
    mov $xms_call, %edi
    int $0x31
    jc bad_xms
    mov xms_call + 16, %ax          // BX: the entry's offset.
    mov %ax, xms_call + 42
    mov xms_call + 34, %ax          // ES: its segment.
    mov %ax, xms_call + 44
    movl $0x0900, xms_call + 28     // Allocate DX KiB.
    movl $64, xms_call + 20
    call call_xms
    cmpw $1, xms_call + 28
    jne bad_xms
    mov xms_call + 20, %ax
    mov %ax, xms_handle
    movl $0x0C00, xms_call + 28     // Lock handle DX: DX:BX the physical address.
    call call_xms
    cmpw $1, xms_call + 28
    jne bad_xms
    mov xms_call + 20, %bx
    mov xms_call + 16, %cx
    mov $1, %si
    xor %di, %di
    mov $0x0800, %ax
    int $0x31
    jc bad_xms
    mov %bx, %si
    mov %cx, %dx
    mov block_selector, %bx
    mov %si, %cx
    mov $0x0007, %ax
    int $0x31
    jc bad_xms
    xor %cx, %cx
    mov $0xFFFF, %dx
    mov $0x0008, %ax
    int $0x31
    jc bad_xms
    mov block_selector, %ax
    mov %ax, %fs
    movl $0x584D5321, %fs:0xFF00
    cmpl $0x584D5321, %fs:0xFF00
    jne bad_xms
    xor %ax, %ax
    mov %ax, %fs
    movl $0x0D00, xms_call + 28     // Unlock.
    mov xms_handle, %ax
    mov %ax, xms_call + 20
    call call_xms
    movl $0x0A00, xms_call + 28     // Free.
    mov xms_handle, %ax
    mov %ax, xms_call + 20
    call call_xms
    cmpw $1, xms_call + 28
    jne bad_xms

    // A 32-bit resident service provider with this program's own descriptors (none for 16-bit), then the end as a
    // resident one.
    mov $0x000B, %ax
    mov data32, %bx
    mov $service + 0x14, %edi
    int $0x31
    jc bad_service
    mov $0x000B, %ax
    mov code32, %bx
    mov $service + 0x1C, %edi
    int $0x31
    jc bad_service
    mov $0x0C00, %ax
    mov $service, %edi
    int $0x31
    jc bad_service

    mov $passed, %edx
    mov $0x0900, %ax
    int $0x21
    mov $0x0C01, %ax
    mov $42, %bl
    xor %dx, %dx
    int $0x31

// A far call to XMS's entry with the registers in xms_call.
call_xms:
    mov $0x0301, %ax
    xor %bx, %bx
    xor %cx, %cx
    mov $xms_call, %edi
    int $0x31
    ret

// DPMI 1.0's frame is 20h above the old one: drop the old one, skip the instruction in the new one, return from it.
handler_divide:
    add $0x20, %esp
    addl $2, 12(%esp)
    push %ds
    push %eax
    mov %cs:data32, %ax
    mov %ax, %ds
    movb $1, divided
    pop %eax
    pop %ds
    lretl

bad_version32:
    mov $0x4C12, %ax
    int $0x21
bad_information:
    mov $0x4C13, %ax
    int $0x21
bad_capabilities:
    mov $0x4C05, %ax
    int $0x21
bad_multiple:
    mov $0x4C06, %ax
    int $0x21
bad_linear:
    mov $0x4C07, %ax
    int $0x21
bad_size:
    mov $0x4C08, %ax
    int $0x21
bad_attributes:
    mov $0x4C09, %ax
    int $0x21
bad_resize:
    mov $0x4C0A, %ax
    int $0x21
bad_expanded:
    mov $0x4C0B, %ax
    int $0x21
bad_coprocessor:
    mov $0x4C0C, %ax
    int $0x21
bad_shared:
    mov $0x4C0D, %ax
    int $0x21
bad_serialization:
    mov $0x4C0E, %ax
    int $0x21
bad_service:
    mov $0x4C0F, %ax
    int $0x21
bad_xms:
    mov $0x4C11, %ax
    int $0x21
bad_framebuffer:
    mov $0x0003, %ax
    int $0x10
    mov $0x4C10, %ax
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
block_selector:
    .word 0
divided:
    .byte 0
fixed_handle:
    .long 0
new_base:
    .long 0
first_share:
    .long 0
share_linear:
    .long 0
// The shared memory request: 2000h bytes of the block named below.
share_request:
    .long 0x2000, 0, 0, 0
    .long share_name
data_selector_for_name:
    .word 0
    .word 0
    .long 0
share_name:
    .asciz "DOS64 DPMI10 TEST"
service:
    .fill 40, 1, 0
info_selector:
    .word 0
framebuffer:
    .long 0
vbe_call:
    .fill 50, 1, 0
xms_call:
    .fill 50, 1, 0
xms_handle:
    .word 0
capabilities:
    .fill 128, 1, 0
// A selector, then a data descriptor of base 12345678h and limit 0FFFFh, DPL 3, writable.
set_list:
    .word 0
    .quad 0x1200F3345678FFFF
get_list:
    .word 0
    .quad 0
attributes:
    .fill 6, 1, 0
resize_list:
    .word 0
passed:
    .ascii "DPMI10: all passed\r\n$"