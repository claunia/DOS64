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
 * @file xstate_tests.cpp
 * @brief Unit tests for the vector registers in a saved FXSAVE or XSAVE area: where each is, the components in their
 * initial state, writing them back and the MXCSR check.
 */

#include <gtest/gtest.h>

#include <cstring>

extern "C"
{
#include "arch/xstate.h"
}

namespace
{

/// The standard layout of a processor with AVX-512, as CPUID 0Dh gives it.
xstate_layout avx512()
{
    xstate_layout layout = {};

    layout.components = XSTATE_X87 | XSTATE_SSE | XSTATE_AVX | XSTATE_AVX512;
    layout.offset[2]  = 576;
    layout.offset[5]  = 1088;
    layout.offset[6]  = 1152;
    layout.offset[7]  = 1664;
    layout.mxcsr_mask = 0xFFFF;
    return layout;
}

constexpr size_t AREA = 2688;

void put64(uint8_t *at, uint64_t value) { std::memcpy(at, &value, 8); }

uint64_t get64(const uint8_t *at)
{
    uint64_t value;

    std::memcpy(&value, at, 8);
    return value;
}

TEST(Xstate, Present)
{
    xstate_layout fx = {}, avx = {}, all = avx512();

    avx.components = XSTATE_X87 | XSTATE_SSE | XSTATE_AVX;
    EXPECT_EQ(xstate_present(&fx), unsigned(DOS64_VECTORS_X87 | DOS64_VECTORS_SSE));
    EXPECT_EQ(xstate_present(&avx), unsigned(DOS64_VECTORS_X87 | DOS64_VECTORS_SSE | DOS64_VECTORS_AVX));
    EXPECT_EQ(xstate_present(&all),
              unsigned(DOS64_VECTORS_X87 | DOS64_VECTORS_SSE | DOS64_VECTORS_AVX | DOS64_VECTORS_AVX512));
}

TEST(Xstate, ReadsAnFxsaveArea)
{
    xstate_layout       fx = {};
    alignas(64) uint8_t area[512];
    dos64_debug_vectors v;

    std::memset(area, 0, sizeof(area));
    area[0] = 0x7F, area[1] = 0x03;  // FCW
    area[2] = 0x00, area[3] = 0x38;  // FSW, TOP 7
    area[4] = 0x80;                  // FTW
    area[6] = 0xDD, area[7] = 0x01;  // FOP
    put64(area + 8, 0x401000);
    put64(area + 16, 0x402000);
    area[24] = 0xA0, area[25] = 0x1F;  // MXCSR
    put64(area + 32, 0xC000000000000000);
    area[40] = 0x00, area[41] = 0x40;  // ST(0) is 3.0
    put64(area + 160 + 16 * 15, 0x1122334455667788);
    put64(area + 160 + 16 * 15 + 8, 0x99AABBCCDDEEFF00);

    xstate_read(&fx, area, &v);
    EXPECT_EQ(v.present, unsigned(DOS64_VECTORS_X87 | DOS64_VECTORS_SSE));
    EXPECT_EQ(v.fcw, 0x037F);
    EXPECT_EQ(v.fsw, 0x3800);
    EXPECT_EQ(v.ftw, 0x80);
    EXPECT_EQ(v.fop, 0x01DD);
    EXPECT_EQ(v.fip, 0x401000u);
    EXPECT_EQ(v.fdp, 0x402000u);
    EXPECT_EQ(v.mxcsr, 0x1FA0u);
    EXPECT_EQ(get64(v.st[0]), 0xC000000000000000u);
    EXPECT_EQ(v.st[0][9], 0x40);
    EXPECT_EQ(get64(v.zmm[15]), 0x1122334455667788u);
    EXPECT_EQ(get64(v.zmm[15] + 8), 0x99AABBCCDDEEFF00u);
    EXPECT_EQ(get64(v.zmm[15] + 16), 0u);
}

TEST(Xstate, ReadsEachComponentOfAnXsaveArea)
{
    xstate_layout       layout = avx512();
    alignas(64) uint8_t area[AREA];
    dos64_debug_vectors v;

    std::memset(area, 0, sizeof(area));
    put64(area + 512, layout.components);  // XSTATE_BV: all in use.
    put64(area + 160, 1);                  // XMM0
    put64(area + 576 + 16 * 3, 2);         // YMM3's upper half
    put64(area + 1088 + 8 * 7, 0xFFFF);    // K7
    put64(area + 1152 + 32 * 15 + 24, 3);  // ZMM15's last quadword
    put64(area + 1664 + 64 * 15 + 56, 4);  // ZMM31's last quadword

    xstate_read(&layout, area, &v);
    EXPECT_EQ(get64(v.zmm[0]), 1u);
    EXPECT_EQ(get64(v.zmm[3] + 16), 2u);
    EXPECT_EQ(v.k[7], 0xFFFFu);
    EXPECT_EQ(get64(v.zmm[15] + 56), 3u);
    EXPECT_EQ(get64(v.zmm[31] + 56), 4u);
}

TEST(Xstate, ComponentsInTheirInitialStateReadAsZero)
{
    xstate_layout       layout = avx512();
    alignas(64) uint8_t area[AREA];
    dos64_debug_vectors v;

    // What XSAVE left there need not be the registers: XSTATE_BV says only MXCSR and the rest of SSE are in use.
    std::memset(area, 0xAA, sizeof(area));
    std::memset(area + 512, 0, 64);
    put64(area + 512, XSTATE_SSE);
    area[24] = 0x80, area[25] = 0x1F, area[26] = 0, area[27] = 0;

    xstate_read(&layout, area, &v);
    EXPECT_EQ(v.fcw, 0x037F);
    EXPECT_EQ(v.fsw, 0);
    EXPECT_EQ(v.ftw, 0);
    EXPECT_EQ(v.mxcsr, 0x1F80u);
    EXPECT_EQ(get64(v.st[3]), 0u);
    EXPECT_EQ(get64(v.zmm[0]), 0xAAAAAAAAAAAAAAAAu);
    EXPECT_EQ(get64(v.zmm[0] + 16), 0u);
    EXPECT_EQ(v.k[0], 0u);
    EXPECT_EQ(get64(v.zmm[20]), 0u);
}

TEST(Xstate, WritesEveryComponentBack)
{
    xstate_layout       layout = avx512();
    alignas(64) uint8_t area[AREA];
    dos64_debug_vectors in = {}, out;

    xstate_initial(&layout, area);
    in.fcw   = 0x027F;
    in.mxcsr = 0x1FC0;  // DAZ, which this processor has.
    for(unsigned r = 0; r < 32; r++)
        for(unsigned b = 0; b < 64; b++) in.zmm[r][b] = (uint8_t)(r * 64 + b);
    for(unsigned i = 0; i < 8; i++) in.k[i] = 0x100 + i;
    in.st[2][9] = 0x3F;

    ASSERT_TRUE(xstate_write(&layout, area, &in));
    EXPECT_EQ(get64(area + 512), layout.components);
    EXPECT_EQ(get64(area + 520), 0u);  // XCOMP_BV: the standard form.
    EXPECT_EQ(area[576], in.zmm[0][16]);
    EXPECT_EQ(area[1152], in.zmm[0][32]);
    EXPECT_EQ(area[1664], in.zmm[16][0]);

    xstate_read(&layout, area, &out);
    EXPECT_EQ(out.fcw, 0x027F);
    EXPECT_EQ(out.mxcsr, 0x1FC0u);
    EXPECT_EQ(out.st[2][9], 0x3F);
    EXPECT_EQ(std::memcmp(out.zmm, in.zmm, sizeof(in.zmm)), 0);
    EXPECT_EQ(std::memcmp(out.k, in.k, sizeof(in.k)), 0);
}

TEST(Xstate, WritesOnlyWhatTheLayoutHas)
{
    xstate_layout       fx = {};
    alignas(64) uint8_t area[512];
    dos64_debug_vectors in = {}, out;

    xstate_initial(&fx, area);
    std::memset(in.zmm, 0x55, sizeof(in.zmm));
    in.mxcsr = 0x1F80;

    ASSERT_TRUE(xstate_write(&fx, area, &in));
    xstate_read(&fx, area, &out);
    EXPECT_EQ(get64(out.zmm[15] + 8), 0x5555555555555555u);
    EXPECT_EQ(get64(out.zmm[15] + 16), 0u);
    EXPECT_EQ(get64(out.zmm[16]), 0u);
}

TEST(Xstate, RefusesMxcsrBitsTheProcessorLacks)
{
    xstate_layout       layout = avx512(), old = {};
    alignas(64) uint8_t area[AREA];
    dos64_debug_vectors in = {};

    xstate_initial(&layout, area);
    in.mxcsr = 0x10000;
    EXPECT_FALSE(xstate_write(&layout, area, &in));
    EXPECT_EQ(get64(area + 512), 0u);  // Nothing changed.

    // Without a mask from FXSAVE, DAZ is not there.
    xstate_initial(&old, area);
    in.mxcsr = 0x1FC0;
    EXPECT_FALSE(xstate_write(&old, area, &in));
}

TEST(Xstate, InitialState)
{
    xstate_layout       layout = avx512();
    alignas(64) uint8_t area[AREA];
    dos64_debug_vectors v;

    std::memset(area, 0xAA, sizeof(area));
    xstate_initial(&layout, area);
    EXPECT_EQ(get64(area + 512), 0u);  // Every component initial: XRSTOR loads its defaults.

    xstate_read(&layout, area, &v);
    EXPECT_EQ(v.fcw, 0x037F);
    EXPECT_EQ(v.mxcsr, 0x1F80u);
    EXPECT_EQ(get64(v.zmm[0]), 0u);
    EXPECT_EQ(get64(v.zmm[31] + 56), 0u);
}

}  // namespace