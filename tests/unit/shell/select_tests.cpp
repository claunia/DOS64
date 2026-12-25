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
 * @file select_tests.cpp
 * @brief Unit tests for lib/shell's wildcards and attribute selection.
 */

#include <string>

#include <gtest/gtest.h>

#include <shell/select.h>

TEST(ShellSelect, Wildcards)
{
    EXPECT_TRUE(shell_wildcard("*.*", "README.TXT"));
    EXPECT_TRUE(shell_wildcard("*.*", "README"));
    EXPECT_TRUE(shell_wildcard("*", "Long File Name.txt"));
    EXPECT_TRUE(shell_wildcard("*.txt", "Long File Name.TXT"));
    EXPECT_FALSE(shell_wildcard("*.txt", "notes.doc"));
    EXPECT_TRUE(shell_wildcard("*.", "README"));
    EXPECT_FALSE(shell_wildcard("*.", "README.TXT"));
    EXPECT_TRUE(shell_wildcard("st*.d*", "STATE.DAT"));
    EXPECT_TRUE(shell_wildcard("st*.d*", "ST.D"));
    EXPECT_TRUE(shell_wildcard("*am*.txt", "stamp.txt"));
    EXPECT_TRUE(shell_wildcard("*am*.txt", "AM.TXT"));
    EXPECT_FALSE(shell_wildcard("*am*.txt", "AN.TXT"));
    EXPECT_TRUE(shell_wildcard("a.b.*", "a.b.c"));
}

TEST(ShellSelect, AccentedNames)
{
    // UTF-8 names match without regard to case, and ? takes a whole character (D052).
    EXPECT_TRUE(shell_wildcard("\xC3\x80rbol.txt", "\xC3\xA0RBOL.TXT"));
    EXPECT_TRUE(shell_wildcard("caf\xC3\x89~1.txt", "CAF\xC3\x89~1.TXT"));
    EXPECT_TRUE(shell_wildcard("caf?.txt", "caf\xC3\xA9.txt"));
    EXPECT_FALSE(shell_wildcard("caf?x.txt", "caf\xC3\xA9.txt"));
    EXPECT_TRUE(shell_wildcard("*\xC3\xB8*", "S\xC3\x98N.TXT"));
    EXPECT_TRUE(shell_wildcard("[\xC3\xA0-\xC3\xA5]rbol", "\xC3\x81RBOL"));
    EXPECT_FALSE(shell_wildcard("\xC2\xA5.txt", "\xC3\x98.TXT"));
}

TEST(ShellSelect, QuestionMarks)
{
    EXPECT_TRUE(shell_wildcard("l?tter.d??", "LETTER.DOC"));
    EXPECT_TRUE(shell_wildcard("l?tter.d??", "litter.du"));
    EXPECT_TRUE(shell_wildcard("letter?.doc", "LETTER.DOC"));
    EXPECT_TRUE(shell_wildcard("letter?.doc", "LETTER1.DOC"));
    EXPECT_FALSE(shell_wildcard("letter?.doc", "LETTER12.DOC"));
    EXPECT_TRUE(shell_wildcard("file????", "FILE"));
    EXPECT_FALSE(shell_wildcard("l?tter", "ltter"));
}

TEST(ShellSelect, AsDos)
{
    // Measured on MS-DOS 6.22, and the kernel's searches match the same (fs_wildcard_match()).
    EXPECT_TRUE(shell_wildcard("FOO.*", "FOO"));
    EXPECT_TRUE(shell_wildcard("FOO.???", "FOO"));
    EXPECT_FALSE(shell_wildcard("FOO.*", "FOOD.TXT"));
    EXPECT_TRUE(shell_wildcard("FOO.", "FOO"));
    EXPECT_FALSE(shell_wildcard("FOO.", "FOO.TXT"));
    EXPECT_FALSE(shell_wildcard("FOO.", "FOOX"));
    EXPECT_TRUE(shell_wildcard("FO??", "FO"));
    EXPECT_FALSE(shell_wildcard("FO??", "FO.TXT"));
    EXPECT_TRUE(shell_wildcard("FO??.TXT", "FO.TXT"));
    EXPECT_TRUE(shell_wildcard("??", "F"));
    EXPECT_FALSE(shell_wildcard("??", "FOO"));
}

