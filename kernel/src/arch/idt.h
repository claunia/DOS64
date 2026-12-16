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
 * @file idt.h
 * @brief Interrupt descriptor table and interrupt dispatch.
 */

#ifndef DOS64_KERNEL_ARCH_IDT_H
#define DOS64_KERNEL_ARCH_IDT_H

#include <stddef.h>
#include <stdint.h>

/// Exception vectors.
#define VECTOR_DIVIDE_ERROR       0
#define VECTOR_DEBUG              1
#define VECTOR_NMI                2
#define VECTOR_BREAKPOINT         3
#define VECTOR_OVERFLOW           4
#define VECTOR_INVALID_OPCODE     6
#define VECTOR_DOUBLE_FAULT       8
#define VECTOR_GENERAL_PROTECTION 13
#define VECTOR_PAGE_FAULT         14
#define VECTOR_MACHINE_CHECK      18

/// First vector free for interrupts; 0 to 31 are exceptions.
#define VECTOR_FIRST_IRQ 32

/** Registers saved on entry to an interrupt or exception, in the order the entry stubs push them. */
typedef struct
{
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rbp, rdi, rsi, rdx, rcx, rbx, rax;
    uint64_t vector;
    uint64_t error_code;  ///< Pushed by the CPU for some exceptions, 0 otherwise.
    uint64_t rip, cs, rflags, rsp, ss;
} interrupt_frame;

/** Handles one interrupt vector. */
typedef void (*interrupt_handler)(interrupt_frame *frame);

/** Builds and loads the IDT. Every vector goes through interrupt_dispatch(). */
void idt_init(void);

/** Installs the handler for a vector, replacing any previous one. NULL removes it. */
void idt_set_handler(uint8_t vector, interrupt_handler handler);

/** Called at the end of interrupts that came from ring 3, for the TSR hooks; set once at start-up. */
/** Interrupts taken on each vector since start-up. */
extern volatile uint64_t interrupt_counts[256];

/** Called on each interrupt before its handler, for LOADER.INI's log=screen status line (D077); NULL otherwise. */
extern void (*interrupt_status_hook)(const interrupt_frame *frame);

extern void (*interrupt_return_hook)(void);

/** Returns the English name of an exception vector, or NULL for other vectors. */
const char *exception_name(uint64_t vector);

#endif  // DOS64_KERNEL_ARCH_IDT_H