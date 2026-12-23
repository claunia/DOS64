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
 * @file gdt.h
 * @brief Global descriptor table and task state segment.
 */

#ifndef DOS64_KERNEL_ARCH_GDT_H
#define DOS64_KERNEL_ARCH_GDT_H

#include <stdint.h>

/// Segment selectors. The user selectors follow the order syscall and sysret expect: STAR's sysret base is
/// GDT_USER_CODE32, and sysret loads SS from base + 8 and the 64-bit CS from base + 16.
#define GDT_KERNEL_CODE 0x08
#define GDT_KERNEL_DATA 0x10
#define GDT_USER_CODE32 0x18
#define GDT_USER_DATA   0x20
#define GDT_USER_CODE64 0x28
#define GDT_TSS         0x30
#define GDT_BIOS_DATA   0x40  ///< DPMI clients' selector for the BIOS data area at 400h, as Windows gives (D106).
#define GDT_LDT         0x50  ///< The DPMI clients' LDT (D099), when there is one.

/// Interrupt stack table slots in the TSS.
#define IST_DOUBLE_FAULT  1
#define IST_NMI           2
#define IST_MACHINE_CHECK 3
/**
 * Debug exceptions: a watchpoint's or a step's #DB that MOV SS or POP SS held back fires on the first instruction of
 * the syscall entry, before it leaves the program's stack.
 */
#define IST_DEBUG         4

/** Loads the kernel's GDT and TSS and reloads every segment register. */
void gdt_init(void);

/** Sets the stack the CPU switches to when an interrupt arrives in ring 3. */
void gdt_set_kernel_stack(uint64_t top);

/** Loads the LDT at @p base, of @p bytes bytes; NULL removes it. */
void gdt_set_ldt(const void *base, uint32_t bytes);

#endif  // DOS64_KERNEL_ARCH_GDT_H