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
 * @file term_tests.cpp
 * @brief Tests of the terminal emulator (apps/telnet/term.c).
 */

#include <gtest/gtest.h>
extern "C"
{
#include "term.h"
}
#include <string>

namespace
{
class Term : public ::testing::Test
{
protected:
    term t{};

    void SetUp() override { ASSERT_TRUE(term_init(&t, 20, 6)); }

    void TearDown() override { term_free(&t); }

    void write(const std::string &text) { term_write(&t, text.data(), text.size()); }

    /** Row @p row's characters, ASCII and '#' for the rest, without trailing blanks. */
    std::string row(int row)
    {
        std::string      text;
        const term_cell *cells = term_row(&t, row);

        for(int x = 0; x < t.columns; x++) text += cells[x].character < 0x80 ? (char)cells[x].character : '#';

        return text.erase(text.find_last_not_of(' ') + 1);
    }

    const term_cell &at(int x, int y) { return term_row(&t, y)[x]; }
};
}  // namespace

TEST_F(Term, TextNewLinesAndWrapping)
{
    write("hello\r\nworld");
    EXPECT_EQ(row(0), "hello");
    EXPECT_EQ(row(1), "world");
    EXPECT_EQ(t.cursor.x, 5);

    // The 20th character stays in the last column; the 21st wraps.
    write("\r\n01234567890123456789X");
    EXPECT_EQ(row(2), "01234567890123456789");
    EXPECT_EQ(row(3), "X");
}

TEST_F(Term, NoWrapModeOverwritesTheLastColumn)
{
    write("\033[?7l01234567890123456789XY");
    EXPECT_EQ(row(0), "0123456789012345678Y");
    EXPECT_EQ(row(1), "");
}

TEST_F(Term, ScrollsAtTheBottom)
{
    write("1\r\n2\r\n3\r\n4\r\n5\r\n6\r\n7");
    EXPECT_EQ(row(0), "2");
    EXPECT_EQ(row(5), "7");
}

TEST_F(Term, CursorPositioningAndErasing)
{
    write("abcdefghij\033[1;4H\033[K");
    EXPECT_EQ(row(0), "abc");

    write("\033[3;5HX\033[2;1Hline\033[1K");
    EXPECT_EQ(row(1), "");
    EXPECT_EQ(row(2), "    X");

    write("\033[2J");
    for(int y = 0; y < t.rows; y++) EXPECT_EQ(row(y), "");
}

TEST_F(Term, ErasingUsesTheBackground)
{
    write("\033[44m\033[2J\033[0m");
    EXPECT_EQ(at(3, 3).background, 4);
    write("\033[H\033[41m\033[K");
    EXPECT_EQ(at(10, 0).background, 1);
}

TEST_F(Term, ScrollingRegion)
{
    write("a\r\nb\r\nc\r\nd\r\ne\r\nf");
    write("\033[2;4r");  // Rows 2 to 4; the cursor goes home.
    EXPECT_EQ(t.cursor.y, 0);
    write("\033[4;1H\n");  // A line feed on the region's last row scrolls the region alone.
    EXPECT_EQ(row(0), "a");
    EXPECT_EQ(row(1), "c");
    EXPECT_EQ(row(2), "d");
    EXPECT_EQ(row(3), "");
    EXPECT_EQ(row(4), "e");

    write("\033[2;1H\033M");  // Reverse index on the top row scrolls down.
    EXPECT_EQ(row(1), "");
    EXPECT_EQ(row(2), "c");
}

TEST_F(Term, InsertAndDeleteLinesAndCharacters)
{
    write("a\r\nb\r\nc\r\nd");
    write("\033[2;1H\033[L");
    EXPECT_EQ(row(1), "");
    EXPECT_EQ(row(2), "b");
    write("\033[2M");
    EXPECT_EQ(row(1), "c");
    EXPECT_EQ(row(2), "d");

    write("\033[1;1Habcdef\033[1;2H\033[2P");
    EXPECT_EQ(row(0), "adef");
    write("\033[2@");
    EXPECT_EQ(row(0), "a  def");
    write("\033[1;1H\033[3X");
    EXPECT_EQ(row(0), "   def");
}

