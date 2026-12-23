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
 * @file dpmi32.S
 * @brief A 32-bit DPMI client that uses INT 31h's DPMI 0.9 services as extenders do: descriptors made 32-bit, a far
 * jump into 32-bit code, extended memory, a real-mode interrupt simulated, an interrupt hooked and one chained to the
 * host's default, an exception handled, DOS memory, a real-mode callback, the timer's interrupts, CR0 read and
 * written and the PSP set and got as Windows lets a client do it, the MTRRs read and written as FASTVID does; exits
 * with code 42 when every check passed.
 *
 * Exit codes: 42 passed; 1 no host; 2 no switch; 4 descriptors; 5 extended memory; 6 simulated interrupt; 7 hooked
 * interrupt; 8 chained interrupt; 9 exception handler; 10 DOS memory; 11 real-mode callback; 12 hardware interrupts;
 * 13 video memory; 14 CR0; 15 PSP; 16 MTRRs.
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
    mov %di, entry
    mov %es, entry + 2
    mov %si, %bx
    mov $0x4800, %ax
    int $0x21
    jc no_switch
    mov %ax, %es

    mov $1, %ax                 // A 32-bit client.
    lcallw *entry
    jc no_switch

    // Three descriptors: 32-bit code and data over this program, and one for extended memory.
    xor %ax, %ax
    mov $3, %cx
    int $0x31
    jc bad_descriptors
    mov %ax, code32
    mov %ax, jump32 + 2
    add $8, %ax
    mov %ax, data32
    add $8, %ax
    mov %ax, memory

    // Their base: this program's, real_segment * 16; limit 64 KiB; 32-bit code and data.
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

// BX's base to SI:DX, its limit to 0FFFFh.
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

    .code32
protected32:
    mov data32, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %ss
    movzwl %sp, %esp

    // Extended memory: 64 KiB, written through a selector over it.
    mov $0x0501, %ax
    mov $1, %bx
    xor %cx, %cx
    int $0x31
    jc bad_memory
    mov %bx, %si
    mov %cx, %dx
    mov memory, %bx
    mov %si, %cx
    mov $0x0007, %ax
    int $0x31
    jc bad_memory
    xor %cx, %cx
    mov $0xFFFF, %dx
    mov $0x0008, %ax
    int $0x31
    jc bad_memory
    mov memory, %ax
    mov %ax, %fs
    movl $0x12345678, %fs:0x100
    cmpl $0x12345678, %fs:0x100
    jne bad_memory

    // A real-mode INT 21h AH=09h, simulated with the structure's DS.
    mov real_segment, %ax
    mov %ax, call_ds
    movl $simulated, call_edx
    movl $0x0900, call_eax
    mov $0x0300, %ax
    mov $0x0021, %bx
    xor %cx, %cx
    mov $real_call, %edi
    int $0x31
    jc bad_simulated

    // INT 60h hooked.
    mov $0x0205, %ax
    mov $0x60, %bl
    mov %cs, %cx
    mov $handler60, %edx
    int $0x31
    jc bad_hooked
    int $0x60
    cmpb $1, hooked
    jne bad_hooked

    // INT 21h hooked by a handler that chains to the host's default, which reflects it to real mode.
    mov $0x0204, %ax
    mov $0x21, %bl
    int $0x31
    jc bad_chained
    mov %edx, old21
    mov %cx, old21 + 4
    mov $0x0205, %ax
    mov $0x21, %bl
    mov %cs, %cx
    mov $handler21, %edx
    int $0x31
    jc bad_chained
    mov $0x0900, %ax
    mov $chained, %edx
    int $0x21
    cmpl $1, count21
    jne bad_chained
    mov $0x0205, %ax
    mov $0x21, %bl
    mov old21 + 4, %cx
    mov old21, %edx
    int $0x31

    // A divide error, handled: the handler skips the instruction.
    mov $0x0203, %ax
    mov $0, %bl
    mov %cs, %cx
    mov $handler_divide, %edx
    int $0x31
    jc bad_exception
    xor %ecx, %ecx
    mov $1, %eax
    xor %edx, %edx
    div %ecx
    cmpb $1, divided
    jne bad_exception

    // DOS memory: a paragraph, written through its selector, read through the segment's.
    mov $0x0100, %ax
    mov $1, %bx
    int $0x31
    jc bad_dos
    mov %dx, dos_selector
    mov %dx, %gs
    movl $0xCAFEBABE, %gs:0
    mov %ax, %bx
    mov $0x0002, %ax
    int $0x31
    jc bad_dos
    mov %ax, %gs
    cmpl $0xCAFEBABE, %gs:0
    jne bad_dos
    xor %ax, %ax
    mov %ax, %gs
    mov $0x0101, %ax
    mov dos_selector, %dx
    int $0x31
    jc bad_dos

    // A real-mode callback to callback_procedure, called far from real mode through 0301h.
    push %ds
    mov %cs, %ax
    mov %ax, %ds
    mov $callback_procedure, %esi
    mov $callback_call, %edi
    mov $0x0303, %ax
    int $0x31
    pop %ds
    jc bad_callback
    mov %cx, callback_segment
    mov %dx, callback_offset
    mov %dx, real_call + 42
    mov %cx, real_call + 44
    movl $0, real_call + 28
    movw $0, real_call + 46
    movw $0, real_call + 48
    mov $0x0301, %ax
    xor %bx, %bx
    xor %cx, %cx
    mov $real_call, %edi
    int $0x31
    jc bad_callback
    cmpb $1, called
    jne bad_callback
    cmpl $0x1234, real_call + 28
    jne bad_callback
    mov $0x0304, %ax
    mov callback_segment, %cx
    mov callback_offset, %dx
    int $0x31
    jc bad_callback

    // The timer: IRQ 0 (INT 08h) hooked by a handler that chains to the host's default, and the BIOS's INT 1Ch hooked;
    // both count until each has seen three ticks, while the client waits with HLT.
    mov $0x0204, %ax
    mov $0x08, %bl
    int $0x31
    mov %edx, old08
    mov %cx, old08 + 4
    mov $0x0205, %ax
    mov $0x08, %bl
    mov %cs, %cx
    mov $handler08, %edx
    int $0x31
    jc bad_interrupts
    mov $0x0205, %ax
    mov $0x1C, %bl
    mov %cs, %cx
    mov $handler1c, %edx
    int $0x31
    jc bad_interrupts
