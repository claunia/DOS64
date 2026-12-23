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
 * @file idt.c
 * @brief Interrupt descriptor table and interrupt dispatch.
 */

#include "arch/idt.h"
#include "arch/cpu.h"
#include "arch/gdt.h"
#include "arch/irq.h"
#include "arch/user.h"
#include "core/log.h"
#include "core/panic.h"

/** One 64-bit interrupt gate. */
typedef struct __attribute__((packed))
{
    uint16_t offset_low;
    uint16_t selector;
    uint8_t  ist;
    uint8_t  type;
    uint16_t offset_middle;
    uint32_t offset_high;
    uint32_t reserved;
} idt_gate;

typedef struct __attribute__((packed))
{
    uint16_t limit;
    uint64_t base;
} descriptor_pointer;

/// Entry stubs, one per vector, in isr.S.
extern const uint64_t isr_stub_table[256];

static idt_gate          idt[256];
static interrupt_handler handlers[256];

static const char *const names[32] = {
    "divide error",
    "debug",
    "non-maskable interrupt",
    "breakpoint",
    "overflow",
    "bound range exceeded",
    "invalid opcode",
    "device not available",
    "double fault",
    "coprocessor segment overrun",
    "invalid TSS",
    "segment not present",
    "stack-segment fault",
    "general protection fault",
    "page fault",
    "reserved",
    "x87 floating-point error",
    "alignment check",
    "machine check",
    "SIMD floating-point error",
    "virtualization exception",
    "control protection exception",
    "reserved",
    "reserved",
    "reserved",
    "reserved",
    "reserved",
    "reserved",
    "hypervisor injection exception",
    "VMM communication exception",
    "security exception",
    "reserved",
};

const char *exception_name(uint64_t vector) { return vector < 32 ? names[vector] : NULL; }

static void set_gate(uint8_t vector, uint64_t handler, uint8_t ist)
{
    // INT3 and INTO may be used by programs: their gates are DPL 3, so they raise their own exception, not #GP.
    bool user = vector == VECTOR_BREAKPOINT || vector == VECTOR_OVERFLOW;

    idt[vector] = (idt_gate){
        .offset_low    = (uint16_t)handler,
        .selector      = GDT_KERNEL_CODE,
        .ist           = ist,
        .type          = (uint8_t)(user ? 0xEE : 0x8E),  // Present, DPL 3 or 0, 64-bit interrupt gate
        .offset_middle = (uint16_t)(handler >> 16),
        .offset_high   = (uint32_t)(handler >> 32),
    };
}

void idt_init(void)
{
    for(int vector = 0; vector < 256; vector++)
    {
        uint8_t ist = 0;

        if(vector == VECTOR_DOUBLE_FAULT)
            ist = IST_DOUBLE_FAULT;
        else if(vector == VECTOR_NMI)
            ist = IST_NMI;
        else if(vector == VECTOR_MACHINE_CHECK)
            ist = IST_MACHINE_CHECK;
        else if(vector == VECTOR_DEBUG)
            ist = IST_DEBUG;

        set_gate((uint8_t)vector, isr_stub_table[vector], ist);
    }

    descriptor_pointer pointer = {.limit = sizeof(idt) - 1, .base = (uint64_t)idt};

    __asm__ volatile("lidt %0" : : "m"(pointer));

    klog("cpu", "IDT loaded");
}

void idt_set_handler(uint8_t vector, interrupt_handler handler) { handlers[vector] = handler; }

interrupt_handler idt_handler(uint8_t vector) { return handlers[vector]; }

void (*interrupt_return_hook)(void);

/**
 * Called by the entry stubs with the saved registers. Returns where the IRET frame must go for a return to a DPMI
 * client with a 16-bit stack (the espfix stack), or 0 to return as usual.
 */
uint64_t interrupt_dispatch(interrupt_frame *frame)
{
    interrupt_handler handler = handlers[frame->vector & 0xFF];

    if(handler)
        handler(frame);
    else if(frame->vector < VECTOR_FIRST_IRQ && (frame->cs & 3) && user_current())
        user_fault(frame);
    else if(frame->vector < VECTOR_FIRST_IRQ)
        panic_exception(frame);
    else
        klog("cpu", "unexpected interrupt on vector %llu", (unsigned long long)frame->vector);

    if(frame->vector >= VECTOR_FIRST_IRQ) irq_end_of_interrupt(frame->vector);

    // Back to a program: a safe point for the TSR hooks, but not on top of a DPMI client, whose time may be over.
    if((frame->cs & 3) && user_interrupt_return(frame) && interrupt_return_hook) interrupt_return_hook();

    return (frame->cs & 3) ? user_espfix_for(frame->ss, frame->rsp) : 0;
}