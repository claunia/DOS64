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

namespace
{
std::string set(const std::string &text, const char *section, const char *key, const char *value)
{
    char   out[4096];
    size_t n = shell_ini_set(text.data(), text.size(), section, key, value, false, out, sizeof(out));

    return std::string(out, n);
}
}  // namespace

TEST(ShellIniSet, ReplacesAKeyInItsPlace)
{
    std::string text = "; mine\r\n[shares]\r\nA = C:\\A\r\nb=C:\\B\r\n\r\n[users]\r\nx=y\r\n";

    EXPECT_EQ(set(text, "SHARES", "B", "D:\\NEW"),
              "; mine\r\n[shares]\r\nA = C:\\A\r\nB=D:\\NEW\r\n\r\n[users]\r\nx=y\r\n");
}

TEST(ShellIniSet, AddsAfterTheSectionsLastKey)
{
    std::string text = "[shares]\r\nA=C:\\A\r\n; a comment\r\n\r\n[users]\r\nx=y\r\n";

    EXPECT_EQ(set(text, "shares", "C", "C:\\C"),
              "[shares]\r\nA=C:\\A\r\n; a comment\r\nC=C:\\C\r\n\r\n[users]\r\nx=y\r\n");

    // A section of nothing but its header.
    EXPECT_EQ(set("[remarks]\r\n[users]\r\n", "remarks", "A", "text"), "[remarks]\r\nA=text\r\n[users]\r\n");
}

TEST(ShellIniSet, AddsAMissingSectionAtTheEnd)
{
    EXPECT_EQ(set("[server]\r\nname=X\r\n", "encrypt", "A", "yes"), "[server]\r\nname=X\r\n\r\n[encrypt]\r\nA=yes\r\n");
    EXPECT_EQ(set("[server]\r\nname=X", "shares", "A", "C:\\A"), "[server]\r\nname=X\r\n\r\n[shares]\r\nA=C:\\A\r\n");
    EXPECT_EQ(set("", "shares", "A", "C:\\A"), "[shares]\r\nA=C:\\A\r\n");
}

TEST(ShellIniSet, RemovesAKeyAndLeavesTheRest)
{
    std::string text = "[shares]\r\nA=C:\\A\r\nB=C:\\B\r\n[remarks]\r\nB=b\r\n";

    EXPECT_EQ(set(text, "shares", "b", nullptr), "[shares]\r\nA=C:\\A\r\n[remarks]\r\nB=b\r\n");
    EXPECT_EQ(set(text, "shares", "Z", nullptr), text);

    // The same key in another section is another key.
    EXPECT_EQ(set(text, "remarks", "A", nullptr), text);
}

TEST(ShellIniSet, WritesSpacedKeysAsTheFileHasThem)
{
    char        out[256];
    std::string text = "[mixer]\r\nnosound = on\r\n";
    size_t      n    = shell_ini_set(text.data(), text.size(), "mixer", "nosound", "off", true, out, sizeof(out));

    EXPECT_EQ(std::string(out, n), "[mixer]\r\nnosound = off\r\n");
}

TEST(ShellIniSet, FailsWhenItDoesNotFit)
{
    char out[8];

    EXPECT_EQ(shell_ini_set("[a]\r\n", 5, "a", "key", "value", false, out, sizeof(out)), 0u);
}