1:  hlt
    cmpl $3, ticks08
    jb 1b
    cmpl $3, ticks1c
    jb 1b
    mov $0x0205, %ax
    mov $0x08, %bl
    mov old08 + 4, %cx
    mov old08, %edx
    int $0x31
    mov $0x0204, %ax
    mov $0x1C, %bl
    int $0x31
    mov $0x0205, %ax
    mov $0x1C, %bl
    int $0x31

    // Video memory, the emulated VGA's: a word written to the text screen's last row and read back, then a message
    // copied there with REP MOVSW.
    mov $0x0002, %ax
    mov $0xB800, %bx
    int $0x31
    jc bad_video
    mov %ax, %gs
    movw $0x1F41, %gs:3840
    cmpw $0x1F41, %gs:3840
    jne bad_video
    mov %ax, %es
    mov $video_message, %esi
    mov $3842, %edi
    mov $video_message_end - video_message, %ecx
    shr $1, %ecx
    cld
    rep movsw
    mov data32, %ax
    mov %ax, %es
    cmpw $0x1F44, %gs:3842
    jne bad_video
    xor %ax, %ax
    mov %ax, %gs

    // CR0, read and written as Windows lets a client use it, through another register than EAX: protection on, no
    // emulation; setting EM changes nothing.
    mov %cr0, %ecx
    test $1, %ecx
    jz bad_cr0
    test $4, %ecx
    jnz bad_cr0
    or $4, %ecx
    mov %ecx, %cr0
    mov %cr0, %edx
    test $4, %edx
    jnz bad_cr0

    // The MTRRs, as FASTVID sets them: the VGA window's fixed range starts uncacheable and reads back what was
    // written, and MTRRCAP gives 8 variable ranges, the fixed ones and write-combining.
    mov $0x259, %ecx
    rdmsr
    or %eax, %edx
    jnz bad_msr
    mov $0x01010101, %edx
    mov $0x00010101, %eax
    wrmsr
    xor %eax, %eax
    xor %edx, %edx
    rdmsr
    cmp $0x00010101, %eax
    jne bad_msr
    cmp $0x01010101, %edx
    jne bad_msr
    mov $0xFE, %ecx
    rdmsr
    cmp $0x508, %eax
    jne bad_msr

    // The PSP, as Windows translates it: AH=62h gives a selector; AH=50h with another selector over the PSP makes it
    // the current one, which AH=62h then gives; AH=50h with the first puts it back.
    mov $0x6200, %ax
    int $0x21
    mov %bx, psp_selector
    mov $0x0006, %ax
    int $0x31
    jc bad_psp
    push %cx
    push %dx
    xor %ax, %ax
    mov $1, %cx
    int $0x31
    pop %dx
    pop %cx
    jc bad_psp
    mov %ax, psp_alias
    mov %ax, %bx
    mov $0x0007, %ax
    int $0x31
    jc bad_psp
    xor %cx, %cx
    mov $0xFF, %dx
    mov $0x0008, %ax
    int $0x31
    jc bad_psp
    mov psp_alias, %bx
    mov $0x5000, %ax
    int $0x21
    mov $0x6200, %ax
    int $0x21
    cmp psp_alias, %bx
    jne bad_psp
    mov psp_selector, %bx
    mov $0x5000, %ax
    int $0x21
    mov $0x6200, %ax
    int $0x21
    cmp psp_selector, %bx
    jne bad_psp

    mov $passed, %edx
    mov $0x0900, %ax
    int $0x21
    mov $0x4C2A, %ax
    int $0x21

