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
 * @file buffer_tests.cpp
 * @brief Tests of EDIT's text buffer: loading and saving, changes, undo and redo, moving and searching.
 */

#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <editor/buffer.h>

namespace
{

/** Registers the pairs of a double-byte code page from the DBCS.SYS the build makes, for as long as it lives. */
struct Pairs
{
    std::vector<uint8_t> file;
    nls_dbcs             dbcs{};
    uint16_t             codepage;

    explicit Pairs(uint16_t number) : codepage(number)
    {
        std::ifstream in(DOS64_DBCS_SYS, std::ios::binary);

        file = std::vector<uint8_t>(std::istreambuf_iterator<char>(in), {});
        EXPECT_TRUE(nls_dbcs_find(file.data(), file.size(), number, &dbcs));
        nls_dbcs_register(number, &dbcs);
    }

    ~Pairs() { nls_dbcs_register(codepage, nullptr); }
};

struct Buffer
{
    ed_buffer b{};

    Buffer() { EXPECT_TRUE(ed_init(&b, nullptr)); }

    explicit Buffer(const std::string &file, uint16_t codepage = 437)
    {
        EXPECT_TRUE(ed_init(&b, nullptr));
        EXPECT_TRUE(
            ed_load(&b, reinterpret_cast<const uint8_t *>(file.data()), file.size(), nls_codepage_find(codepage)));
    }

    ~Buffer() { ed_free(&b); }

    std::string all() const
    {
        size_t      length;
        char       *text = ed_text(&b, {0, 0}, {b.count - 1, b.lines[b.count - 1].length}, &length);
        std::string s(text, length);

        free(text);
        return s;
    }

    std::string saved(size_t *lost = nullptr) const
    {
        size_t      size;
        uint8_t    *data = ed_save(&b, &size, lost);
        std::string s(reinterpret_cast<char *>(data), size);

        free(data);
        return s;
    }

    void insert(ed_pos at, const std::string &text)
    { EXPECT_TRUE(ed_insert(&b, at, text.data(), text.size(), nullptr)); }
};

}  // namespace

TEST(EditorBuffer, LoadsAndSavesLineEndings)
{
    Buffer dos("one\r\ntwo\r\n");

    EXPECT_EQ(dos.b.count, 2u);
    EXPECT_EQ(dos.b.eol, ED_EOL_CRLF);
    EXPECT_TRUE(dos.b.final_eol);
    EXPECT_EQ(dos.all(), "one\ntwo");
    EXPECT_EQ(dos.saved(), "one\r\ntwo\r\n");

    Buffer unix_file("a\nb\nc");

    EXPECT_EQ(unix_file.b.eol, ED_EOL_LF);
    EXPECT_FALSE(unix_file.b.final_eol);
    EXPECT_EQ(unix_file.b.count, 3u);
    EXPECT_EQ(unix_file.saved(), "a\nb\nc");

    Buffer mac("x\ry\r");

    EXPECT_EQ(mac.b.eol, ED_EOL_CR);
    EXPECT_EQ(mac.saved(), "x\ry\r");

    // DOS's end of file goes; an empty file is one empty line.
    Buffer eof("end\r\n\x1A");

    EXPECT_EQ(eof.saved(), "end\r\n");

    Buffer empty("");

    EXPECT_EQ(empty.b.count, 1u);
    EXPECT_EQ(empty.saved(), "");

    // Converting is changing eol.
    unix_file.b.eol = ED_EOL_CRLF;
    EXPECT_EQ(unix_file.saved(), "a\r\nb\r\nc");
}

TEST(EditorBuffer, Encodings)
{
    // Code page 437: é is 82h, and comes back as it was.
    Buffer cp("caf\x82\r\n");

    EXPECT_EQ(cp.b.encoding, ED_ENCODING_CODEPAGE);
    EXPECT_EQ(cp.all(), "caf\xC3\xA9");
    EXPECT_EQ(cp.saved(), "caf\x82\r\n");

    // Valid UTF-8 with bytes above 7Fh is UTF-8; a byte order mark is kept.
    Buffer utf8("caf\xC3\xA9\n");

    EXPECT_EQ(utf8.b.encoding, ED_ENCODING_UTF8);
    EXPECT_EQ(utf8.saved(), "caf\xC3\xA9\n");

    Buffer bom("\xEF\xBB\xBFhi\n");

    EXPECT_EQ(bom.b.encoding, ED_ENCODING_UTF8_BOM);
    EXPECT_EQ(bom.all(), "hi");
    EXPECT_EQ(bom.saved(), "\xEF\xBB\xBFhi\n");

    Buffer utf16(std::string("\xFF\xFEh\0i\0\r\0\n\0", 10));

    EXPECT_EQ(utf16.b.encoding, ED_ENCODING_UTF16LE);
    EXPECT_EQ(utf16.all(), "hi");
    EXPECT_EQ(utf16.saved(), std::string("\xFF\xFEh\0i\0\r\0\n\0", 10));

    // What the code page lacks is counted, and written as its replacement.
    utf8.b.encoding = ED_ENCODING_CODEPAGE;
    utf8.insert({0, 0}, "\xE2\x82\xAC");  // The euro sign, not in 437.

    size_t lost = 0;

    EXPECT_EQ(utf8.saved(&lost), "_caf\x82\n");
    EXPECT_EQ(lost, 1u);
}