TEST_F(Term, Colours)
{
    write("\033[1;31;42mA\033[0;38;5;12mB\033[38;2;0;250;0;48;5;232mC\033[7;94;105mD\033[mE");
    EXPECT_EQ(at(0, 0).foreground, 1);
    EXPECT_EQ(at(0, 0).background, 2);
    EXPECT_EQ(at(0, 0).attributes, TERM_BOLD);
    EXPECT_EQ(at(1, 0).foreground, 12);
    EXPECT_EQ(at(2, 0).foreground, 10);
    EXPECT_EQ(at(2, 0).background, 0);
    EXPECT_EQ(at(3, 0).foreground, 12);
    EXPECT_EQ(at(3, 0).background, 13);
    EXPECT_EQ(at(3, 0).attributes, TERM_REVERSE);
    EXPECT_EQ(at(4, 0).foreground, 7);
    EXPECT_EQ(at(4, 0).attributes, 0);
}

TEST_F(Term, AlternateScreen)
{
    write("main\033[?1049h");
    EXPECT_EQ(row(0), "");
    write("\033[3;3Halt");
    EXPECT_EQ(row(2), "  alt");
    write("\033[?1049l");
    EXPECT_EQ(row(0), "main");
    EXPECT_EQ(row(2), "");
    EXPECT_EQ(t.cursor.x, 4);
    EXPECT_EQ(t.cursor.y, 0);
}

TEST_F(Term, UnicodeAndLineDrawing)
{
    write("\xc3\xa9\xe2\x94\x80\xf0\x9f\x98\x80\xff!");
    EXPECT_EQ(at(0, 0).character, 0xE9u);
    EXPECT_EQ(at(1, 0).character, 0x2500u);
    EXPECT_EQ(at(2, 0).character, 0x1F600u);
    EXPECT_EQ(at(3, 0).character, 0xFFFDu);
    EXPECT_EQ(at(4, 0).character, (uint32_t)'!');

    write("\r\n\033(0lqk\033(Bq\x0eq\x0fq");
    EXPECT_EQ(at(0, 1).character, 0x250Cu);
    EXPECT_EQ(at(1, 1).character, 0x2500u);
    EXPECT_EQ(at(2, 1).character, 0x2510u);
    EXPECT_EQ(at(3, 1).character, (uint32_t)'q');
}

TEST_F(Term, StringsAreDropped)
{
    write("\033]0;a title\007A\033]2;another\033\\B\033P1$r\033\\C");
    EXPECT_EQ(row(0), "ABC");
}

TEST_F(Term, AnswersRequests)
{
    char reply[64];

    write("\033[3;7H\033[6n\033[c\033[>c\033[5n");
    size_t length = term_take_reply(&t, reply, sizeof(reply));

    EXPECT_EQ(std::string(reply, length), "\033[3;7R\033[?1;2c\033[>0;10;1c\033[0n");
    EXPECT_EQ(term_take_reply(&t, reply, sizeof(reply)), 0u);
}

TEST_F(Term, TabsAndRepeat)
{
    write("a\tb\033[3b");
    EXPECT_EQ(row(0), "a       bbbb");
    write("\r\033[5G\033H\r\tc");
    EXPECT_EQ(at(4, 0).character, (uint32_t)'c');
}

TEST_F(Term, SaveAndRestoreTheCursor)
{
    write("\033[2;3H\033[31m\0337\033[H\033[0m\0338x");
    EXPECT_EQ(at(2, 1).character, (uint32_t)'x');
    EXPECT_EQ(at(2, 1).foreground, 1);
}

TEST_F(Term, DirtyRows)
{
    term_clean(&t);
    write("\033[4;1Hx");
    EXPECT_FALSE(t.dirty[0]);
    EXPECT_TRUE(t.dirty[3]);
}

TEST_F(Term, Keys)
{
    char out[8];

    EXPECT_EQ(std::string(out, term_key(&t, TERM_KEY_UP, out)), "\033[A");
    EXPECT_EQ(std::string(out, term_key(&t, TERM_KEY_DELETE, out)), "\033[3~");
    EXPECT_EQ(std::string(out, term_key(&t, TERM_KEY_F1, out)), "\033OP");
    EXPECT_EQ(std::string(out, term_key(&t, TERM_KEY_F12, out)), "\033[24~");
    write("\033[?1h");
    EXPECT_EQ(std::string(out, term_key(&t, TERM_KEY_LEFT, out)), "\033OD");
    EXPECT_EQ(std::string(out, term_key(&t, TERM_KEY_HOME, out)), "\033OH");
}

TEST_F(Term, OriginMode)
{
    write("\033[3;5r\033[?6h\033[1;1Hx\033[10;1Hy");
    EXPECT_EQ(row(2), "x");
    EXPECT_EQ(row(4), "y");
}