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
 * @file encoding_tests.cpp
 * @brief Unit tests for lib/shell's reading of lines as UTF-8 or in a code page.
 */

#include <cstdlib>
#include <string>

#include <gtest/gtest.h>

#include <shell/encoding.h>

namespace
{

std::string convert(const std::string &line, unsigned codepage, size_t size = 256)
{
    std::string out(size, '\0');
    size_t n = shell_line_to_utf8(line.data(), line.size(), nls_codepage_find((uint16_t)codepage), out.data(), size);

    EXPECT_EQ(out[n], '\0');
    out.resize(n);
    return out;
}

std::string text(const std::string &in, unsigned codepage)
{
    size_t      length = 0;
    char       *out    = shell_text_to_utf8(in.data(), in.size(), nls_codepage_find((uint16_t)codepage), &length);
    std::string result(out, length);

    free(out);
    return result;
}

}  // namespace

TEST(ShellEncoding, AsciiIsUtf8)
{
    EXPECT_TRUE(shell_is_utf8("TYPE FILE.TXT", 13));
    EXPECT_TRUE(shell_is_utf8("", 0));
    EXPECT_EQ(convert("ECHO hello", 850), "ECHO hello");
}

TEST(ShellEncoding, ValidUtf8IsKept)
{
    EXPECT_TRUE(shell_is_utf8("caf\xC3\xA9", 5));
    EXPECT_EQ(convert("TYPE caf\xC3\xA9.txt", 850), "TYPE caf\xC3\xA9.txt");
    EXPECT_EQ(convert("ECHO \xE2\x82\xAC \xF0\x9F\x98\x80", 437), "ECHO \xE2\x82\xAC \xF0\x9F\x98\x80");
}

TEST(ShellEncoding, CodePageBytesAreDecoded)
{
    // é is 82h in code pages 437 and 850; Ø is 9Dh in 850, where 437 has ¥.
    EXPECT_FALSE(shell_is_utf8("caf\x82", 4));
    EXPECT_EQ(convert("TYPE caf\x82.txt", 850), "TYPE caf\xC3\xA9.txt");
    EXPECT_EQ(convert("TYPE S\x9D.TXT", 850), "TYPE S\xC3\x98.TXT");
    EXPECT_EQ(convert("TYPE S\x9D.TXT", 437), "TYPE S\xC2\xA5.TXT");
}

TEST(ShellEncoding, LettersWithMarks)
{
    // Code page 777's 89h is a with ogonek and acute: a letter and its mark (D059), in lines and whole texts.
    EXPECT_EQ(convert("TYPE \x89.TXT", 777), "TYPE \xC4\x85\xCC\x81.TXT");
    EXPECT_EQ(text("\x89\x89\n\x89", 777), "\xC4\x85\xCC\x81\xC4\x85\xCC\x81\n\xC4\x85\xCC\x81");
}

TEST(ShellEncoding, NoCodePageIs437)
{
    std::string out(32, '\0');
    size_t      n = shell_line_to_utf8("S\x9D", 2, nullptr, out.data(), out.size());

    EXPECT_EQ(std::string(out.data(), n), "S\xC2\xA5");
}

TEST(ShellEncoding, ScreenText)
{
    char out[64];

    // é is 82h in 437 and 850; Ø is 9Dh in 850 and lacking in 437, where it is a ?, as the console shows it.
    EXPECT_EQ(shell_screen_text("caf\xC3\xA9 S\xC3\x98", nls_codepage_find(850), out, sizeof(out)), 7u);
    EXPECT_STREQ(out, "caf\x82 S\x9D");
    shell_screen_text("S\xC3\x98 \xCE\xA6", nullptr, out, sizeof(out));
    EXPECT_STREQ(out, "S? \xE8") << "437 has Φ, not Ø";
    shell_screen_text("\xCE\xB1\xCE\xB2", nls_codepage_find(737), out, sizeof(out));
    EXPECT_STREQ(out, "\x98\x99");

    // A letter and its combining mark take the byte for both (D059); the text is cut to the room, whole characters.
    shell_screen_text("\xC4\x85\xCC\x81", nls_codepage_find(777), out, sizeof(out));
    EXPECT_STREQ(out, "\x89");
    EXPECT_EQ(shell_screen_text("caf\xC3\xA9", nullptr, out, 4), 3u);
    EXPECT_STREQ(out, "caf");
}

TEST(ShellEncoding, InvalidLineIsDecodedWhole)
{
    // A line with a byte that is not UTF-8 is all code page, even where its bytes would make a UTF-8 character:
    // C3h A9h are ├® in code page 850.
    EXPECT_EQ(convert("\xC3\xA9 caf\x82", 850), "\xE2\x94\x9C\xC2\xAE caf\xC3\xA9");
}

