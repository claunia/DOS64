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
 * @file keys_tests.cpp
 * @brief Unit tests for lib/shell's key names.
 */

#include <gtest/gtest.h>

#include <shell/keys.h>

namespace
{

shell_key key(const char *text)
{
    shell_key k{};
    size_t    used = 0;

    EXPECT_TRUE(shell_key_parse(text, &k, &used)) << text;
    return k;
}

bool bad(const char *text)
{
    shell_key k;
    size_t    used;

    return !shell_key_parse(text, &k, &used);
}

}  // namespace

TEST(ShellKeys, Names)
{
    EXPECT_EQ(key("F1").code, SHELL_KEY_EXTENDED + 59u);
    EXPECT_EQ(key("f10").word, 0x4400u);
    EXPECT_EQ(key("F12").code, SHELL_KEY_EXTENDED + 0x86u);
    EXPECT_EQ(key("Alt-F10").code, SHELL_KEY_EXTENDED + 0x71u);
    EXPECT_EQ(key("Shift-F1").code, SHELL_KEY_EXTENDED + 0x54u);
    EXPECT_EQ(key("Ctrl-F12").code, SHELL_KEY_EXTENDED + 0x8Au);
    EXPECT_EQ(key("Enter").word, 0x1C0Du);
    EXPECT_EQ(key("Ctrl-Enter").code, 10u);
    EXPECT_EQ(key("Esc").code, 27u);
    EXPECT_EQ(key("a").word, 0x1E61u);
    EXPECT_EQ(key("Ctrl-C").code, 3u);
    EXPECT_EQ(key("Alt-X").code, SHELL_KEY_EXTENDED + 0x2Du);
    EXPECT_EQ(key("Alt-1").code, SHELL_KEY_EXTENDED + 0x78u);
    EXPECT_EQ(key("Alt-0").code, SHELL_KEY_EXTENDED + 0x81u);
    EXPECT_EQ(key("5").word, 0x0635u);
    EXPECT_EQ(key("Up").code, SHELL_KEY_EXTENDED + 0x48u);
    EXPECT_EQ(key("Ctrl-PgUp").code, SHELL_KEY_EXTENDED + 0x84u);
    EXPECT_EQ(key("Shift-Tab").code, SHELL_KEY_EXTENDED + 0x0Fu);
}

TEST(ShellKeys, Codes)
{
    EXPECT_EQ(key("13").code, 13u);
    EXPECT_EQ(key("@59").code, SHELL_KEY_EXTENDED + 59u);

    shell_key k;
    size_t    used;

    ASSERT_TRUE(shell_key_parse("Enter [4]", &k, &used));
    EXPECT_EQ(used, 5u);
}

TEST(ShellKeys, Bad)
{
    EXPECT_TRUE(bad("Alt F10"));
    EXPECT_TRUE(bad("F13"));
    EXPECT_TRUE(bad("Shift-A"));
    EXPECT_TRUE(bad("Hyper-A"));
    EXPECT_TRUE(bad("@300"));
    EXPECT_TRUE(bad(""));
}

TEST(ShellKeys, Typed)
{
    EXPECT_EQ(shell_key_typed('x', 0x2D).code, (unsigned)'x');
    EXPECT_EQ(shell_key_typed(0, 0x3B).code, SHELL_KEY_EXTENDED + 0x3Bu);
}