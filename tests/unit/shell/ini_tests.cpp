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
 * @file ini_tests.cpp
 * @brief Unit tests for lib/shell's 4DOS.INI reading.
 */

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <shell/ini.h>

namespace
{

struct Directive
{
    std::string section, name, value;
    unsigned    line;
};

std::vector<Directive> parse(const std::string &text, size_t stop_after = 1000)
{
    std::vector<Directive> found;

    shell_ini_parse(
        text.data(), text.size(),
        [](void *context, const char *section, const char *name, const char *value, unsigned line)
        {
            auto *list = static_cast<std::vector<Directive> *>(context);

            list->push_back({section, name, value, line});
            return true;
        },
        &found);

    if(found.size() > stop_after) found.resize(stop_after);

    return found;
}

}  // namespace

TEST(ShellIni, Directives)
{
    auto found = parse("; a comment\r\n"
                       "Environment = 2048     ;set standard environment size\r\n"
                       "\r\n"
                       "  BatchEcho=No\r\n"
                       "[Primary]\r\n"
                       "ScreenRows = 25\r\n"
                       "[secondary]\n"
                       "ScreenRows = 50\n"
                       "[4dos]\n"
                       "Flag\n"
                       "\x1A");

    ASSERT_EQ(found.size(), 5u);
    EXPECT_EQ(found[0].section, "4DOS");
    EXPECT_EQ(found[0].name, "Environment");
    EXPECT_EQ(found[0].value, "2048     ;set standard environment size");
    EXPECT_EQ(found[0].line, 2u);
    EXPECT_EQ(found[1].name, "BatchEcho");
    EXPECT_EQ(found[1].value, "No");
    EXPECT_EQ(found[2].section, "Primary");
    EXPECT_EQ(found[3].section, "secondary");
    EXPECT_EQ(found[3].value, "50");
    EXPECT_EQ(found[4].section, "4DOS") << "the global section, whatever its case";
    EXPECT_EQ(found[4].name, "Flag");
    EXPECT_EQ(found[4].value, "");
}

TEST(ShellIni, Values)
{
    char value[] = "2048     ;set standard environment size";

    shell_ini_uncomment(value);
    EXPECT_STREQ(value, "2048");

    char path[] = "C:\\A;B";

    shell_ini_uncomment(path);
    EXPECT_STREQ(path, "C:\\A;B") << "a ; without a blank before it is part of the value";

    bool b = false;

    EXPECT_TRUE(shell_ini_bool("Yes", &b));
    EXPECT_TRUE(b);
    EXPECT_TRUE(shell_ini_bool("off", &b));
    EXPECT_FALSE(b);
    EXPECT_FALSE(shell_ini_bool("maybe", &b));

    char c = 0;

    EXPECT_TRUE(shell_ini_char("^", &c));
    EXPECT_EQ(c, '^');
    EXPECT_TRUE(shell_ini_char("24", &c));
    EXPECT_EQ(c, 24);
    EXPECT_FALSE(shell_ini_char("ab", &c));
    EXPECT_FALSE(shell_ini_char("", &c));
}