TEST(ShellEncoding, MalformedUtf8IsCodePage)
{
    // Overlong, cut short and surrogate sequences are not UTF-8.
    EXPECT_FALSE(shell_is_utf8("\xC0\xAF", 2));
    EXPECT_FALSE(shell_is_utf8("caf\xC3", 4));
    EXPECT_FALSE(shell_is_utf8("\xED\xA0\x80", 3));
    EXPECT_EQ(convert("caf\xC3", 437), "caf\xE2\x94\x9C");
}

TEST(ShellEncoding, CutAtCharacters)
{
    // Room for 5 bytes: a character that does not fit whole is left out.
    EXPECT_EQ(convert("caf\xC3\xA9!", 850, 5), "caf");
    EXPECT_EQ(convert("caf\x82!", 850, 5), "caf");
    EXPECT_EQ(convert("caf\x82!", 850, 6), "caf\xC3\xA9");
    EXPECT_EQ(convert("abc", 850, 1), "");
}

TEST(ShellEncoding, TextLinesAreDecidedEachOnTheirOwn)
{
    EXPECT_EQ(text("caf\xC3\xA9\r\ncaf\x82\r\nplain\n\x9D", 850), "caf\xC3\xA9\r\ncaf\xC3\xA9\r\nplain\n\xC3\x98");
    EXPECT_EQ(text("", 850), "");
}

TEST(ListedNames, ANameTheCodePageCannotSpellIsListedByItsAlias)
{
    const nls_codepage *cp437 = nls_codepage_find(437), *cp737 = nls_codepage_find(737);
    const char         *alpha = "\xCE\x91\xCE\xBB\xCF\x86\xCE\xB1.txt";  // Αλφα.txt

    EXPECT_STREQ(shell_listed_name(alpha, "____~1.TXT", cp437), "____~1.TXT");
    EXPECT_STREQ(shell_listed_name(alpha, "____~1.TXT", cp737), alpha);
    EXPECT_STREQ(shell_listed_name("Caf\xC3\xA9.txt", "CAF\xC3\x89.TXT", cp437), "Caf\xC3\xA9.txt");
    EXPECT_STREQ(shell_listed_name(alpha, "", cp437), alpha) << "nothing better to show";
    EXPECT_STREQ(shell_listed_name(alpha, nullptr, cp437), alpha);
}

TEST(ListedNames, PathsTakeTheAliasesOfTheNamesTheCodePageCannotSpell)
{
    const nls_codepage *cp437 = nls_codepage_find(437), *cp737 = nls_codepage_find(737);
    const std::string   greek = "\xCE\x91\xCE\xBB\xCF\x86\xCE\xB1";  // Αλφα
    const std::string   path  = "C:\\" + greek + "\\Long name\\" + greek + ".txt";
    char                out[256];

    EXPECT_EQ(shell_listed_path(path.c_str(), "C:\\____~1\\LONGNA~1\\____~1.TXT", cp437, out, sizeof(out)), 30u);
    EXPECT_STREQ(out, "C:\\____~1\\Long name\\____~1.TXT");
    shell_listed_path(path.c_str(), "C:\\____~1\\LONGNA~1\\____~1.TXT", cp737, out, sizeof(out));
    EXPECT_EQ(out, path);

    // A path the code page spells, a missing short path, and paths whose names differ.
    shell_listed_path("C:\\DOS64\\Long name", "C:\\DOS64\\LONGNA~1", cp437, out, sizeof(out));
    EXPECT_STREQ(out, "C:\\DOS64\\Long name");
    shell_listed_path(path.c_str(), nullptr, cp437, out, sizeof(out));
    EXPECT_EQ(out, path);
    shell_listed_path(path.c_str(), "C:\\____~1.TXT", cp437, out, sizeof(out));
    EXPECT_STREQ(out, "C:\\____~1.TXT");

    // The root, a UNC name, and a buffer too small, which stops before a name that does not fit.
    shell_listed_path("C:\\", "C:\\", cp437, out, sizeof(out));
    EXPECT_STREQ(out, "C:\\");
    shell_listed_path(("\\\\server\\share\\" + greek).c_str(), "\\\\server\\share\\____", cp437, out, sizeof(out));
    EXPECT_STREQ(out, "\\\\server\\share\\____");
    EXPECT_EQ(shell_listed_path(path.c_str(), "C:\\____~1\\LONGNA~1\\____~1.TXT", cp437, out, 12), 10u);
    EXPECT_STREQ(out, "C:\\____~1\\");
}