TEST(EditorBuffer, LettersWithMarks)
{
    // Code page 777's 89h is a with ogonek and acute, which Unicode has as a letter and a mark (D059).
    Buffer cp("\x89x\r\n", 777);

    EXPECT_EQ(cp.all(), "\xC4\x85\xCC\x81x");
    EXPECT_EQ(cp.saved(), "\x89x\r\n");

    // Typed in NFD, they are saved as the byte too.
    cp.insert({0, 0}, "a\xCC\xA8\xCC\x81");
    EXPECT_EQ(cp.saved(), "\x89\x89x\r\n");
}

TEST(EditorBuffer, InsertAndDeleteAcrossLines)
{
    Buffer b("first\nsecond\nthird\n");
    ed_pos end;

    ASSERT_TRUE(ed_insert(&b.b, {1, 3}, "X\nY\nZ", 5, &end));
    EXPECT_EQ(b.all(), "first\nsecX\nY\nZond\nthird");
    EXPECT_EQ(end.line, 3u);
    EXPECT_EQ(end.offset, 1u);

    ASSERT_TRUE(ed_delete(&b.b, {0, 2}, {3, 2}));
    EXPECT_EQ(b.all(), "find\nthird");

    // Either way round, and nothing deleted when they are the same.
    ASSERT_TRUE(ed_delete(&b.b, {1, 5}, {0, 4}));
    EXPECT_EQ(b.all(), "find");
    ASSERT_TRUE(ed_delete(&b.b, {0, 1}, {0, 1}));
    EXPECT_EQ(b.all(), "find");

    // A line of any length.
    std::string big(100000, 'z');

    b.insert({0, 0}, big);
    EXPECT_EQ(b.b.lines[0].length, 100004u);
}

TEST(EditorBuffer, UndoRedoAndTyping)
{
    Buffer b;
    ed_pos cursor;

    // Typed one character at a time: one change up to the blank.
    for(char c : std::string("hello world"))
    {
        ed_pos at = {0, b.b.lines[0].length};

        ASSERT_TRUE(ed_insert(&b.b, at, &c, 1, nullptr));
    }

    EXPECT_TRUE(b.b.modified);
    ASSERT_TRUE(ed_undo(&b.b, &cursor));
    EXPECT_EQ(b.all(), "hello ");
    EXPECT_EQ(cursor.offset, 6u);
    ASSERT_TRUE(ed_undo(&b.b, &cursor));
    EXPECT_EQ(b.all(), "");
    EXPECT_FALSE(b.b.modified);
    EXPECT_FALSE(ed_undo(&b.b, &cursor));

    ASSERT_TRUE(ed_redo(&b.b, &cursor));
    ASSERT_TRUE(ed_redo(&b.b, &cursor));
    EXPECT_EQ(b.all(), "hello world");
    EXPECT_FALSE(ed_redo(&b.b, &cursor));

    // Backspaces make one change too; a move breaks it.
    ed_mark_saved(&b.b);
    ASSERT_TRUE(ed_delete(&b.b, {0, 10}, {0, 11}));
    ASSERT_TRUE(ed_delete(&b.b, {0, 9}, {0, 10}));
    ed_break_merge(&b.b);
    ASSERT_TRUE(ed_delete(&b.b, {0, 8}, {0, 9}));
    EXPECT_EQ(b.all(), "hello wo");
    ASSERT_TRUE(ed_undo(&b.b, &cursor));
    EXPECT_EQ(b.all(), "hello wor");
    ASSERT_TRUE(ed_undo(&b.b, &cursor));
    EXPECT_EQ(b.all(), "hello world");
    EXPECT_FALSE(b.b.modified);

    // A new change after undoing drops what could be redone.
    b.insert({0, 0}, "X");
    EXPECT_FALSE(ed_can_redo(&b.b));
}

