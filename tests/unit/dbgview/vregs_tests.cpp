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
 * @file vregs_tests.cpp
 * @brief Tests of DEBUG's vector registers' text: .VR with and without a name, the registers pane's lines, and the
 * x87 registers' values.
 */

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include <gtest/gtest.h>

#include "vregs.h"

namespace
{

/** What .VR writes for @p name. */
std::string print(const dos64_debug_vectors &v, const char *name, bool *ok = nullptr)
{
    FILE *f = std::tmpfile();

    if(!f) return "";

    bool result = vr_print(&v, name, f);

    if(ok) *ok = result;

    std::string text;
    char        buffer[512];
    size_t      n;

    std::rewind(f);

    while((n = std::fread(buffer, 1, sizeof(buffer), f)) > 0) text.append(buffer, n);

    std::fclose(f);
    return text;
}

std::string line(const dos64_debug_vectors &v, size_t index)
{
    char text[64];

    return vr_line(&v, index, text, sizeof(text)) ? std::string(text) : std::string("<none>");
}

void put64(uint8_t *at, uint64_t value) { std::memcpy(at, &value, 8); }

void put_float(uint8_t *at, float value) { std::memcpy(at, &value, 4); }

/** A processor of SSE alone, with XMM1 = 1.0f, 2.0f, 3.0f, 4.0f from lane 0, and ST(0) = 3.0. */
dos64_debug_vectors sse()
{
    dos64_debug_vectors v = {};

    v.present = DOS64_VECTORS_X87 | DOS64_VECTORS_SSE;
    v.fcw     = 0x037F;
    v.mxcsr   = 0x1F80;
    put_float(v.zmm[1], 1.0f);
    put_float(v.zmm[1] + 4, 2.0f);
    put_float(v.zmm[1] + 8, 3.0f);
    put_float(v.zmm[1] + 12, 4.0f);
    put64(v.st[0], 0xC000000000000000);
    v.st[0][8] = 0x00, v.st[0][9] = 0x40;
    return v;
}

TEST(VectorRegisters, Extended)
{
    uint8_t bytes[10] = {};

    EXPECT_EQ(vr_extended(bytes), 0.0);

    put64(bytes, 0x8000000000000000);
    bytes[8] = 0xFF, bytes[9] = 0x3F;  // 1.0
    EXPECT_EQ(vr_extended(bytes), 1.0);

    bytes[9] = 0xBF;  // -1.0
    EXPECT_EQ(vr_extended(bytes), -1.0);

    bytes[8] = 0xFF, bytes[9] = 0x7F;  // Infinity
    EXPECT_TRUE(std::isinf(vr_extended(bytes)));

    put64(bytes, 0xC000000000000000);  // A quiet NaN
    EXPECT_TRUE(std::isnan(vr_extended(bytes)));
}

TEST(VectorRegisters, PrintsAllOfAnSseProcessor)
{
    std::string text = print(sse(), "");

    EXPECT_NE(text.find("FCW 037F  FSW 0000  FTW 00  FOP 0000\nFIP 0000000000000000  FDP 0000000000000000\n"),
              std::string::npos);
    EXPECT_NE(text.find("ST0   4000 C000000000000000  3\n"), std::string::npos);
    EXPECT_NE(text.find("MXCSR 1F80\n"), std::string::npos);
    EXPECT_NE(text.find("XMM1  40800000 40400000 40000000 3F800000\n"), std::string::npos);
    EXPECT_NE(text.find("XMM15 "), std::string::npos);
    EXPECT_EQ(text.find("YMM"), std::string::npos);
    EXPECT_EQ(text.find("K0"), std::string::npos);

    // Every line fits 80 columns.
    size_t start = 0, end;

    while((end = text.find('\n', start)) != std::string::npos)
    {
        EXPECT_LE(end - start, 79u) << text.substr(start, end - start);
        start = end + 1;
    }
}

TEST(VectorRegisters, PrintsTheWidestRegisters)
{
    dos64_debug_vectors v = sse();

    v.present |= DOS64_VECTORS_AVX;
    put64(v.zmm[2] + 24, 0x1122334455667788);

    std::string text = print(v, "");

    EXPECT_NE(text.find("YMM2  11223344 55667788 00000000 00000000 00000000 00000000 00000000 00000000\n"),
              std::string::npos);
    EXPECT_EQ(text.find("XMM"), std::string::npos);

    v.present |= DOS64_VECTORS_AVX512;
    v.k[3] = 0xFF;
    put64(v.zmm[31] + 56, 0xAABBCCDD00000000);
    text = print(v, "");
    EXPECT_NE(text.find("ZMM31 AABBCCDD 00000000"), std::string::npos);
    EXPECT_NE(text.find("K3 00000000000000FF\n"), std::string::npos);
    EXPECT_EQ(text.find("YMM"), std::string::npos);
}

TEST(VectorRegisters, PrintsOneByName)
{
    dos64_debug_vectors v  = sse();
    bool                ok = false;

    EXPECT_EQ(print(v, "xmm1", &ok), "XMM1  40800000 40400000 40000000 3F800000\n"
                                     "  float  4 3 2 1\n"
                                     "  double 512 2\n");
    EXPECT_TRUE(ok);
    EXPECT_EQ(print(v, "MXCSR"), "MXCSR 1F80\n");
    EXPECT_EQ(print(v, "ST0"), "ST0   4000 C000000000000000  3\n");

    // MMX register 0 is physical register 0: ST(1) when the top of the stack is 7.
    v.fsw = 7 << 11;
    put64(v.st[1], 0x0123456789ABCDEF);
    EXPECT_EQ(print(v, "mm0"), "MM0   0123456789ABCDEF\n");

    EXPECT_EQ(print(v, "YMM0"), "The processor has no YMM registers\n");
    EXPECT_EQ(print(v, "K1"), "The processor has no K registers\n");

    print(v, "XMM16", &ok);
    EXPECT_FALSE(ok);
    print(v, "ST8", &ok);
    EXPECT_FALSE(ok);
    print(v, "RAX", &ok);
    EXPECT_FALSE(ok);
    print(v, "XMM1X", &ok);
    EXPECT_FALSE(ok);

    v.present |= DOS64_VECTORS_AVX | DOS64_VECTORS_AVX512;
    print(v, "XMM16", &ok);
    EXPECT_TRUE(ok);
}

TEST(VectorRegisters, PaneLines)
{
    dos64_debug_vectors v = sse();

    EXPECT_EQ(vr_lines(&v), 15u + 16 * 2);
    EXPECT_EQ(line(v, 0), " FCW   037F");
    EXPECT_EQ(line(v, 4), " FIP   0000000000000000");
    EXPECT_EQ(line(v, 6), " ST0   3");
    EXPECT_EQ(line(v, 14), " MXCSR 1F80");
    EXPECT_EQ(line(v, 17), " XMM1  4080000040400000");
    EXPECT_EQ(line(v, 18), "       400000003F800000");
    EXPECT_EQ(line(v, vr_lines(&v)), "<none>");

    v.present |= DOS64_VECTORS_AVX | DOS64_VECTORS_AVX512;
    v.k[7] = 1;
    EXPECT_EQ(vr_lines(&v), 15u + 32 * 8 + 8);
    EXPECT_EQ(line(v, 15 + 31 * 8), " ZMM31 0000000000000000");
    EXPECT_EQ(line(v, vr_lines(&v) - 1), " K7    0000000000000001");

    for(size_t i = 0; i < vr_lines(&v); i++) EXPECT_LE(line(v, i).size(), 23u) << i;
}

}  // namespace