TEST(ListedNames, PathsAsGivenTakeTheAliasesOfTheirNamesFromTheEnd)
{
    const nls_codepage *cp437 = nls_codepage_find(437), *cp737 = nls_codepage_find(737);
    const std::string   greek = "\xCE\x95\xCE\xBB\xCE\xBB\xCE\xB7\xCE\xBD\xCE\xB9\xCE\xBA\xCE\xAC";  // Ελληνικά
    const std::string   beta  = "\xCE\x92\xCE\xAE\xCF\x84\xCE\xB1.txt";                              // Βήτα.txt
    const char         *full  = "D:\\WORK\\______~1\\__\xCF\x84\xCE\xB1~1.TXT";
    char                out[256];

    // Relative, from the current directory, from the root, and with a drive before a relative path.
    EXPECT_EQ(shell_listed_given((greek + "\\" + beta).c_str(), full, cp437, out, sizeof(out)), 21u);
    EXPECT_STREQ(out, "______~1\\__\xCF\x84\xCE\xB1~1.TXT");
    shell_listed_given((".\\" + greek + "\\" + beta).c_str(), full, cp437, out, sizeof(out));
    EXPECT_STREQ(out, ".\\______~1\\__\xCF\x84\xCE\xB1~1.TXT");
    shell_listed_given(("\\WORK\\" + greek + "\\" + beta).c_str(), full, cp437, out, sizeof(out));
    EXPECT_STREQ(out, "\\WORK\\______~1\\__\xCF\x84\xCE\xB1~1.TXT");
    shell_listed_given(("D:" + greek + "\\" + beta).c_str(), full, cp437, out, sizeof(out));
    EXPECT_STREQ(out, "D:______~1\\__\xCF\x84\xCE\xB1~1.TXT");
    shell_listed_given(("D:\\WORK\\" + greek + "\\").c_str(), "D:\\WORK\\______~1", cp437, out, sizeof(out));
    EXPECT_STREQ(out, "D:\\WORK\\______~1\\") << "a trailing backslash kept";
    shell_listed_given(("..\\" + greek + "\\" + beta).c_str(), full, cp437, out, sizeof(out));
    EXPECT_STREQ(out, "..\\______~1\\__\xCF\x84\xCE\xB1~1.TXT");
    shell_listed_given(("WORK/" + greek + "/" + beta).c_str(), full, cp437, out, sizeof(out));
    EXPECT_STREQ(out, "WORK/______~1/__\xCF\x84\xCE\xB1~1.TXT") << "slashes kept";

    // Spelled, no short path, a name before .., and more names than the short path has: as given.
    shell_listed_given((greek + "\\" + beta).c_str(), full, cp737, out, sizeof(out));
    EXPECT_EQ(out, greek + "\\" + beta);
    shell_listed_given("Long name\\File.txt", "C:\\LONGNA~1\\FILE.TXT", cp437, out, sizeof(out));
    EXPECT_STREQ(out, "Long name\\File.txt");
    shell_listed_given(beta.c_str(), nullptr, cp437, out, sizeof(out));
    EXPECT_EQ(out, beta);
    shell_listed_given((greek + "\\..\\" + beta).c_str(), full, cp437, out, sizeof(out));
    EXPECT_EQ(out, greek + "\\..\\" + beta);
    shell_listed_given(("A\\B\\C\\D\\" + beta).c_str(), full, cp437, out, sizeof(out));
    EXPECT_EQ(out, "A\\B\\C\\D\\" + beta);

    // A buffer too small stops before a name that does not fit.
    EXPECT_EQ(shell_listed_given((greek + "\\" + beta).c_str(), full, cp437, out, 12), 8u);
    EXPECT_STREQ(out, "______~1");
}

static bool first_taken(void *context, const char *alias)
{
    ++*static_cast<int *>(context);
    return std::string(alias).find("~1") != std::string::npos;
}

TEST(ListedNames, ANameNotThereYetGetsTheAliasItWillHave)
{
    const nls_codepage *cp437 = nls_codepage_find(437);
    char                out[64];
    int                 asked = 0;

    // Αλφα.txt and Ελληνικά, as DOS64's file systems alias them with code page 437.
    EXPECT_TRUE(shell_made_alias("\xCE\x91\xCE\xBB\xCF\x86\xCE\xB1.txt", cp437, nullptr, nullptr, out, sizeof(out)));
    EXPECT_STREQ(out, "__\xCE\xA6\xCE\xB1~1.TXT");
    EXPECT_TRUE(shell_made_alias("\xCE\x95\xCE\xBB\xCE\xBB\xCE\xB7\xCE\xBD\xCE\xB9\xCE\xBA\xCE\xAC", cp437, nullptr,
                                 nullptr, out, sizeof(out)));
    EXPECT_STREQ(out, "______~1");

    // Unique in its directory: the first numeric tail free.
    EXPECT_TRUE(shell_made_alias("\xCE\x95\xCE\xBB\xCE\xBB\xCE\xB7\xCE\xBD\xCE\xB9\xCE\xBA\xCE\xAC", cp437, first_taken,
                                 &asked, out, sizeof(out)));
    EXPECT_STREQ(out, "______~2");
    EXPECT_EQ(asked, 2);

    // Without a code page there is no alias: the name itself.
    EXPECT_FALSE(shell_made_alias("Plain.txt", nullptr, nullptr, nullptr, out, sizeof(out)));
    EXPECT_STREQ(out, "Plain.txt");
}