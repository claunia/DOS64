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
 * @file dpmitest.c
 * @brief Runs code natively as a DPMI client would run (D099): LDT segments of 32 and 16 bits over memory shown below
 * 4 GiB, and each way a client stops; the failure mask goes to AUX.
 */

#include "dos64.h"

#define LINEAR 0x200000  ///< Where the test's memory is shown, as a client's would be.

// Selectors: LDT entries 1 to 4, TI set, RPL 3.
#define CODE32 0x0F
#define DATA32 0x17
#define CODE16 0x1F
#define DATA16 0x27
#define FLAT   0x2F  ///< Data, base 0, 4 GiB.

/** A present, DPL 3 code or writable data descriptor of @p base and a 64 KiB limit. */
static uint64_t descriptor(uint32_t base, int code, int big)
{
    uint64_t access = code ? 0xFA : 0xF2;

    return 0xFFFFULL | (uint64_t)(base & 0xFFFFFF) << 16 | access << 40 | (uint64_t)(big ? 0x4 : 0) << 52 |
           (uint64_t)(base >> 24) << 56;
}

static int64_t run(dos64_dpmi_context *c) { return DOS64_CALL1(DOS64_SYS_DPMI_RUN, c); }

static void client32(dos64_dpmi_context *c, uint32_t eip, uint32_t slice)
{
    *c    = (dos64_dpmi_context){0};
    c->cs = CODE32;
    c->ss = c->ds = c->es = DATA32;
    c->esp                = 0xF000;
    c->eip                = eip;
    c->eflags             = 0x202;
    c->slice              = slice;
}

