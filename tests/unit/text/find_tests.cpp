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
 * @file find_tests.cpp
 * @brief Unit tests for FIND's command line and search in lib/text.
 */

#include <cstring>
#include <string>

#include <gtest/gtest.h>

#include <text/find.h>

static bool has(const char *text, const char *string, bool ignore_case = false)
{
    text_line line = {text, strlen(text)};

    return find_in_line(&line, string, strlen(string), ignore_case, nullptr);
}

TEST(TextFind, Search)
{
    EXPECT_TRUE(has("Pencil Sharpener", "Sharp"));
    EXPECT_FALSE(has("Pencil Sharpener", "sharp"));
    EXPECT_TRUE(has("Pencil Sharpener", "sharp", true));
    EXPECT_TRUE(has("abc", "abc"));
    EXPECT_FALSE(has("ab", "abc"));
    EXPECT_FALSE(has("abc", ""));
    EXPECT_FALSE(has("", ""));
    EXPECT_TRUE(has("Caf\xC3\xA9 CR\xC3\x88ME", "caf\xC3\x89 cr\xC3\xA8me", true));

    // A code page 437 é (0x82) in the file matches a UTF-8 É typed at the prompt.
    EXPECT_TRUE(has("caf\x82", "CAF\xC3\x89", true));
    EXPECT_FALSE(has("caf\x82", "CAF\xC3\x89"));
}

TEST(TextFind, Parse)
{
    find_options o;

    ASSERT_EQ(find_parse("/V /c /N/I \"a \"\"b\"\" c\" one.txt \"long name.txt\" /U", &o), FIND_OK);
    EXPECT_TRUE(o.invert);
    EXPECT_TRUE(o.count);
    EXPECT_TRUE(o.numbers);
    EXPECT_FALSE(o.ignore_case);  // /U after /I.
    EXPECT_EQ(std::string(o.string, o.length), "a \"b\" c");
    ASSERT_EQ(o.file_count, 2u);
    EXPECT_STREQ(o.files[0], "one.txt");
    EXPECT_STREQ(o.files[1], "long name.txt");
    find_options_free(&o);

    ASSERT_EQ(find_parse("\"\"", &o), FIND_OK);
    EXPECT_EQ(o.length, 0u);
    EXPECT_EQ(o.file_count, 0u);
    find_options_free(&o);

    ASSERT_EQ(find_parse("  /F /S /B /OFF \"x\" *.TXT", &o), FIND_OK);
    EXPECT_TRUE(o.names_only);
    EXPECT_TRUE(o.subdirs);
    find_options_free(&o);

    EXPECT_EQ(find_parse("word file", &o), FIND_FORMAT);
    find_options_free(&o);
    EXPECT_EQ(find_parse("/V", &o), FIND_MISSING);
    find_options_free(&o);
    EXPECT_EQ(find_parse("", &o), FIND_MISSING);
    find_options_free(&o);
    EXPECT_EQ(find_parse("/X \"a\"", &o), FIND_INVALID_SWITCH);
    EXPECT_STREQ(o.bad_switch, "/X");
    find_options_free(&o);
    EXPECT_EQ(find_parse("/V/Q \"a\"", &o), FIND_INVALID_SWITCH);
    EXPECT_STREQ(o.bad_switch, "/Q");
    find_options_free(&o);
    EXPECT_EQ(find_parse("/?", &o), FIND_OK);
    EXPECT_TRUE(o.help);
    find_options_free(&o);
}