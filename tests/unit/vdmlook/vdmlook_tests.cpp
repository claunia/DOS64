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
 * @file vdmlook_tests.cpp
 * @brief Tests of what the VDM's console shows of a text-mode program's font, palette and DAC (look.cpp).
 */

#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

#include "look.h"

namespace
{

/// A BIOS font of 16 lines where every line of character c is c, as the adapter keeps it, 32 bytes a character.
struct Fonts
{
    std::vector<uint8_t> rom, adapter, console, out;

    explicit Fonts(int height)
        : rom(256 * height), adapter(256 * VDM_FONT_STRIDE, 0xEE), console(256 * 16), out(256 * 16, 0xAA)
    {
        for(int c = 0; c < 256; c++)
        {
            for(int line = 0; line < height; line++)
            {
                rom[c * height + line]              = static_cast<uint8_t>(c);
                adapter[c * VDM_FONT_STRIDE + line] = static_cast<uint8_t>(c);
            }

            for(int line = 0; line < 16; line++) console[c * 16 + line] = static_cast<uint8_t>(255 - c);
        }
    }
};

}  // namespace

TEST(VdmLook, UnchangedFontIsTheConsolesOwn)
{
    Fonts fonts(16);

    VDM_LookFont(fonts.adapter.data(), 16, fonts.rom.data(), nullptr, fonts.console.data(), 16, fonts.out.data());

    EXPECT_EQ(fonts.out, fonts.console);
}

TEST(VdmLook, ChangedCharacterIsTheProgramsAlone)
{
    Fonts fonts(16);

    for(int line = 0; line < 16; line++) fonts.adapter[0xB3 * VDM_FONT_STRIDE + line] = 0x81;

    VDM_LookFont(fonts.adapter.data(), 16, fonts.rom.data(), nullptr, fonts.console.data(), 16, fonts.out.data());

    for(int c = 0; c < 256; c++)
        for(int line = 0; line < 16; line++)
            EXPECT_EQ(fonts.out[c * 16 + line], c == 0xB3 ? 0x81 : 255 - c) << c << " " << line;
}

TEST(VdmLook, NineDotReplacementIsTheBiosToo)
{
    Fonts                fonts(16);
    // 'M' replaced as the 9-dot font does it, then the end of the list.
    std::vector<uint8_t> alternates(1 + 16, 0x42);

    alternates[0] = 'M';
    alternates.push_back(0);

    for(int line = 0; line < 16; line++) fonts.adapter['M' * VDM_FONT_STRIDE + line] = 0x42;

    VDM_LookFont(fonts.adapter.data(), 16, fonts.rom.data(), alternates.data(), fonts.console.data(), 16,
                 fonts.out.data());

    EXPECT_EQ(fonts.out, fonts.console);
}

TEST(VdmLook, ShorterFontGetsBlankLinesBelow)
{
    Fonts fonts(14);

    for(int line = 0; line < 14; line++) fonts.adapter['A' * VDM_FONT_STRIDE + line] = 0xFF;

    VDM_LookFont(fonts.adapter.data(), 14, fonts.rom.data(), nullptr, fonts.console.data(), 16, fonts.out.data());

    for(int line = 0; line < 16; line++) EXPECT_EQ(fonts.out['A' * 16 + line], line < 14 ? 0xFF : 0) << line;

    EXPECT_EQ(fonts.out['B' * 16], 255 - 'B');
}

TEST(VdmLook, FontWithoutBiosIsAllTheProgramsAndTallerOneIsCut)
{
    Fonts                fonts(16);
    std::vector<uint8_t> out(256 * 8);

    VDM_LookFont(fonts.adapter.data(), 16, nullptr, nullptr, fonts.console.data(), 8, out.data());

    for(int c = 0; c < 256; c++)
        for(int line = 0; line < 8; line++) EXPECT_EQ(out[c * 8 + line], c);
}

TEST(VdmLook, PaletteKeepsTheConsolesUnchangedRegisters)
{
    uint8_t base[17], console[17], emulated[17], out[17];

    for(int i = 0; i < 17; i++)
    {
        base[i]     = static_cast<uint8_t>(i);
        emulated[i] = static_cast<uint8_t>(i);
        console[i]  = static_cast<uint8_t>(0x40 + i);
    }

    emulated[3]  = 0x3F;
    emulated[16] = 0x01;

    VDM_LookPalette(emulated, base, console, out);

    for(int i = 0; i < 17; i++) EXPECT_EQ(out[i], i == 3 ? 0x3F : i == 16 ? 0x01 : 0x40 + i) << i;
}

TEST(VdmLook, DacWidensTheProgramsEntries)
{
    std::vector<uint8_t> base(256 * 3, 0x10), console(256 * 3, 0x77), emulated(256 * 3, 0x10), out(256 * 3);

    emulated[5 * 3]     = 0x3F;
    emulated[5 * 3 + 1] = 0x00;
    emulated[5 * 3 + 2] = 0x20;

    VDM_LookDac(emulated.data(), base.data(), console.data(), out.data());

    EXPECT_EQ(out[5 * 3], 0xFF);
    EXPECT_EQ(out[5 * 3 + 1], 0x00);
    EXPECT_EQ(out[5 * 3 + 2], 0x82);
    EXPECT_EQ(out[4 * 3], 0x77);
    EXPECT_EQ(out[6 * 3 + 2], 0x77);
}

TEST(VdmLook, ChangedRangeSpansFirstToLast)
{
    std::vector<uint8_t> want(10 * 2, 0), shown(10 * 2, 0);
    size_t               first = 99, count = 99;

    EXPECT_FALSE(VDM_LookChanged(want.data(), shown.data(), 10, 2, first, count));
    EXPECT_EQ(first, 99U);

    want[3 * 2 + 1] = 1;
    want[7 * 2]     = 1;

    ASSERT_TRUE(VDM_LookChanged(want.data(), shown.data(), 10, 2, first, count));
    EXPECT_EQ(first, 3U);
    EXPECT_EQ(count, 5U);
}