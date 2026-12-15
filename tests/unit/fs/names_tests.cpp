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
 * @file names_tests.cpp
 * @brief Unit tests for short names, aliases and wildcards.
 */

#include <set>
#include <string>

#include <gtest/gtest.h>

#include <fs/names.h>

namespace
{

const nls_codepage *cp437() { return nls_codepage_find(437); }

std::string raw(const uint8_t name[FS_SHORT_NAME]) { return std::string((const char *)name, FS_SHORT_NAME); }

std::string parse(const char *name)
{
    uint8_t out[FS_SHORT_NAME];

    return fs_short_name_parse(name, cp437(), out) ? raw(out) : "<invalid>";
}

std::string alias(const char *name, std::set<std::string> taken = {})
{
    uint8_t out[FS_SHORT_NAME];
    auto    exists = [](void *context, const uint8_t n[FS_SHORT_NAME])
    { return static_cast<std::set<std::string> *>(context)->count(raw(n)) > 0; };

    return fs_alias_make(name, cp437(), exists, &taken, out) ? raw(out) : "<none>";
}

std::string fcb(const char *pattern)
{
    uint8_t out[FS_SHORT_NAME];

    return fs_pattern_to_fcb(pattern, cp437(), out) ? raw(out) : "<invalid>";
}

}  // namespace

TEST(ShortNames, Parse)
{
    EXPECT_EQ(parse("COMMAND.COM"), "COMMAND COM");
    EXPECT_EQ(parse("autoexec.bat"), "AUTOEXECBAT");
    EXPECT_EQ(parse("A"), "A          ");
    EXPECT_EQ(parse("README."), "README     ");
    EXPECT_EQ(parse("~$x.{}"), "~$X     {} ");
    EXPECT_EQ(parse("\xC3\xA7"), "\x80          ") << "c cedilla upper cases to C cedilla in 437";
}

TEST(ShortNames, Invalid)
{
    for(const char *name : {"", ".", "..", "TOOLONGNAME.TXT", "A.TXTX", "A.B.C", "A B", "A+B", "A*", "A?", "A/B",
                            ".PROFILE", "\xD0\x94"})  // Cyrillic is not in code page 437
        EXPECT_EQ(parse(name), "<invalid>") << name;
}

TEST(ShortNames, DeletedMarkerByteIsStoredAs05)
{
    uint8_t out[FS_SHORT_NAME];

    // In code page 850, O tilde is 0xE5, the byte that marks deleted directory entries.
    ASSERT_TRUE(fs_short_name_parse("\xC3\x95.TXT", nls_codepage_find(850), out));
    EXPECT_EQ(raw(out), "\x05       TXT");

    char text[FS_SHORT_TEXT * 4];

    fs_short_name_format(out, nls_codepage_find(850), text, sizeof(text));
    EXPECT_STREQ(text, "\xC3\x95.TXT") << "and formatted back";
}

TEST(ShortNames, Format)
{
    char out[FS_SHORT_TEXT * 4];

    fs_short_name_format((const uint8_t *)"COMMAND COM", cp437(), out, sizeof(out));
    EXPECT_STREQ(out, "COMMAND.COM");
    fs_short_name_format((const uint8_t *)"README     ", cp437(), out, sizeof(out));
    EXPECT_STREQ(out, "README");
    fs_short_name_format((const uint8_t *)"\x80"
                                          "AF     TXT",
                         cp437(), out, sizeof(out));
    EXPECT_STREQ(out, "\xC3\x87"
                      "AF.TXT");
}

TEST(ShortNames, NeedsLong)
{
    EXPECT_FALSE(fs_name_needs_long("COMMAND.COM", cp437()));
    EXPECT_TRUE(fs_name_needs_long("command.com", cp437())) << "lower case is kept in a long name";
    EXPECT_TRUE(fs_name_needs_long("Long File Name.txt", cp437()));
    EXPECT_TRUE(fs_name_needs_long("README.", cp437()));
}

TEST(Aliases, LikeWindows)
{
    EXPECT_EQ(alias("Long File Name.txt"), "LONGFI~1TXT");
    EXPECT_EQ(alias("Long File Name.txt", {"LONGFI~1TXT"}), "LONGFI~2TXT");
    EXPECT_EQ(alias("a.b.c.txt"), "ABC~1   TXT");
    EXPECT_EQ(alias(".bashrc"), "BASHRC~1   ");
    EXPECT_EQ(alias("very long name"), "VERYLO~1   ");
    EXPECT_EQ(alias("a+b=c.html"), "A_B_C~1 HTM");
    EXPECT_EQ(alias("\xE6\x97\xA5\xE6\x9C\xAC.txt"), "__~1    TXT") << "characters the code page lacks become _";
}

TEST(Aliases, TailsGrowLonger)
{
    std::set<std::string> taken;

    for(int i = 1; i <= 9; i++) taken.insert("LONGFI~" + std::to_string(i) + "TXT");

    EXPECT_EQ(alias("Long File Name.txt", taken), "LONGF~10TXT");
}

TEST(Patterns, ToFcb)
{
    EXPECT_EQ(fcb("*.TXT"), "????????TXT");
    EXPECT_EQ(fcb("a?c.*"), "A?C     ???");
    EXPECT_EQ(fcb("*.*"), "???????????");
    EXPECT_EQ(fcb("*"), "????????   ");
    EXPECT_EQ(fcb("FOO*.B*"), "FOO?????B??");
    EXPECT_EQ(fcb("A.B.C"), "<invalid>");
}

TEST(Patterns, FcbMatch)
{
    uint8_t pattern[FS_SHORT_NAME];

    fs_pattern_to_fcb("*.TXT", cp437(), pattern);
    EXPECT_TRUE(fs_fcb_match(pattern, (const uint8_t *)"README  TXT"));
    EXPECT_FALSE(fs_fcb_match(pattern, (const uint8_t *)"README  DOC"));
}

TEST(Patterns, Wildcards)
{
    EXPECT_TRUE(fs_wildcard_match("*.txt", "Notes.TXT"));
    EXPECT_TRUE(fs_wildcard_match("*.*", "README"));
    EXPECT_TRUE(fs_wildcard_match("*", "Long File Name.txt"));
    EXPECT_TRUE(fs_wildcard_match("*.", "README"));
    EXPECT_FALSE(fs_wildcard_match("*.", "a.txt"));
    EXPECT_TRUE(fs_wildcard_match("a?c", "ABC"));
    EXPECT_FALSE(fs_wildcard_match("a?c", "abbc"));
    EXPECT_TRUE(fs_wildcard_match("*ab*c", "xxABYYc"));
    EXPECT_TRUE(fs_wildcard_match("caf?.doc", "caf\xC3\xA9.doc")) << "? is one character, not one byte";
    EXPECT_FALSE(fs_wildcard_match("*.doc", "file.docx"));
}