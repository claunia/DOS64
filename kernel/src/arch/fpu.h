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
 * @file fpu.h
 * @brief The x87, SSE, AVX and AVX-512 state of programs.
 *
 * The kernel enables every vector extension the CPU has and the OS must enable: SSE always, AVX (which AVX2 uses too)
 * and AVX-512 through XSAVE when present. Kernel code never touches the vector registers, so syscalls and interrupts
 * leave them alone. Their state is saved only where one program's code stops for another's: when a program starts a
 * child, and around TSR hooks.
 */

#ifndef DOS64_KERNEL_ARCH_FPU_H
#define DOS64_KERNEL_ARCH_FPU_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// Extensions enabled for programs.
#define FPU_AVX    0x01
#define FPU_AVX2   0x02
#define FPU_AVX512 0x04  ///< AVX-512 Foundation, with its opmask and upper ZMM registers.

/** Enables the extensions the CPU has. Call once, early, before any program runs. */
void fpu_init(void);

/** The FPU_* extensions enabled. */
unsigned fpu_features(void);

/** Bytes of a saved state; the area must be aligned to 64 bytes. */
size_t fpu_state_size(void);

struct xstate_layout;

/** Where a saved state keeps each register, as xstate.c reads and writes them. */
const struct xstate_layout *fpu_layout(void);

/** Allocates a state area from the kernel heap, aligned as needed. Free it with fpu_free_state(). */
void *fpu_alloc_state(void);

void fpu_free_state(void *area);

void fpu_save(void *area);

void fpu_restore(const void *area);

/** Loads the initial state: everything zero, default control words. Every program starts with it. */
void fpu_reset(void);

/**
 * Lets kernel code, such as a driver's codec, use the vector registers until fpu_kernel_end(): the program's state is
 * saved and the initial state loaded (default MXCSR, every exception masked). False when another such section is under
 * way, or there is no memory for the state: the caller then does without. Never from an interrupt; nothing in between
 * may wait, so that no other work runs inside the section.
 */
bool fpu_kernel_begin(void);

/** Ends fpu_kernel_begin()'s section: the program's state is restored. */
void fpu_kernel_end(void);

#endif  // DOS64_KERNEL_ARCH_FPU_H