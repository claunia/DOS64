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
 * @file comp_image_tests.cpp
 * @brief Make EXE File's image: a runtime's PE32+ image with the program's section added after its last section, its
 *        headers set, the section opened again from the file and its program run.
 */

#include "comp_helpers.h"

#include <gtest/gtest.h>

static uint32_t rd32(const std::vector<uint8_t> &v, size_t at)
{ return v[at] | v[at + 1] << 8 | v[at + 2] << 16 | (uint32_t)v[at + 3] << 24; }

static uint16_t rd16(const std::vector<uint8_t> &v, size_t at) { return (uint16_t)(v[at] | v[at + 1] << 8); }

static void wr32(std::vector<uint8_t> &v, size_t at, uint32_t x)
{
    for(int i = 0; i < 4; i++) v[at + i] = (uint8_t)(x >> (8 * i));
}

static void wr16(std::vector<uint8_t> &v, size_t at, uint16_t x)
{
    v[at]     = (uint8_t)x;
    v[at + 1] = (uint8_t)(x >> 8);
}

/** A runtime's image as the SDK links one: .text, .data and .reloc, 4 KB sections, 512-byte file alignment. */
static std::vector<uint8_t> fake_runtime()
{
    std::vector<uint8_t> f(0x400 + 3 * 0x200, 0);
    f[0] = 'M';
    f[1] = 'Z';
    wr32(f, 0x3C, 0x80);
    memcpy(&f[0x80], "PE\0\0", 4);
    size_t coff = 0x84, opt = 0x98;
    wr16(f, coff, 0x8664);
    wr16(f, coff + 2, 3);
    wr16(f, coff + 16, 240);
    wr16(f, opt, 0x20B);
    wr32(f, opt + 4, 0x200);    // SizeOfCode
    wr32(f, opt + 32, 0x1000);  // SectionAlignment
    wr32(f, opt + 36, 0x200);   // FileAlignment
    wr32(f, opt + 56, 0x4000);  // SizeOfImage
    wr32(f, opt + 60, 0x400);   // SizeOfHeaders
    const char *names[] = {".text", ".data", ".reloc"};
    for(int i = 0; i < 3; i++)
    {
        size_t s = opt + 240 + (size_t)i * 40;
        memcpy(&f[s], names[i], strlen(names[i]));
        wr32(f, s + 8, 0x100);
        wr32(f, s + 12, 0x1000 + 0x1000 * (uint32_t)i);
        wr32(f, s + 16, 0x200);
        wr32(f, s + 20, 0x400 + 0x200 * (uint32_t)i);
        wr32(f, s + 36, i == 0 ? 0x60000020 : 0x40000040);
    }
    return f;
}

TEST(CompImage, SectionAddedAfterTheRuntimes)
{
    std::vector<uint8_t> rt = fake_runtime(), section(1000);
    for(size_t i = 0; i < section.size(); i++) section[i] = (uint8_t)i;
    uint8_t *exe  = nullptr;
    size_t   size = 0;
    ASSERT_TRUE(rbx_make_exe(rt.data(), rt.size(), section.data(), section.size(), &exe, &size));
    std::vector<uint8_t> out(exe, exe + size);
    free(exe);
    size_t opt = 0x98, s = opt + 240 + 3 * 40;
    EXPECT_EQ(rd16(out, 0x84 + 2), 4);
    EXPECT_EQ(std::string(reinterpret_cast<const char *>(&out[s])), ".rbprog");
    EXPECT_EQ(rd32(out, s + 8), 1000u);         // VirtualSize
    EXPECT_EQ(rd32(out, s + 12), 0x4000u);      // after .reloc
    EXPECT_EQ(rd32(out, s + 16), 0x400u);       // SizeOfRawData
    EXPECT_EQ(rd32(out, s + 20), 0xA00u);       // at the file's end
    EXPECT_EQ(rd32(out, s + 36), 0x60000020u);  // code, executable, readable
    EXPECT_EQ(rd32(out, opt + 56), 0x5000u);    // SizeOfImage
    EXPECT_EQ(rd32(out, opt + 4), 0x600u);      // SizeOfCode
    EXPECT_NE(rd32(out, opt + 64), 0u);         // CheckSum
    EXPECT_EQ(out.size(), 0xE00u);
    EXPECT_EQ(memcmp(&out[0xA00], section.data(), section.size()), 0);
    // The runtime's sections stay where they were
    EXPECT_EQ(memcmp(&out[0x400], &rt[0x400], 0x600), 0);
    // A runtime that holds a program already is refused
    EXPECT_FALSE(rbx_make_exe(out.data(), out.size(), section.data(), section.size(), &exe, &size));
}

TEST(CompImage, RefusesWhatIsNotARuntime)
{
    std::vector<uint8_t> rt = fake_runtime(), section(16);
    uint8_t             *exe;
    size_t               size;
    std::vector<uint8_t> bad = rt;
    bad[0]                   = 'X';
    EXPECT_FALSE(rbx_make_exe(bad.data(), bad.size(), section.data(), section.size(), &exe, &size));
    bad = rt;
    wr16(bad, 0x84, 0x14C);  // i386
    EXPECT_FALSE(rbx_make_exe(bad.data(), bad.size(), section.data(), section.size(), &exe, &size));
    bad = rt;
    wr32(bad, 0x98 + 60, 0x200);  // no room for another section header
    EXPECT_FALSE(rbx_make_exe(bad.data(), bad.size(), section.data(), section.size(), &exe, &size));
}

TEST(CompImage, ProgramRunsFromTheExecutable)
{
    const std::string text = "x# = 1\nFOR i% = 1 TO 10: x# = x# * 2: NEXT\nPRINT \"Compiled\"; x#\n";
    rbf_program      *p    = rbf_program_new();
    rbf_program_load(p, text.data(), text.size());
    rbir_program *ir = nullptr;
    rbc_error     err;
    ASSERT_TRUE(rbc_check(p, &ir, &err));
    std::vector<uint8_t> section = compile_program(ir, p, rbx_options{}), rt = fake_runtime();
    ASSERT_FALSE(section.empty());
    uint8_t *exe  = nullptr;
    size_t   size = 0;
    ASSERT_TRUE(rbx_make_exe(rt.data(), rt.size(), section.data(), section.size(), &exe, &size));
    // The section as the runtime finds it: by its header in the section table
    std::vector<uint8_t> out(exe, exe + size);
    free(exe);
    size_t               s = 0x98 + 240 + 3 * 40;
    std::vector<uint8_t> found(out.begin() + rd32(out, s + 20), out.begin() + rd32(out, s + 20) + rd32(out, s + 8));
    TestHost             h;
    EXPECT_EQ(run_section(found, p, h, false), "Compiled 1024\n");
    rbir_program_free(ir);
    rbf_program_free(p);
}