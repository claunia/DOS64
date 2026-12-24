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
 * @file xstate.h
 * @brief The registers in a saved FXSAVE or XSAVE area, for a debugger: read into a dos64_debug_vectors and back.
 *
 * Pure arithmetic on the area's standard (not compacted) layout, unit tested on the host; fpu.c gives the layout the
 * processor has.
 */

#ifndef DOS64_KERNEL_ARCH_XSTATE_H
#define DOS64_KERNEL_ARCH_XSTATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <dos64/syscalls.h>

/// XCR0's state components.
#define XSTATE_X87       0x01
#define XSTATE_SSE       0x02
#define XSTATE_AVX       0x04
#define XSTATE_OPMASK    0x20
#define XSTATE_ZMM_HI256 0x40
#define XSTATE_HI16_ZMM  0x80
#define XSTATE_AVX512    (XSTATE_OPMASK | XSTATE_ZMM_HI256 | XSTATE_HI16_ZMM)

#define XSTATE_LEGACY_SIZE 512  ///< FXSAVE's area, the start of XSAVE's.
#define XSTATE_HEADER_SIZE 64   ///< XSAVE's header, after it.

/** Where a saved state keeps its registers. */
typedef struct xstate_layout
{
    uint64_t components;  ///< XCR0's components saved, or 0 for an FXSAVE area.
    uint32_t offset[8];   ///< Each component's offset in the area, from CPUID 0Dh; 0 for x87 and SSE.
    uint32_t mxcsr_mask;  ///< The MXCSR bits the processor has, as FXSAVE gives them; 0 for the default, FFBFh.
} xstate_layout;

/** The DOS64_VECTORS_* registers an area of @p layout holds. */
uint32_t xstate_present(const xstate_layout *layout);

/** Makes @p area the initial state every program starts with: default control words, every register zero. */
void xstate_initial(const xstate_layout *layout, void *area);

/** Reads the registers of @p area into @p out, those it does not hold, or holds in their initial state, as zeros. */
void xstate_read(const xstate_layout *layout, const void *area, dos64_debug_vectors *out);

/**
 * Writes every register @p layout holds from @p in into @p area, marked as not in their initial state. False, changing
 * nothing, when MXCSR has bits that the processor lacks, which would fault as the state is loaded.
 */
bool xstate_write(const xstate_layout *layout, void *area, const dos64_debug_vectors *in);

#endif  // DOS64_KERNEL_ARCH_XSTATE_H