TEST(ShellSelect, LongNames)
{
    // Windows' rules: *.* and * match every name, *.EXT the last extension, *. none with a dot.
    EXPECT_TRUE(shell_wildcard("*.*", "archive.tar.gz"));
    EXPECT_TRUE(shell_wildcard("*", "archive.tar.gz"));
    EXPECT_TRUE(shell_wildcard("*.gz", "archive.tar.gz"));
    EXPECT_FALSE(shell_wildcard("*.tar", "archive.tar.gz"));
    EXPECT_TRUE(shell_wildcard("*.tar.*", "archive.tar.gz"));
    EXPECT_FALSE(shell_wildcard("*.", "archive.tar.gz"));
    EXPECT_TRUE(shell_wildcard("*.", "Long Name"));
    EXPECT_TRUE(shell_wildcard("Long Name.*", "Long Name"));
}

TEST(ShellSelect, Brackets)
{
    EXPECT_TRUE(shell_wildcard("letter[0-9].doc", "LETTER5.DOC"));
    EXPECT_FALSE(shell_wildcard("letter[0-9].doc", "LETTERA.DOC"));
    EXPECT_TRUE(shell_wildcard("?[aeiouy]*.*", "LETTER.DOC"));
    EXPECT_FALSE(shell_wildcard("?[!aeiouy]*.*", "LETTER.DOC"));
    EXPECT_TRUE(shell_wildcard("?[!aeiouy]*.*", "STATE.DAT"));
    EXPECT_TRUE(shell_wildcard("[a-dt-v]ip", "BIP"));
    EXPECT_TRUE(shell_wildcard("[a-dt-v]ip", "tip"));
    EXPECT_FALSE(shell_wildcard("[a-dt-v]ip", "NIP"));
    EXPECT_TRUE(shell_wildcard("[?]*", "x"));
    EXPECT_FALSE(shell_wildcard("[?]*", ""));
    EXPECT_TRUE(shell_wildcard("[]", ""));
    EXPECT_FALSE(shell_wildcard("[]", "x"));
}

namespace
{

std::string target(const char *pattern, const char *name)
{
    char out[64];

    return shell_wildcard_target(pattern, name, out, sizeof(out)) ? out : "<too long>";
}

}  // namespace

TEST(ShellSelect, Targets)
{
    EXPECT_EQ(target("*.bak", "letter.txt"), "letter.bak");
    EXPECT_EQ(target("*.*", "letter.txt"), "letter.txt");
    EXPECT_EQ(target("new.*", "letter.txt"), "new.txt");
    EXPECT_EQ(target("?x*.*", "letter.txt"), "lxtter.txt");
    EXPECT_EQ(target("*.t?t", "a.doc"), "a.tot");
    EXPECT_EQ(target("*.", "letter.txt"), "letter");
    EXPECT_EQ(target("*", "letter.txt"), "letter");
    EXPECT_EQ(target("*.txt", "README"), "README.txt");
    EXPECT_EQ(target("plain.dat", "letter.txt"), "plain.dat");
    EXPECT_EQ(target("*.gz", "archive.tar.bz2"), "archive.tar.gz");
    EXPECT_EQ(target("????.*", "ab.c"), "ab.c");

    // ? takes a whole character, however many bytes it has in UTF-8: ΑΒΓΔ.TXT, and café.
    EXPECT_EQ(target("??.*", "\xCE\x91\xCE\x92\xCE\x93\xCE\x94.TXT"), "\xCE\x91\xCE\x92.TXT");
    EXPECT_EQ(target("?x??.bak", "\xCE\x91\xCE\x92\xCE\x93\xCE\x94.TXT"), "\xCE\x91x\xCE\x93\xCE\x94.bak");
    EXPECT_EQ(target("*.t?t", "a.d\xC3\xA9"
                              "c"),
              "a.t\xC3\xA9t");
    EXPECT_EQ(target("\xCE\xB1?*.*", "abc.txt"), "\xCE\xB1"
                                                 "bc.txt");

    char small[4];

    EXPECT_FALSE(shell_wildcard_target("*.*", "letter.txt", small, sizeof(small)));
}

TEST(ShellSelect, HasWildcards)
{
    EXPECT_TRUE(shell_has_wildcards("*.c"));
    EXPECT_TRUE(shell_has_wildcards("a?"));
    EXPECT_TRUE(shell_has_wildcards("[ab]"));
    EXPECT_FALSE(shell_has_wildcards("C:\\DOS\\EDIT.COM"));
}

