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
 * @file gdt.c
 * @brief Global descriptor table and task state segment.
 */

#include <base/string.h>

#include "arch/gdt.h"
#include "core/log.h"

#define IST_STACK_SIZE (16 * 1024)

/** The 64-bit task state segment. */
typedef struct __attribute__((packed))
{
    uint32_t reserved0;
    uint64_t rsp[3];
    uint64_t reserved1;
    uint64_t ist[7];
    uint64_t reserved2;
    uint16_t reserved3;
    uint16_t io_map_base;
} tss64;

_Static_assert(sizeof(tss64) == 104, "TSS layout");

typedef struct __attribute__((packed))
{
    uint16_t limit;
    uint64_t base;
} descriptor_pointer;

static tss64 tss;

/** Where the stack for interrupts from ring 3 goes, for the ring 3 entry code in syscall.S. */
uint64_t       *tss_rsp0 = &tss.rsp[0];
static uint64_t gdt[12];

static uint8_t ist_stacks[4][IST_STACK_SIZE] __attribute__((aligned(16)));

/** Builds a code or data descriptor. Base and limit are ignored in 64-bit mode, except for 32-bit segments. */
static uint64_t segment(uint8_t access, uint8_t flags)
{ return 0x000000000000FFFFULL | (uint64_t)access << 40 | (uint64_t)(flags | 0x0F) << 48; }

void gdt_init(void)
{
    // Access: present, DPL, code/data, executable or writable. Flags: granularity 4 KiB, then L (64-bit) or D (32-bit).
    gdt[0] = 0;
    gdt[1] = segment(0x9A, 0xA0);  // Kernel code, 64-bit
    gdt[2] = segment(0x92, 0xC0);  // Kernel data
    gdt[3] = segment(0xFA, 0xC0);  // User code, 32-bit compatibility mode
    gdt[4] = segment(0xF2, 0xC0);  // User data
    gdt[5] = segment(0xFA, 0xA0);  // User code, 64-bit

    base_memset(&tss, 0, sizeof(tss));
    tss.io_map_base                = sizeof(tss);  // No I/O permission bitmap
    tss.ist[IST_DOUBLE_FAULT - 1]  = (uint64_t)(ist_stacks[0] + IST_STACK_SIZE);
    tss.ist[IST_NMI - 1]           = (uint64_t)(ist_stacks[1] + IST_STACK_SIZE);
    tss.ist[IST_MACHINE_CHECK - 1] = (uint64_t)(ist_stacks[2] + IST_STACK_SIZE);
    tss.ist[IST_DEBUG - 1]         = (uint64_t)(ist_stacks[3] + IST_STACK_SIZE);

    uint64_t base  = (uint64_t)&tss;
    uint64_t limit = sizeof(tss) - 1;

    // The TSS descriptor takes two entries: an available 64-bit TSS (type 9), present.
    gdt[6] = (limit & 0xFFFF) | (base & 0xFFFFFF) << 16 | 0x89ULL << 40 | ((limit >> 16) & 0xF) << 48 |
             ((base >> 24) & 0xFF) << 56;
    gdt[7] = base >> 32;

    // DPMI clients' 16-bit data segment of the BIOS data area, 400h for 64 KiB, which DOS extenders such as DOS/4GW
    // load as 0040h, as in real mode. Linear 0 is the VDM's guest RAM while a client runs (D098).
    gdt[8] = 0xFFFFULL | 0x400ULL << 16 | 0xF2ULL << 40;

    descriptor_pointer pointer = {.limit = sizeof(gdt) - 1, .base = (uint64_t)gdt};

    __asm__ volatile("lgdt %0\n"
                     "mov %1, %%ds\n"
                     "mov %1, %%es\n"
                     "mov %1, %%ss\n"
                     "xor %%eax, %%eax\n"
                     "mov %%ax, %%fs\n"
                     "mov %%ax, %%gs\n"
                     "pushq %2\n"
                     "lea 1f(%%rip), %%rax\n"
                     "pushq %%rax\n"
                     "lretq\n"
                     "1:\n"
                     "ltr %w3\n"
                     :
                     : "m"(pointer), "r"((uint64_t)GDT_KERNEL_DATA), "i"(GDT_KERNEL_CODE), "r"(GDT_TSS)
                     : "rax", "memory");

    klog("cpu", "GDT and TSS loaded");
}

void gdt_set_kernel_stack(uint64_t top) { tss.rsp[0] = top; }

void gdt_set_ldt(const void *base, uint32_t bytes)
{
    if(!base)
    {
        __asm__ volatile("lldt %w0" : : "r"(0));
        gdt[10] = gdt[11] = 0;
        return;
    }

    uint64_t address = (uint64_t)base;
    uint64_t limit   = bytes - 1;

    // A system descriptor of two entries, like the TSS's: an LDT (type 2), present.
    gdt[10] = (limit & 0xFFFF) | (address & 0xFFFFFF) << 16 | 0x82ULL << 40 | ((limit >> 16) & 0xF) << 48 |
              ((address >> 24) & 0xFF) << 56;
    gdt[11] = address >> 32;

    __asm__ volatile("lldt %w0" : : "r"(GDT_LDT) : "memory");
}