TEST(EditorBuffer, GroupsAndReplaceAll)
{
    Buffer b("cat Cat\ncatalogue cat\n");
    ed_pos cursor;

    EXPECT_EQ(ed_replace_all(&b.b, "cat", "dog", ED_FIND_WORD), 3);
    EXPECT_EQ(b.all(), "dog dog\ncatalogue dog");
    ASSERT_TRUE(ed_undo(&b.b, &cursor));
    EXPECT_EQ(b.all(), "cat Cat\ncatalogue cat");
    EXPECT_FALSE(b.b.modified);

    EXPECT_EQ(ed_replace_all(&b.b, "cat", "c", ED_FIND_CASE), 3);
    EXPECT_EQ(b.all(), "c Cat\ncalogue c");
}

TEST(EditorBuffer, Find)
{
    Buffer b("alpha beta\nGamma beta\ndelta\n");
    ed_pos start, end;

    ASSERT_TRUE(ed_find(&b.b, "beta", {0, 0}, 0, &start, &end));
    EXPECT_EQ(start.line, 0u);
    EXPECT_EQ(start.offset, 6u);
    EXPECT_EQ(end.offset, 10u);

    ASSERT_TRUE(ed_find(&b.b, "beta", {0, 7}, 0, &start, &end));
    EXPECT_EQ(start.line, 1u);

    // Not past the end unless wrapping.
    EXPECT_FALSE(ed_find(&b.b, "alpha", {1, 0}, 0, &start, &end));
    ASSERT_TRUE(ed_find(&b.b, "alpha", {1, 0}, ED_FIND_WRAP, &start, &end));
    EXPECT_EQ(start.line, 0u);

    // Case, backwards, and whole words.
    EXPECT_FALSE(ed_find(&b.b, "gamma", {0, 0}, ED_FIND_CASE, &start, &end));
    ASSERT_TRUE(ed_find(&b.b, "gamma", {0, 0}, 0, &start, &end));
    ASSERT_TRUE(ed_find(&b.b, "beta", {2, 0}, ED_FIND_BACKWARD, &start, &end));
    EXPECT_EQ(start.line, 1u);
    ASSERT_TRUE(ed_find(&b.b, "beta", {1, 6}, ED_FIND_BACKWARD, &start, &end));
    EXPECT_EQ(start.line, 0u);
    EXPECT_FALSE(ed_find(&b.b, "elt", {0, 0}, ED_FIND_WORD, &start, &end));

    // Letters beyond ASCII ignore case too.
    Buffer accents("\xC3\x89T\xC3\x89\n");

    ASSERT_TRUE(ed_find(&accents.b, "\xC3\xA9t\xC3\xA9", {0, 0}, 0, &start, &end));
}

TEST(EditorBuffer, ColumnsAndWords)
{
    Buffer         b("\tab\xC3\xA9 cd\nef\n");
    const ed_line *line = &b.b.lines[0];

    EXPECT_EQ(ed_column(line, 1, 8, nullptr), 8u);
    EXPECT_EQ(ed_column(line, 5, 8, nullptr), 11u);    // The é is one column.
    EXPECT_EQ(ed_offset_at(line, 3, 8, nullptr), 0u);  // Inside the tab.
    EXPECT_EQ(ed_offset_at(line, 9, 8, nullptr), 2u);
    EXPECT_EQ(ed_offset_at(line, 99, 8, nullptr), line->length);
    EXPECT_EQ(ed_next_char(line, 3), 5u);
    EXPECT_EQ(ed_prev_char(line, 5), 3u);

    ed_pos next = ed_next_word(&b.b, {0, 1});

    EXPECT_EQ(next.offset, 6u);
    next = ed_next_word(&b.b, {0, line->length});
    EXPECT_EQ(next.line, 1u);

    ed_pos prev = ed_prev_word(&b.b, {0, 7});

    EXPECT_EQ(prev.offset, 6u);
    prev = ed_prev_word(&b.b, {1, 0});
    EXPECT_EQ(prev.line, 0u);
    EXPECT_EQ(prev.offset, 6u);
}

