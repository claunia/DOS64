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
 * @file vectest.c
 * @brief What DEBUG's vector registers are tried on: known values in them at an INT 3; the failure mask goes to AUX.
 *
 * It finds which registers the system enabled (CPUID and XCR0), sets ST(0) to 1.5, MXCSR to 9F80h (flush to zero),
 * XMM0 to the bytes 00h to 0Fh, XMM15 to the floats 1, 2, 3 and 4, and, where they are, YMM1 to the bytes 10h to 2Fh,
 * ZMM2 to the bytes 40h to 7Fh, ZMM31 to 80h to BFh and K1 to A5A5h, then stops at an INT 3 with the registers found in
 * RAX: 1 for AVX, 2 for AVX-512. Run on, it checks that the registers kept their values.
 */

#include "dos64.h"

#define HAS_AVX    1
#define HAS_AVX512 2

static uint8_t     bytes[256] __attribute__((aligned(64)));
static uint8_t     back[64] __attribute__((aligned(64)));
static const float floats[4] __attribute__((aligned(16))) = {1.0f, 2.0f, 3.0f, 4.0f};
static const float one_and_half                           = 1.5f;
static uint32_t    mxcsr                                  = 0x9F80;

static unsigned enabled(void)
{
    uint32_t a, b, c, d;

    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(1), "c"(0));

    // OSXSAVE and AVX, then what XCR0 enables.
    if(!(c & (1u << 27)) || !(c & (1u << 28))) return 0;

    uint32_t low, high;

    __asm__ volatile("xgetbv" : "=a"(low), "=d"(high) : "c"(0));

    if((low & 6) != 6) return 0;

    unsigned found = HAS_AVX;

    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(7), "c"(0));

    if((b & (1u << 16)) && (low & 0xE0) == 0xE0) found |= HAS_AVX512;

    return found;
}

int main(dos64_pib *pib)
{
    (void)pib;

    unsigned found  = enabled();
    int      failed = 0;

    for(unsigned i = 0; i < sizeof(bytes); i++) bytes[i] = (uint8_t)i;

    __asm__ volatile("fninit\n"
                     "flds %[half]\n"
                     "ldmxcsr %[mxcsr]\n"
                     "movdqa (%[bytes]), %%xmm0\n"
                     "movaps %[floats], %%xmm15\n"
                     :
                     : [half] "m"(one_and_half), [mxcsr] "m"(mxcsr), [bytes] "r"(bytes), [floats] "m"(floats)
                     : "xmm0", "xmm15", "memory");

    if(found & HAS_AVX) __asm__ volatile("vmovdqu 16(%0), %%ymm1\n" : : "r"(bytes) : "xmm1", "memory");

    if(found & HAS_AVX512)
        __asm__ volatile("vmovdqu64 64(%0), %%zmm2\n"
                         "vmovdqu64 128(%0), %%zmm31\n"
                         "mov $0xA5A5, %%eax\n"
                         "kmovw %%eax, %%k1\n"
                         :
                         : "r"(bytes)
                         : "rax", "xmm2", "memory");

    // DEBUG looks at them here; RAX says which there are.
    __asm__ volatile("int3" : : "a"((uint64_t)found) : "memory");

    __asm__ volatile("movdqu %%xmm0, (%0)" : : "r"(back) : "memory");

    for(unsigned i = 0; i < 16; i++)
        if(back[i] != i) failed |= 1 << 0;

    uint32_t now = 0;

    __asm__ volatile("stmxcsr %0" : "=m"(now));

    if(now != mxcsr) failed |= 1 << 1;

    if(found & HAS_AVX)
    {
        __asm__ volatile("vmovdqu %%ymm1, (%0)\nvzeroupper" : : "r"(back) : "memory");

        for(unsigned i = 0; i < 32; i++)
            if(back[i] != 16 + i) failed |= 1 << 2;
    }

    if(found & HAS_AVX512)
    {
        __asm__ volatile("vmovdqu64 %%zmm2, (%0)\nvzeroupper" : : "r"(back) : "memory");

        for(unsigned i = 0; i < 64; i++)
            if(back[i] != 64 + i) failed |= 1 << 3;
    }

    return test_report("VECTEST.EXE", failed);
}