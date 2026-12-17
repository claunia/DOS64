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
 * @file apic.h
 * @brief Local APIC and I/O APIC.
 */

#ifndef DOS64_KERNEL_ARCH_APIC_H
#define DOS64_KERNEL_ARCH_APIC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// Local APIC registers used outside apic.c.
#define LAPIC_TIMER_LVT     0x320
#define LAPIC_TIMER_INITIAL 0x380
#define LAPIC_TIMER_CURRENT 0x390
#define LAPIC_TIMER_DIVIDE  0x3E0

/** Enables the local APIC and masks every I/O APIC input. Returns false when there is no usable APIC. */
bool apic_init(uint8_t spurious_vector);

/** Reads or writes a local APIC register, given by its xAPIC offset: through memory, or its MSR in x2APIC mode. */
uint32_t lapic_read(uint32_t reg);
void     lapic_write(uint32_t reg, uint32_t value);

/** This processor's local APIC ID. */
uint32_t lapic_id(void);

/** Sends an interprocessor interrupt: @p command is the low half of the interrupt command register. */
void lapic_send_ipi(uint32_t command);

/** Acknowledges the interrupt being handled. */
void lapic_end_of_interrupt(void);

/**
 * Routes a global system interrupt to @p vector on this CPU.
 * @param active_low Polarity of the input.
 * @param level_triggered Trigger mode of the input.
 * @return false when no I/O APIC handles the interrupt.
 */
bool ioapic_route(uint32_t gsi, uint8_t vector, bool active_low, bool level_triggered);

/** Masks or unmasks a global system interrupt. */
void ioapic_set_masked(uint32_t gsi, bool masked);

#endif  // DOS64_KERNEL_ARCH_APIC_H