TEST(EditorBuffer, DoubleByteFiles)
{
    Pairs pairs(932);

    // Shift-JIS: "A日本語" then a half-width katakana and a line of its own; each pair is one character.
    std::string sjis = "A\x93\xFA\x96\x7B\x8C\xEA\xB1\r\n\x82\xA0\r\n";
    Buffer      b(sjis, 932);

    EXPECT_EQ(b.b.encoding, ED_ENCODING_CODEPAGE);
    EXPECT_EQ(b.b.count, 2u);
    EXPECT_EQ(b.all(), "A\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E\xEF\xBD\xB1\n\xE3\x81\x82");

    // Written back as the pairs, with one typed: a single change for undo.
    size_t lost = 99;

    EXPECT_EQ(b.saved(&lost), sjis);
    EXPECT_EQ(lost, 0u);

    ed_pos cursor;

    b.insert({1, 3}, "\xE3\x81\x84");  // い
    b.insert({1, 6}, "\xE3\x81\x86");  // う
    EXPECT_EQ(b.saved(), "A\x93\xFA\x96\x7B\x8C\xEA\xB1\r\n\x82\xA0\x82\xA2\x82\xA4\r\n");
    ASSERT_TRUE(ed_undo(&b.b, &cursor));
    EXPECT_EQ(b.saved(), sjis);

    // A character the code page lacks is lost; a lead byte without its trail byte is one character too.
    b.insert({1, 0}, "\xC3\xA9");
    EXPECT_EQ(b.saved(&lost), "A\x93\xFA\x96\x7B\x8C\xEA\xB1\r\n_\x82\xA0\r\n");
    EXPECT_EQ(lost, 1u);

    Buffer cut("\x93\r\nB", 932);

    EXPECT_EQ(cut.b.count, 2u);
    EXPECT_EQ(cut.all(), "\xEF\xBF\xBD\nB");
}

TEST(EditorBuffer, DoubleByteCells)
{
    Pairs               pairs(932);
    const nls_codepage *cp932 = nls_codepage_find(932);
    const nls_codepage *cp437 = nls_codepage_find(437);

    // Pairs take two cells on a double-byte screen; single bytes, ASCII and what the code page lacks take one.
    EXPECT_EQ(ed_cells(cp932, 0x65E5), 2u);  // 日
    EXPECT_EQ(ed_cells(cp932, 0xFF71), 1u);  // Half-width ｱ
    EXPECT_EQ(ed_cells(cp932, 'A'), 1u);
    EXPECT_EQ(ed_cells(cp932, 0x0E01), 1u);  // Thai: shown as '?'
    EXPECT_EQ(ed_cells(cp437, 0x65E5), 1u);
    EXPECT_EQ(ed_cells(nullptr, 0x65E5), 1u);

    // "a日\tｱ本b": a at 0, 日 at 1-2, the tab to 8, ｱ at 8, 本 at 9-10, b at 11.
    Buffer         b("a\xE6\x97\xA5\t\xEF\xBD\xB1\xE6\x9C\xAC"
                     "b\n");
    const ed_line *line = &b.b.lines[0];

    EXPECT_EQ(ed_column(line, 1, 8, cp932), 1u);
    EXPECT_EQ(ed_column(line, 4, 8, cp932), 3u);
    EXPECT_EQ(ed_column(line, 5, 8, cp932), 8u);
    EXPECT_EQ(ed_column(line, 8, 8, cp932), 9u);
    EXPECT_EQ(ed_column(line, 11, 8, cp932), 11u);
    EXPECT_EQ(ed_column(line, 12, 8, cp932), 12u);
    EXPECT_EQ(ed_column(line, 11, 8, cp437), 10u);  // One cell each on a single-byte screen.

    // A column in a wide character's second cell is the character's.
    EXPECT_EQ(ed_offset_at(line, 1, 8, cp932), 1u);
    EXPECT_EQ(ed_offset_at(line, 2, 8, cp932), 1u);
    EXPECT_EQ(ed_offset_at(line, 3, 8, cp932), 4u);
    EXPECT_EQ(ed_offset_at(line, 9, 8, cp932), 8u);
    EXPECT_EQ(ed_offset_at(line, 10, 8, cp932), 8u);
    EXPECT_EQ(ed_offset_at(line, 11, 8, cp932), 11u);
    EXPECT_EQ(ed_offset_at(line, 99, 8, cp932), line->length);

    // Moving and deleting take a whole character.
    EXPECT_EQ(ed_next_char(line, 1), 4u);
    EXPECT_EQ(ed_prev_char(line, 11), 8u);
    ASSERT_TRUE(ed_delete(&b.b, {0, ed_prev_char(line, 4)}, {0, 4}));
    EXPECT_EQ(b.all(), "a\t\xEF\xBD\xB1\xE6\x9C\xAC"
                       "b");
}

TEST(EditorBuffer, TypingWideCharactersMergesIntoOneChange)
{
    Buffer b;
    ed_pos cursor;

    b.insert({0, 0}, "\xE6\x97\xA5");
    b.insert({0, 3}, "\xE6\x9C\xAC");
    b.insert({0, 6}, "x");
    EXPECT_EQ(b.all(), "\xE6\x97\xA5\xE6\x9C\xACx");
    ASSERT_TRUE(ed_undo(&b.b, &cursor));
    EXPECT_EQ(b.all(), "");

    // Text of more than one character is a change of its own, as a paste is.
    b.insert({0, 0}, "a");
    b.insert({0, 1}, "bc");
    ASSERT_TRUE(ed_undo(&b.b, &cursor));
    EXPECT_EQ(b.all(), "a");
}