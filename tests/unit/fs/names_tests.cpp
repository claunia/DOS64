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

#include <cstring>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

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

    char text[FS_SHORT_UTF8];

    fs_short_name_format(out, nls_codepage_find(850), text, sizeof(text));
    EXPECT_STREQ(text, "\xC3\x95.TXT") << "and formatted back";
}

TEST(ShortNames, Format)
{
    char out[FS_SHORT_UTF8];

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

TEST(ShortNames, LettersWithMarks)
{
    // 777's a with ogonek and acute is one byte, typed in NFC or NFD, upper-cased with its marks (D059).
    const nls_codepage *cp777 = nls_codepage_find(777);
    uint8_t             out[FS_SHORT_NAME];
    char                text[FS_SHORT_UTF8];

    ASSERT_TRUE(fs_short_name_parse("\xC4\x85\xCC\x81.TXT", cp777, out));
    EXPECT_EQ(raw(out), "\xED       TXT");
    ASSERT_TRUE(fs_short_name_parse("a\xCC\xA8\xCC\x81.TXT", cp777, out));
    EXPECT_EQ(raw(out), "\xED       TXT");

    fs_short_name_format(out, cp777, text, sizeof(text));
    EXPECT_STREQ(text, "\xC4\x84\xCC\x81.TXT");
    EXPECT_FALSE(fs_name_needs_long("\xC4\x84\xCC\x81.TXT", cp777));
    EXPECT_TRUE(fs_name_needs_long("A\xCC\xA8\xCC\x81.TXT", cp777)) << "NFD is kept in a long name";
    EXPECT_FALSE(fs_short_name_parse("\xC4\x85\xCC\x80.TXT", cp777, out)) << "a mark 777 has not with that letter";

    // Eleven bytes of letters with marks fit in a formatted name.
    const uint8_t all[FS_SHORT_NAME] = {0xE7, 0xE7, 0xE7, 0xE7, 0xE7, 0xE7, 0xE7, 0xE7, 0xE7, 0xE7, 0xE7};

    EXPECT_EQ(fs_short_name_format(all, cp777, text, sizeof(text)), 11u * 6 + 1);

    // An alias keeps them too.
    ASSERT_TRUE(fs_alias_make("\xC4\x85\xCC\x81 long name.txt", cp777, nullptr, nullptr, out));
    EXPECT_EQ(raw(out), "\xEDLONGN~1TXT");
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

TEST(Patterns, WildcardsAsDos)
{
    // Measured on MS-DOS 6.22: FOO.* and FOO.??? find FOO, FOO. finds it alone, *. the names without an extension.
    EXPECT_TRUE(fs_wildcard_match("FOO.*", "FOO"));
    EXPECT_TRUE(fs_wildcard_match("FOO.*", "foo.txt"));
    EXPECT_FALSE(fs_wildcard_match("FOO.*", "FOOD.TXT"));
    EXPECT_TRUE(fs_wildcard_match("FOO.???", "FOO"));
    EXPECT_TRUE(fs_wildcard_match("FOO.?", "FOO.T"));
    EXPECT_FALSE(fs_wildcard_match("FOO.?", "FOO.TXT"));
    EXPECT_TRUE(fs_wildcard_match("FOO.", "FOO"));
    EXPECT_FALSE(fs_wildcard_match("FOO.", "FOO.TXT"));
    EXPECT_FALSE(fs_wildcard_match("FOO.", "FOOX"));
    EXPECT_TRUE(fs_wildcard_match("*.", "FOO"));
    EXPECT_FALSE(fs_wildcard_match("*.", "FOO.T"));

    // A ? at the end of a part matches nothing: FO?? finds FO, FOO and FOOX, FO??.TXT finds FO.TXT.
    EXPECT_TRUE(fs_wildcard_match("FO??", "FO"));
    EXPECT_TRUE(fs_wildcard_match("FO??", "FOO"));
    EXPECT_TRUE(fs_wildcard_match("FO??", "FOOX"));
    EXPECT_FALSE(fs_wildcard_match("FO??", "FOOBA"));
    EXPECT_FALSE(fs_wildcard_match("FO??", "FO.TXT"));
    EXPECT_TRUE(fs_wildcard_match("FO??.TXT", "FO.TXT"));
    EXPECT_TRUE(fs_wildcard_match("FO??.*", "FO"));
    EXPECT_TRUE(fs_wildcard_match("??", "F"));
    EXPECT_FALSE(fs_wildcard_match("??", "FOO"));
    EXPECT_FALSE(fs_wildcard_match("F?O", "FO"));
}

TEST(Patterns, WildcardsLongNames)
{
    // Windows' rules: *.* and * match every name, *.EXT the last extension.
    EXPECT_TRUE(fs_wildcard_match("*.*", "archive.tar.gz"));
    EXPECT_TRUE(fs_wildcard_match("*.*", ".profile"));
    EXPECT_TRUE(fs_wildcard_match("*", "archive.tar.gz"));
    EXPECT_TRUE(fs_wildcard_match("*.gz", "archive.tar.gz"));
    EXPECT_FALSE(fs_wildcard_match("*.tar", "archive.tar.gz"));
    EXPECT_TRUE(fs_wildcard_match("*.t*", "archive.tar.gz"));
    EXPECT_FALSE(fs_wildcard_match("*.", "archive.tar.gz")) << "a * before a dot does not pass the last dot";
    EXPECT_TRUE(fs_wildcard_match("*.???", "archive.tar.gz"));
    EXPECT_FALSE(fs_wildcard_match("*.?", "archive.tar.gz"));
    EXPECT_TRUE(fs_wildcard_match("*.tar.*", "archive.tar.gz"));
    EXPECT_TRUE(fs_wildcard_match("archive.*", "archive.tar.gz"));
    EXPECT_TRUE(fs_wildcard_match("*tar*", "archive.tar.gz"));
    EXPECT_TRUE(fs_wildcard_match("*.", "Long Name"));
    EXPECT_FALSE(fs_wildcard_match("*.", "Long.Name.txt"));
    EXPECT_TRUE(fs_wildcard_match("Long Name.*", "Long Name"));
    EXPECT_TRUE(fs_wildcard_match("\xCE\xB1\xCE\xB2.*", "\xCE\x91\xCE\x92")) << "Greek, without regard to case";
}

namespace
{
/** Short names in the double-byte code pages 932 and 936, with their pairs from the build's DBCS.SYS (D056). */
class DbcsNames : public ::testing::Test
{
protected:
    std::vector<uint16_t> file;
    nls_dbcs              cp932{}, cp936{};

    void SetUp() override
    {
        std::ifstream        in(DOS64_DBCS_SYS, std::ios::binary);
        std::vector<uint8_t> bytes(std::istreambuf_iterator<char>(in), {});

        file.resize((bytes.size() + 1) / 2);
        std::memcpy(file.data(), bytes.data(), bytes.size());
        ASSERT_TRUE(nls_dbcs_find(file.data(), bytes.size(), 932, &cp932));
        ASSERT_TRUE(nls_dbcs_find(file.data(), bytes.size(), 936, &cp936));
        nls_dbcs_register(932, &cp932);
        nls_dbcs_register(936, &cp936);
    }

    void TearDown() override
    {
        nls_dbcs_register(932, nullptr);
        nls_dbcs_register(936, nullptr);
    }

    static std::string parse(uint16_t codepage, const char *name)
    {
        uint8_t out[FS_SHORT_NAME];

        return fs_short_name_parse(name, nls_codepage_find(codepage), out) ? raw(out) : "<invalid>";
    }

    static std::string format(uint16_t codepage, const std::string &name)
    {
        char out[FS_SHORT_UTF8];

        fs_short_name_format((const uint8_t *)name.data(), nls_codepage_find(codepage), out, sizeof(out));

        return out;
    }

    static std::string alias(uint16_t codepage, const char *name)
    {
        uint8_t out[FS_SHORT_NAME];

        return fs_alias_make(name, nls_codepage_find(codepage), nullptr, nullptr, out) ? raw(out) : "<none>";
    }
};
}  // namespace

TEST_F(DbcsNames, PairsAreKeptWhole)
{
    // 日本 is 93 FA 96 7B in 932; 中文 is D6 D0 CE C4 in 936.
    EXPECT_EQ(parse(932, "日本.txt"), "\x93\xFA\x96\x7B    TXT");
    EXPECT_EQ(parse(936, "中文.txt"), "\xD6\xD0\xCE\xC4    TXT");
    EXPECT_EQ(parse(932, "日本語のa.txt"), "<invalid>") << "nine bytes";
    EXPECT_EQ(parse(932, "a.日本"), "<invalid>") << "a pair cannot be split across the extension's end";
    EXPECT_EQ(parse(932, "a.日"), "A       \x93\xFA ");

    // Trail bytes are not letters to upper-case, nor characters DOS refuses: 餌 is 89 61, 表 is 95 5C.
    EXPECT_EQ(parse(932, "餌.TXT"), "\x89\x61      TXT");
    EXPECT_EQ(parse(932, "表.TXT"), "\x95\x5C      TXT");

    // Half-width katakana are single bytes, which the code page has no case for.
    EXPECT_EQ(parse(932, "ｱｲｳ"), "\xB1\xB2\xB3        ");
}

TEST_F(DbcsNames, LeadByteE5IsStoredAs05)
{
    // 蕁 is E5 40: its lead byte is the deleted entry marker, stored as 05 as DOS did.
    EXPECT_EQ(parse(932, "蕁.TXT"), "\x05\x40      TXT");
    EXPECT_EQ(format(932, "\x05\x40      TXT"), "蕁.TXT");
}

TEST_F(DbcsNames, Format)
{
    EXPECT_EQ(format(932, "\x93\xFA\x96\x7B    TXT"), "日本.TXT");
    EXPECT_EQ(format(932, "\x95\x5C      TXT"), "表.TXT");
    EXPECT_EQ(format(936, "\xD6\xD0\xCE\xC4    TXT"), "中文.TXT");

    // A lead byte cut off by the end of the name, which DOS64 never makes, does not take the extension with it.
    EXPECT_EQ(format(932, "ABCDEFG\x93TXT"), "ABCDEFG\xEF\xBF\xBD.TXT");

    // Without the pairs the characters are unknown, but the name keeps its shape.
    nls_dbcs_register(932, nullptr);
    EXPECT_EQ(format(932, "\x93\xFA\x96\x7B    TXT"), "\xEF\xBF\xBD\xEF\xBF\xBD.TXT");
}

TEST_F(DbcsNames, NeedsLong)
{
    EXPECT_FALSE(fs_name_needs_long("日本.TXT", nls_codepage_find(932)));
    EXPECT_FALSE(fs_name_needs_long("餌.TXT", nls_codepage_find(932)));
    EXPECT_TRUE(fs_name_needs_long("日本.txt", nls_codepage_find(932)));
    EXPECT_TRUE(fs_name_needs_long("日本語のファイル.TXT", nls_codepage_find(932)));
    EXPECT_TRUE(fs_name_needs_long("한국.TXT", nls_codepage_find(932))) << "932 has no Hangul";
}

TEST_F(DbcsNames, Aliases)
{
    // 日本語の takes the eight bytes; the tail keeps six of them, three whole characters.
    EXPECT_EQ(alias(932, "日本語のファイル.txt"), "\x93\xFA\x96\x7B\x8C\xEA~1TXT");

    // A then 日本語: the tail would cut 語 in half, so it keeps A日本.
    EXPECT_EQ(alias(932, "A日本語のファイル.txt"), "A\x93\xFA\x96\x7B~1 TXT");

    // An extension keeps whole characters: 日 fits in its three bytes, 日本 does not.
    EXPECT_EQ(alias(932, "long name.日本"), "LONGNA~1\x93\xFA ");

    // Characters the code page lacks still become _.
    EXPECT_EQ(alias(932, "한국어 이름.txt"), "_____~1 TXT");
}

TEST_F(DbcsNames, Patterns)
{
    uint8_t pattern[FS_SHORT_NAME];

    ASSERT_TRUE(fs_pattern_to_fcb("日*.*", nls_codepage_find(932), pattern));
    EXPECT_EQ(raw(pattern), "\x93\xFA?????????");
    EXPECT_TRUE(fs_fcb_match(pattern, (const uint8_t *)"\x93\xFA\x96\x7B    TXT"));
    EXPECT_FALSE(fs_fcb_match(pattern, (const uint8_t *)"\x96\x7B\x93\xFA    TXT"));

    // A pair that does not fit in the extension is left out.
    ASSERT_TRUE(fs_pattern_to_fcb("*.A日", nls_codepage_find(932), pattern));
    EXPECT_EQ(raw(pattern), "????????A\x93\xFA");
    ASSERT_TRUE(fs_pattern_to_fcb("*.AB日", nls_codepage_find(932), pattern));
    EXPECT_EQ(raw(pattern), "????????AB ");
}