// The interrupt handlers run on the host's stack: DS is reloaded from the data selector.
handler08:
    push %ds
    push %eax
    mov %cs:data32, %ax
    mov %ax, %ds
    incl ticks08
    pop %eax
    pop %ds
    ljmpl *%cs:old08

handler1c:
    push %ds
    push %eax
    mov %cs:data32, %ax
    mov %ax, %ds
    incl ticks1c
    pop %eax
    pop %ds
    iretl

// Called from real mode with DS:ESI at its stack and ES:EDI at the call structure: returns as RETF would, with
// EAX 1234h.
callback_procedure:
    movb $1, %es:called
    mov (%esi), %ax
    mov %ax, %es:42(%edi)
    mov 2(%esi), %ax
    mov %ax, %es:44(%edi)
    addw $4, %es:46(%edi)
    movl $0x1234, %es:28(%edi)
    iretl

handler60:
    movb $1, hooked
    iretl

handler21:
    incl count21
    ljmpl *old21

// DPMI 0.9's exception frame: return EIP and CS, the error code, then the EIP that faulted.
handler_divide:
    movb $1, divided
    addl $2, 12(%esp)
    lretl

bad_memory:
    mov $0x4C05, %ax
    int $0x21
bad_simulated:
    mov $0x4C06, %ax
    int $0x21
bad_hooked:
    mov $0x4C07, %ax
    int $0x21
bad_chained:
    mov $0x4C08, %ax
    int $0x21
bad_exception:
    mov $0x4C09, %ax
    int $0x21
bad_dos:
    mov $0x4C0A, %ax
    int $0x21
bad_callback:
    mov $0x4C0B, %ax
    int $0x21
bad_interrupts:
    mov $0x4C0C, %ax
    int $0x21
bad_video:
    mov $0x4C0D, %ax
    int $0x21
bad_cr0:
    mov $0x4C0E, %ax
    int $0x21
bad_psp:
    mov $0x4C0F, %ax
    int $0x21
bad_msr:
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
memory:
    .word 0
dos_selector:
    .word 0
psp_selector:
    .word 0
psp_alias:
    .word 0
hooked:
    .byte 0
divided:
    .byte 0
called:
    .byte 0
ticks08:
    .long 0
ticks1c:
    .long 0
old08:
    .long 0
    .word 0
callback_segment:
    .word 0
callback_offset:
    .word 0
callback_call:
    .fill 50, 1, 0
count21:
    .long 0
old21:
    .long 0
    .word 0
real_call:
    .long 0, 0, 0, 0, 0
call_edx:
    .long 0
    .long 0
call_eax:
    .long 0
    .word 0, 0
call_ds:
    .word 0
    .word 0, 0, 0, 0, 0, 0
simulated:
    .ascii "DPMI32: real-mode interrupt simulated\r\n$"
chained:
    .ascii "DPMI32: INT 21h chained to the host\r\n$"
// White on blue: " DPMI32 wrote to the VGA ".
video_message:
    .byte 'D', 0x1F, 'P', 0x1F, 'M', 0x1F, 'I', 0x1F, '3', 0x1F, '2', 0x1F, ' ', 0x1F, 'v', 0x1F, 'i', 0x1F, 'd', 0x1F
    .byte 'e', 0x1F, 'o', 0x1F
video_message_end:
passed:
    .ascii "DPMI32: all passed\r\n$"