int main(dos64_pib *pib)
{
    int failed = 0;

    (void)pib;

    uint8_t *block = (uint8_t *)DOS64_CALL2(DOS64_SYS_ALLOCATE, 0x10000, DOS64_MEMORY_ZERO);

    if((int64_t)block < 0 || DOS64_CALL2(DOS64_SYS_MAP_LOW, block, LINEAR) != 0) return test_report("DPMITEST.EXE", 1);

    // 32-bit code at offset 0: mov eax,12345678h; mov [8000h],eax; int 21h; cli; syscall; hlt; jmp $;
    // mov eax,[10000000h].
    static const uint8_t code32[] = {0xB8, 0x78, 0x56, 0x34, 0x12, 0xA3, 0x00, 0x80, 0x00, 0x00, 0xCD, 0x21,
                                     0xFA, 0x0F, 0x05, 0xF4, 0xEB, 0xFE, 0x8B, 0x05, 0x00, 0x00, 0x00, 0x10};
    // 16-bit code at offset 2000h: mov ax,1234h; int 31h.
    static const uint8_t code16[] = {0xB8, 0x34, 0x12, 0xCD, 0x31};

    for(unsigned i = 0; i < sizeof(code32); i++) block[i] = code32[i];
    for(unsigned i = 0; i < sizeof(code16); i++) block[0x2000 + i] = code16[i];

    // What a client may not have.
    if(DOS64_CALL2(DOS64_SYS_DPMI_SET_DESCRIPTOR, 5, 0x00CF9A000000FFFFULL) != -DOS64_E_INVALID_DATA) failed |= 1 << 0;
    if(DOS64_CALL2(DOS64_SYS_DPMI_SET_DESCRIPTOR, 5, 0x0000EC0008001000ULL) != -DOS64_E_INVALID_DATA) failed |= 1 << 0;
    if(DOS64_CALL2(DOS64_SYS_DPMI_SET_DESCRIPTOR, 5, 0x00AFFA000000FFFFULL) != -DOS64_E_INVALID_DATA) failed |= 1 << 0;

    const uint64_t d32 = descriptor(LINEAR, 0, 1);

    if(DOS64_CALL2(DOS64_SYS_DPMI_SET_DESCRIPTOR, 1, descriptor(LINEAR, 1, 1)) != 0 ||
       DOS64_CALL2(DOS64_SYS_DPMI_SET_DESCRIPTOR, 2, d32) != 0 ||
       DOS64_CALL2(DOS64_SYS_DPMI_SET_DESCRIPTOR, 3, descriptor(LINEAR + 0x2000, 1, 0)) != 0 ||
       DOS64_CALL2(DOS64_SYS_DPMI_SET_DESCRIPTOR, 4, descriptor(LINEAR + 0x2000, 0, 0)) != 0 ||
       DOS64_CALL2(DOS64_SYS_DPMI_SET_DESCRIPTOR, 5, 0x00CFF2000000FFFFULL) != 0)
        failed |= 1 << 1;

    uint64_t read_back = 0;

    if(DOS64_CALL2(DOS64_SYS_DPMI_GET_DESCRIPTOR, 2, &read_back) != 0 || read_back != d32) failed |= 1 << 1;

    uint64_t self_before, self_after;

    __asm__ volatile("movq %%gs:0x30, %0" : "=r"(self_before));

    dos64_dpmi_context c;

    // INT 21h: a general protection fault for its gate, after the code before it ran with its data segment.
    client32(&c, 0, 0);

    if(run(&c) != 0 || c.vector != 13 || c.error_code != 0x21 * 8 + 2 || c.eip != 10 || c.eax != 0x12345678 ||
       c.cs != CODE32 || c.ds != DATA32 || *(volatile uint32_t *)(block + 0x8000) != 0x12345678)
        failed |= 1 << 2;

    // CLI is privileged at IOPL 0.
    client32(&c, 12, 0);

    if(run(&c) != 0 || c.vector != 13 || c.error_code != 0 || c.eip != 12) failed |= 1 << 3;

    // syscall is off while a client runs: an invalid opcode.
    client32(&c, 13, 0);

    if(run(&c) != 0 || c.vector != 6 || c.eip != 13) failed |= 1 << 4;

    // HLT is privileged.
    client32(&c, 15, 0);

    if(run(&c) != 0 || c.vector != 13 || c.eip != 15) failed |= 1 << 5;

    // An endless loop ends with its time slice.
    client32(&c, 16, 50);

    if(run(&c) != 0 || c.vector != DOS64_DPMI_SLICE || c.eip != 16) failed |= 1 << 6;

    // A page fault, with its linear address: nothing is mapped at 10000000h, which a flat segment reaches.
    client32(&c, 18, 0);
    c.ds = FLAT;

    if(run(&c) != 0 || c.vector != 14 || c.fault_address != 0x10000000 || c.eip != 18) failed |= 1 << 7;

    // 16-bit code with a 16-bit stack.
    c    = (dos64_dpmi_context){0};
    c.cs = CODE16;
    c.ss = c.ds = DATA16;
    c.esp       = 0xFFF0;
    c.eflags    = 0x202;

    if(run(&c) != 0 || c.vector != 13 || c.error_code != 0x31 * 8 + 2 || c.eip != 3 || (c.eax & 0xFFFF) != 0x1234)
        failed |= 1 << 8;

    // Selectors that must not be loaded: the kernel's code, a data segment as CS, CS's limit passed.
    client32(&c, 0, 0);
    c.cs = 0x08;

    if(run(&c) != -DOS64_E_INVALID_DATA) failed |= 1 << 9;

    client32(&c, 0, 0);
    c.cs = DATA32;

    if(run(&c) != -DOS64_E_INVALID_DATA) failed |= 1 << 9;

    client32(&c, 0x10000, 0);

    if(run(&c) != -DOS64_E_INVALID_DATA) failed |= 1 << 9;

    // The program's own GS is back.
    __asm__ volatile("movq %%gs:0x30, %0" : "=r"(self_after));

    if(self_after != self_before) failed |= 1 << 10;

    return test_report("DPMITEST.EXE", failed);
}