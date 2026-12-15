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
 * @file irq.h
 * @brief Hardware interrupt routing.
 *
 * ISA IRQs use vectors IRQ_ISA_BASE to IRQ_ISA_BASE + 15, through the I/O APIC when there is one and the 8259 PICs
 * otherwise. Handlers run with interrupts disabled; the end of interrupt is sent after the handler returns.
 */

#ifndef DOS64_KERNEL_ARCH_IRQ_H
#define DOS64_KERNEL_ARCH_IRQ_H

#include <stdbool.h>
#include <stdint.h>

#include "arch/idt.h"

#define IRQ_ISA_BASE        0x20
#define IRQ_VECTOR_TIMER    0x40  ///< Local APIC timer.
#define IRQ_VECTOR_SPURIOUS 0xFF

/** Picks the interrupt controller: the APICs when ACPI describes them, the 8259 PICs otherwise. */
void irq_init(void);

/** True when interrupts go through the APICs. */
bool irq_uses_apic(void);

/** Installs a handler for an ISA IRQ and unmasks it, following the ACPI interrupt overrides. */
bool irq_install_isa(uint8_t irq, interrupt_handler handler);

/** Masks an ISA IRQ and removes its handler. */
void irq_remove_isa(uint8_t irq);

/** Called by the interrupt dispatcher after the handler of a hardware interrupt vector. */
void irq_end_of_interrupt(uint64_t vector);

#endif  // DOS64_KERNEL_ARCH_IRQ_H