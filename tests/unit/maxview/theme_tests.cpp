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
 * @file theme_tests.cpp
 * @brief Unit tests for MAXVIEW's system theme (D269): ui_theme_from_system()'s mapping of the host's
 *        sap_theme.
 */

#include <cstring>

#include <gtest/gtest.h>

#include "schemes.h"

/** Compares two colours, for GoogleTest. Static: the other test files define the same operator for themselves. */
static bool operator==(const sap_colour &a, const sap_colour &b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

namespace
{

/* ----- The mapping. */

TEST(MaxviewTheme, FromSystemMapsEveryField)
{
    sap_theme sys;
    std::memset(&sys, 0, sizeof(sys));

    sys.text      = {1, 2, 3, 0xFF};
    sys.paper     = {4, 5, 6, 0xFF};
    sys.mnemonic  = {7, 8, 9, 0xFF};
    sys.highlight = {10, 11, 12, 0xFF};
    sys.shadow    = {13, 14, 15, 0xFF};

    sap_pattern *patterns[] = {&sys.desktop_pattern, &sys.face_pattern, &sys.title_pattern,
                               &sys.inactive_pattern, &sys.info_pattern, &sys.track_pattern};
    for(int p = 0; p < 6; p++)
        for(int i = 0; i < 8; i++)
            patterns[p]->rows[i] = (uint8_t)(p * 8 + i + 1);

    sys.desktop_fg = {20, 0, 0, 0xFF}; sys.desktop_bg = {21, 0, 0, 0xFF};
    sys.face_fg    = {22, 0, 0, 0xFF}; sys.face_bg    = {23, 0, 0, 0xFF};
    sys.title_fg   = {24, 0, 0, 0xFF}; sys.title_bg   = {25, 0, 0, 0xFF};
    sys.inactive_fg = {26, 0, 0, 0xFF}; sys.inactive_bg = {27, 0, 0, 0xFF};
    sys.info_fg    = {28, 0, 0, 0xFF}; sys.info_bg    = {29, 0, 0, 0xFF};
    sys.track_fg   = {30, 0, 0, 0xFF}; sys.track_bg   = {31, 0, 0, 0xFF};

    ui_theme t = ui_theme_from_system(&sys);

    EXPECT_EQ(t.text, sys.text);
    EXPECT_EQ(t.paper, sys.paper);
    EXPECT_EQ(t.mnemonic, sys.mnemonic);
    EXPECT_EQ(t.highlight, sys.highlight);
    EXPECT_EQ(t.shadow, sys.shadow);

    EXPECT_EQ(t.desktop.foreground, sys.desktop_fg);
    EXPECT_EQ(t.desktop.background, sys.desktop_bg);
    EXPECT_EQ(std::memcmp(t.desktop.pattern.rows, sys.desktop_pattern.rows, 8), 0);
    EXPECT_EQ(t.face.foreground, sys.face_fg);
    EXPECT_EQ(t.face.background, sys.face_bg);
    EXPECT_EQ(std::memcmp(t.face.pattern.rows, sys.face_pattern.rows, 8), 0);
    EXPECT_EQ(t.title.foreground, sys.title_fg);
    EXPECT_EQ(t.title.background, sys.title_bg);
    EXPECT_EQ(std::memcmp(t.title.pattern.rows, sys.title_pattern.rows, 8), 0);
    EXPECT_EQ(t.inactive.foreground, sys.inactive_fg);
    EXPECT_EQ(t.inactive.background, sys.inactive_bg);
    EXPECT_EQ(std::memcmp(t.inactive.pattern.rows, sys.inactive_pattern.rows, 8), 0);
    EXPECT_EQ(t.info.foreground, sys.info_fg);
    EXPECT_EQ(t.info.background, sys.info_bg);
    EXPECT_EQ(std::memcmp(t.info.pattern.rows, sys.info_pattern.rows, 8), 0);
    EXPECT_EQ(t.track.foreground, sys.track_fg);
    EXPECT_EQ(t.track.background, sys.track_bg);
    EXPECT_EQ(std::memcmp(t.track.pattern.rows, sys.track_pattern.rows, 8), 0);
}

TEST(MaxviewTheme, DialogTitleDerivesFromTextAndPaper)
{
    sap_theme sys;
    std::memset(&sys, 0, sizeof(sys));

    sys.text  = {1, 2, 3, 0xFF};
    sys.paper = {4, 5, 6, 0xFF};

    ui_theme t = ui_theme_from_system(&sys);

    /* GEM's lightest dither, density 1, in the text colour on the paper colour: what ViewMAX's Color
     *  scheme — the default theme — had for dialog title bars. */
    const uint8_t lightest[8] = {0x44, 0x00, 0x11, 0x00, 0x44, 0x00, 0x11, 0x00};
    EXPECT_EQ(std::memcmp(t.dialog_title.pattern.rows, lightest, 8), 0);
    EXPECT_EQ(t.dialog_title.foreground, sys.text);
    EXPECT_EQ(t.dialog_title.background, sys.paper);
}

}  // namespace
