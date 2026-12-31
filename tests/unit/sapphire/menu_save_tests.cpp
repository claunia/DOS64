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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file menu_save_tests.cpp
 * @brief The background a repainted pull-down keeps (menu_save.c, D527): the repaint's pixels where it drew, the
 *        desktop's everywhere else.
 */

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

#include "menu_save.h"

namespace
{
    /** A block of @p w by @p h pixels of @p bpp bytes, every byte set to @p value. */
    std::vector<uint8_t> block(int w, int h, int bpp, uint8_t value)
    {
        return std::vector<uint8_t>((size_t)w * (size_t)h * (size_t)bpp, value);
    }
}  // namespace

TEST(MenuSave, PixelsTheRepaintLeftAloneComeFromTheOldBackground)
{
    /* A 4 by 3 pull-down at display (10, 20): the repaint drew only the 2 by 2 block at its top right. */
    std::vector<uint8_t> fresh = block(4, 3, 1, 0xAA);  /* What the screen shows now: the pull-down's own pixels. */
    std::vector<uint8_t> old = block(4, 3, 1, 0x11);    /* The desktop, from before the pull-down was drawn. */

    menu_save_keep_old(fresh.data(), old.data(), 10, 20, 4, 3, 1, 12, 20, 2, 2);

    /* Row 0: columns 0 and 1 are the desktop, 2 and 3 the repaint. */
    EXPECT_EQ(fresh[0], 0x11);
    EXPECT_EQ(fresh[1], 0x11);
    EXPECT_EQ(fresh[2], 0xAA);
    EXPECT_EQ(fresh[3], 0xAA);
    /* Row 1 is the same. Row 2, below the repaint, is the desktop throughout. */
    EXPECT_EQ(fresh[4], 0x11);
    EXPECT_EQ(fresh[6], 0xAA);
    for(int i = 8; i < 12; i++) EXPECT_EQ(fresh[i], 0x11) << "byte " << i;
}

TEST(MenuSave, AFullRepaintKeepsTheFreshPixelsAll)
{
    std::vector<uint8_t> fresh = block(3, 2, 4, 0x5C);
    std::vector<uint8_t> old = block(3, 2, 4, 0x9D);

    menu_save_keep_old(fresh.data(), old.data(), 0, 0, 3, 2, 4, -100, -100, 1000, 1000);

    for(uint8_t v : fresh) EXPECT_EQ(v, 0x5C);
}

TEST(MenuSave, AnEmptyRepaintKeepsTheDesktopAll)
{
    std::vector<uint8_t> fresh = block(3, 2, 4, 0x5C);
    std::vector<uint8_t> old = block(3, 2, 4, 0x9D);

    menu_save_keep_old(fresh.data(), old.data(), 0, 0, 3, 2, 4, 0, 0, 0, 0);

    for(uint8_t v : fresh) EXPECT_EQ(v, 0x9D);
}

TEST(MenuSave, FourByteDisplayPixelsAreCopiedWhole)
{
    /* Two pixels of four bytes each, the second kept: only the first's four bytes come from the old block. */
    std::vector<uint8_t> fresh = {1, 2, 3, 4, 5, 6, 7, 8};
    std::vector<uint8_t> old = {10, 20, 30, 40, 50, 60, 70, 80};

    menu_save_keep_old(fresh.data(), old.data(), 0, 0, 2, 1, 4, 1, 0, 1, 1);

    EXPECT_EQ(fresh, (std::vector<uint8_t>{10, 20, 30, 40, 5, 6, 7, 8}));
}

TEST(MenuSave, ANothingToDoChangesNothing)
{
    std::vector<uint8_t> fresh = block(2, 2, 1, 0x33);
    std::vector<uint8_t> old = block(2, 2, 1, 0x44);

    menu_save_keep_old(nullptr, old.data(), 0, 0, 2, 2, 1, 0, 0, 0, 0);
    menu_save_keep_old(fresh.data(), nullptr, 0, 0, 2, 2, 1, 0, 0, 0, 0);
    menu_save_keep_old(fresh.data(), old.data(), 0, 0, 0, 2, 1, 0, 0, 0, 0);
    menu_save_keep_old(fresh.data(), old.data(), 0, 0, 2, 2, 0, 0, 0, 0, 0);

    for(uint8_t v : fresh) EXPECT_EQ(v, 0x33);
}
