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
 * @file xstate.c
 * @brief The registers in a saved FXSAVE or XSAVE area, for a debugger: read into a dos64_debug_vectors and back.
 *
 * The legacy area is FXSAVE's in its 64-bit form: the x87 words at 0, its pointers at 8 and 16, MXCSR and its mask at
 * 24 and 28, ST(0) to ST(7) at 32 and XMM0 to XMM15 at 160, 16 bytes each. XSAVE's header follows at 512, its first
 * word, XSTATE_BV, telling which components are not in their initial state (which XRSTOR then loads whatever the area
 * holds); each other component is at the offset CPUID gives: the upper halves of YMM0 to YMM15, 16 bytes each; K0 to
 * K7, 8 bytes each; the upper halves of ZMM0 to ZMM15, 32 bytes each; ZMM16 to ZMM31, 64 bytes each.
 */

#include "arch/xstate.h"

#define LEGACY_FCW        0
#define LEGACY_FSW        2
#define LEGACY_FTW        4
#define LEGACY_FOP        6
#define LEGACY_FIP        8
#define LEGACY_FDP        16
#define LEGACY_MXCSR      24
#define LEGACY_MXCSR_MASK 28
#define LEGACY_ST         32
#define LEGACY_XMM        160

#define INITIAL_FCW   0x037F
#define INITIAL_MXCSR 0x1F80
#define DEFAULT_MASK  0xFFBF  ///< The MXCSR mask of a processor whose FXSAVE gives none (a zero mask field).

static void copy(void *to, const void *from, size_t bytes)
{
    uint8_t       *d = to;
    const uint8_t *s = from;

    while(bytes--) *d++ = *s++;
}

static void zero(void *to, size_t bytes)
{
    uint8_t *d = to;

    while(bytes--) *d++ = 0;
}

static uint64_t get(const uint8_t *at, unsigned bytes)
{
    uint64_t value = 0;

    for(unsigned i = 0; i < bytes; i++) value |= (uint64_t)at[i] << (8 * i);

    return value;
}

static void put(uint8_t *at, uint64_t value, unsigned bytes)
{
    for(unsigned i = 0; i < bytes; i++) at[i] = (uint8_t)(value >> (8 * i));
}

uint32_t xstate_present(const xstate_layout *layout)
{
    uint32_t present = DOS64_VECTORS_X87 | DOS64_VECTORS_SSE;

    if(layout->components & XSTATE_AVX) present |= DOS64_VECTORS_AVX;
    if((layout->components & XSTATE_AVX512) == XSTATE_AVX512) present |= DOS64_VECTORS_AVX512;

    return present;
}

/** The components whose registers are not in their initial state: all of them in an FXSAVE area. */
static uint64_t in_use(const xstate_layout *layout, const uint8_t *area)
{ return layout->components ? get(area + XSTATE_LEGACY_SIZE, 8) : XSTATE_X87 | XSTATE_SSE; }

void xstate_initial(const xstate_layout *layout, void *area)
{
    uint8_t *a = area;

    zero(a, XSTATE_LEGACY_SIZE + (layout->components ? XSTATE_HEADER_SIZE : 0));
    put(a + LEGACY_FCW, INITIAL_FCW, 2);
    put(a + LEGACY_MXCSR, INITIAL_MXCSR, 4);
    put(a + LEGACY_MXCSR_MASK, layout->mxcsr_mask ? layout->mxcsr_mask : DEFAULT_MASK, 4);
}

void xstate_read(const xstate_layout *layout, const void *area, dos64_debug_vectors *out)
{
    const uint8_t *a    = area;
    uint64_t       used = in_use(layout, a);

    zero(out, sizeof(*out));
    out->present = xstate_present(layout);

    // MXCSR is always in the legacy area, also when the SSE registers are in their initial state.
    out->mxcsr = (uint32_t)get(a + LEGACY_MXCSR, 4);
    out->fcw   = INITIAL_FCW;

    if(used & XSTATE_X87)
    {
        out->fcw = (uint16_t)get(a + LEGACY_FCW, 2);
        out->fsw = (uint16_t)get(a + LEGACY_FSW, 2);
        out->ftw = a[LEGACY_FTW];
        out->fop = (uint16_t)get(a + LEGACY_FOP, 2);
        out->fip = get(a + LEGACY_FIP, 8);
        out->fdp = get(a + LEGACY_FDP, 8);

        for(unsigned i = 0; i < 8; i++) copy(out->st[i], a + LEGACY_ST + 16 * i, 10);
    }

    if(used & XSTATE_SSE)
        for(unsigned i = 0; i < 16; i++) copy(out->zmm[i], a + LEGACY_XMM + 16 * i, 16);

    if(!(out->present & DOS64_VECTORS_AVX)) return;

    if(used & XSTATE_AVX)
        for(unsigned i = 0; i < 16; i++) copy(out->zmm[i] + 16, a + layout->offset[2] + 16 * i, 16);

    if(!(out->present & DOS64_VECTORS_AVX512)) return;

    if(used & XSTATE_OPMASK)
        for(unsigned i = 0; i < 8; i++) out->k[i] = get(a + layout->offset[5] + 8 * i, 8);

    if(used & XSTATE_ZMM_HI256)
        for(unsigned i = 0; i < 16; i++) copy(out->zmm[i] + 32, a + layout->offset[6] + 32 * i, 32);

    if(used & XSTATE_HI16_ZMM)
        for(unsigned i = 0; i < 16; i++) copy(out->zmm[16 + i], a + layout->offset[7] + 64 * i, 64);
}

bool xstate_write(const xstate_layout *layout, void *area, const dos64_debug_vectors *in)
{
    uint8_t *a    = area;
    uint32_t mask = layout->mxcsr_mask ? layout->mxcsr_mask : DEFAULT_MASK;

    if(in->mxcsr & ~mask) return false;

    uint32_t present = xstate_present(layout);

    put(a + LEGACY_FCW, in->fcw, 2);
    put(a + LEGACY_FSW, in->fsw, 2);
    a[LEGACY_FTW] = in->ftw;
    put(a + LEGACY_FOP, in->fop, 2);
    put(a + LEGACY_FIP, in->fip, 8);
    put(a + LEGACY_FDP, in->fdp, 8);
    put(a + LEGACY_MXCSR, in->mxcsr, 4);

    for(unsigned i = 0; i < 8; i++)
    {
        copy(a + LEGACY_ST + 16 * i, in->st[i], 10);
        zero(a + LEGACY_ST + 16 * i + 10, 6);
    }

    for(unsigned i = 0; i < 16; i++) copy(a + LEGACY_XMM + 16 * i, in->zmm[i], 16);

    if(!layout->components) return true;

    if(present & DOS64_VECTORS_AVX)
        for(unsigned i = 0; i < 16; i++) copy(a + layout->offset[2] + 16 * i, in->zmm[i] + 16, 16);

    if(present & DOS64_VECTORS_AVX512)
    {
        for(unsigned i = 0; i < 8; i++) put(a + layout->offset[5] + 8 * i, in->k[i], 8);
        for(unsigned i = 0; i < 16; i++) copy(a + layout->offset[6] + 32 * i, in->zmm[i] + 32, 32);
        for(unsigned i = 0; i < 16; i++) copy(a + layout->offset[7] + 64 * i, in->zmm[16 + i], 64);
    }

    // Every component as written, none in its initial state; the rest of the header stays zero, as XRSTOR needs.
    put(a + XSTATE_LEGACY_SIZE, layout->components, 8);
    return true;
}