TEST(ShellSelect, Attributes)
{
    shell_attributes select;

    ASSERT_TRUE(shell_attribute_select("", &select));
    EXPECT_TRUE(shell_attributes_match(&select, SHELL_ATTR_HIDDEN | SHELL_ATTR_SYSTEM));
    EXPECT_TRUE(shell_attributes_match(&select, 0));

    ASSERT_TRUE(shell_attribute_select("rhs", &select));
    EXPECT_TRUE(shell_attributes_match(&select, SHELL_ATTR_READ_ONLY | SHELL_ATTR_HIDDEN | SHELL_ATTR_SYSTEM));
    EXPECT_FALSE(shell_attributes_match(&select, SHELL_ATTR_READ_ONLY | SHELL_ATTR_HIDDEN));

    ASSERT_TRUE(shell_attribute_select("-d", &select));
    EXPECT_TRUE(shell_attributes_match(&select, SHELL_ATTR_ARCHIVE));
    EXPECT_FALSE(shell_attributes_match(&select, SHELL_ATTR_DIRECTORY));

    ASSERT_TRUE(shell_attribute_select("+h+s", &select));
    EXPECT_TRUE(shell_attributes_match(&select, SHELL_ATTR_HIDDEN));
    EXPECT_TRUE(shell_attributes_match(&select, SHELL_ATTR_SYSTEM));
    EXPECT_FALSE(shell_attributes_match(&select, SHELL_ATTR_ARCHIVE));

    ASSERT_TRUE(shell_attribute_select("A-R", &select));
    EXPECT_TRUE(shell_attributes_match(&select, SHELL_ATTR_ARCHIVE));
    EXPECT_FALSE(shell_attributes_match(&select, SHELL_ATTR_ARCHIVE | SHELL_ATTR_READ_ONLY));

    EXPECT_FALSE(shell_attribute_select("x", &select));
}

TEST(ShellSelect, XdirSigns)
{
    // What DR-DOS 6's XDIR showed of ONE.BIN (hidden), TWO.BIN (read-only), FF.BIN (hidden and system) and the rest.
    const uint8_t    one = SHELL_ATTR_HIDDEN | SHELL_ATTR_ARCHIVE, two = SHELL_ATTR_READ_ONLY | SHELL_ATTR_ARCHIVE;
    const uint8_t    ff = SHELL_ATTR_HIDDEN | SHELL_ATTR_SYSTEM | SHELL_ATTR_ARCHIVE, plain = SHELL_ATTR_ARCHIVE;
    shell_attributes select = {0, 0, 0};

    // +HR: either; the sign goes on to the letters after it.
    ASSERT_TRUE(shell_attribute_signs("+hr", &select));
    EXPECT_TRUE(shell_attributes_match(&select, one));
    EXPECT_TRUE(shell_attributes_match(&select, two));
    EXPECT_TRUE(shell_attributes_match(&select, ff));
    EXPECT_FALSE(shell_attributes_match(&select, plain));

    // +HR -S: and without the system attribute.
    ASSERT_TRUE(shell_attribute_signs("-S", &select));
    EXPECT_TRUE(shell_attributes_match(&select, one));
    EXPECT_TRUE(shell_attributes_match(&select, two));
    EXPECT_FALSE(shell_attributes_match(&select, ff));

    // -H -D: everything else.
    select = (shell_attributes){0, 0, 0};
    ASSERT_TRUE(shell_attribute_signs("-h", &select));
    ASSERT_TRUE(shell_attribute_signs("-d", &select));
    EXPECT_TRUE(shell_attributes_match(&select, plain));
    EXPECT_TRUE(shell_attributes_match(&select, two));
    EXPECT_FALSE(shell_attributes_match(&select, one));
    EXPECT_FALSE(shell_attributes_match(&select, SHELL_ATTR_DIRECTORY));

    // Not selections, and left alone: names, switches, a sign without a letter.
    select = (shell_attributes){0, 0, 0};
    EXPECT_FALSE(shell_attribute_signs("hr", &select));
    EXPECT_FALSE(shell_attribute_signs("-hx", &select));
    EXPECT_FALSE(shell_attribute_signs("+", &select));
    EXPECT_FALSE(shell_attribute_signs("/h", &select));
    EXPECT_EQ(select.any | select.clear, 0);
}