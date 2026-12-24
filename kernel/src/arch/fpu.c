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
 * @file fpu.c
 * @brief The x87, SSE, AVX and AVX-512 state of programs.
 */

#include <base/string.h>

#include "arch/cpu.h"
#include "arch/fpu.h"
#include "arch/xstate.h"
#include "core/log.h"
#include "mm/kheap.h"

#define CR0_MP (1ULL << 1)
#define CR0_EM (1ULL << 2)
#define CR0_TS (1ULL << 3)
#define CR0_NE (1ULL << 5)

#define CR4_OSFXSR     (1ULL << 9)
#define CR4_OSXMMEXCPT (1ULL << 10)
#define CR4_OSXSAVE    (1ULL << 18)

#define FXSAVE_SIZE 512

static unsigned      features;
static uint64_t      xstate;  ///< XCR0, or 0 without XSAVE.
static size_t        state_size = FXSAVE_SIZE;
static uint8_t       initial[FXSAVE_SIZE] __attribute__((aligned(64)));  ///< For FXRSTOR without XSAVE.
static xstate_layout layout;  ///< Where a saved state keeps each register, for a debugger.

static inline uint64_t read_cr0(void)
{
    uint64_t value;

    __asm__ volatile("mov %%cr0, %0" : "=r"(value));

    return value;
}

static inline uint64_t read_cr4(void)
{
    uint64_t value;

    __asm__ volatile("mov %%cr4, %0" : "=r"(value));

    return value;
}

static inline void xsetbv(uint32_t index, uint64_t value)
{ __asm__ volatile("xsetbv" : : "c"(index), "a"((uint32_t)value), "d"((uint32_t)(value >> 32))); }

void fpu_init(void)
{
    uint32_t a, b, c, d, b7 = 0, c7, d7;

    cpuid(1, 0, &a, &b, &c, &d);

    uint32_t max;

    cpuid(0, 0, &max, &a, &a, &a);

    if(max >= 7) cpuid(7, 0, &a, &b7, &c7, &d7);

    // x87 and SSE: no emulation, native x87 errors, FXSAVE and SIMD exceptions.
    uint64_t cr0   = (read_cr0() & ~(CR0_EM | CR0_TS)) | CR0_MP | CR0_NE;
    uint64_t cr4   = read_cr4() | CR4_OSFXSR | CR4_OSXMMEXCPT;
    bool     xsave = (c >> 26) & 1;

    if(xsave) cr4 |= CR4_OSXSAVE;

    __asm__ volatile("mov %0, %%cr0\nmov %1, %%cr4" : : "r"(cr0), "r"(cr4) : "memory");

    if(xsave)
    {
        uint32_t supported_low, size, all, supported_high;

        cpuid(0xD, 0, &supported_low, &size, &all, &supported_high);

        uint64_t supported = (uint64_t)supported_high << 32 | supported_low;

        xstate = XSTATE_X87 | XSTATE_SSE;

        if(((c >> 28) & 1) && (supported & XSTATE_AVX))
        {
            xstate |= XSTATE_AVX;
            features |= FPU_AVX;

            if((b7 >> 5) & 1) features |= FPU_AVX2;

            if(((b7 >> 16) & 1) && (supported & XSTATE_AVX512) == XSTATE_AVX512)
            {
                xstate |= XSTATE_AVX512;
                features |= FPU_AVX512;
            }
        }

        xsetbv(0, xstate);

        // With XCR0 set, EBX gives the size of the state it enables; each component's subleaf, its offset.
        cpuid(0xD, 0, &a, &size, &c, &d);
        state_size        = size;
        layout.components = xstate;

        for(unsigned i = 2; i < 8; i++)
            if(xstate & (1ULL << i)) cpuid(0xD, i, &a, &layout.offset[i], &c, &d);
    }

    // The initial state FXRSTOR loads without XSAVE: what FNINIT and the default MXCSR give.
    uint32_t mxcsr = 0x1F80;

    __asm__ volatile("fninit\nldmxcsr %1\nfxsave64 %0" : "=m"(initial) : "m"(mxcsr) : "memory");
    base_memcpy(&layout.mxcsr_mask, initial + 28, sizeof(layout.mxcsr_mask));

    klog("cpu", "SSE%s%s%s for programs, %u bytes of state%s", features & FPU_AVX ? ", AVX" : "",
         features & FPU_AVX2 ? ", AVX2" : "", features & FPU_AVX512 ? ", AVX-512" : "", (unsigned)state_size,
         xsave ? " through XSAVE" : "");
}

unsigned fpu_features(void) { return features; }

size_t fpu_state_size(void) { return state_size; }

const xstate_layout *fpu_layout(void) { return &layout; }

void *fpu_alloc_state(void)
{
    // 64 bytes of room to align the area, and a word before it to find the block again.
    uint8_t *block = kmalloc(state_size + 64 + sizeof(void *));

    if(!block) return NULL;

    uintptr_t area = ((uintptr_t)block + sizeof(void *) + 63) & ~(uintptr_t)63;

    ((void **)area)[-1] = block;
    base_memset((void *)area, 0, state_size);

    return (void *)area;
}

void fpu_free_state(void *area)
{
    if(area) kfree(((void **)area)[-1]);
}

void fpu_save(void *area)
{
    if(xstate)
        __asm__ volatile("xsave64 (%0)" : : "r"(area), "a"((uint32_t)xstate), "d"((uint32_t)(xstate >> 32)) : "memory");
    else
        __asm__ volatile("fxsave64 (%0)" : : "r"(area) : "memory");
}

void fpu_restore(const void *area)
{
    if(xstate)
        __asm__ volatile("xrstor64 (%0)"
                         :
                         : "r"(area), "a"((uint32_t)xstate), "d"((uint32_t)(xstate >> 32))
                         : "memory");
    else
        __asm__ volatile("fxrstor64 (%0)" : : "r"(area) : "memory");
}

void fpu_reset(void)
{
    if(xstate)
    {
        // An XSAVE area whose header says every component is in its initial state: XRSTOR then loads the initial
        // x87 and AVX state, and MXCSR from the legacy area.
        static uint8_t clean[FXSAVE_SIZE + 64] __attribute__((aligned(64)));

        base_memcpy(clean, initial, FXSAVE_SIZE);
        base_memset(clean + FXSAVE_SIZE, 0, 64);
        fpu_restore(clean);
    }
    else
        fpu_restore(initial);
}

static void *kernel_area;  ///< The program's state while kernel code uses the registers.
static bool  kernel_using;

bool fpu_kernel_begin(void)
{
    if(!kernel_area && !(kernel_area = fpu_alloc_state())) return false;

    uint64_t flags = cpu_save_flags_and_disable();
    bool     taken = kernel_using;

    kernel_using = true;
    cpu_restore_flags(flags);

    if(taken) return false;

    fpu_save(kernel_area);
    fpu_reset();
    return true;
}

void fpu_kernel_end(void)
{
    fpu_restore(kernel_area);
    kernel_using = false;
}