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
 * @file chars_tests.cpp
 * @brief Unit tests for lib/text's characters and line reading.
 */

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <text/chars.h>

namespace
{
struct Source
{
    std::string data;
    size_t      at    = 0;
    size_t      chunk = 3;  // Small reads, so lines cross them.
};

long read_source(void *context, void *buffer, size_t bytes)
{
    auto  *s = static_cast<Source *>(context);
    size_t n = std::min({bytes, s->chunk, s->data.size() - s->at});

    memcpy(buffer, s->data.data() + s->at, n);
    s->at += n;

    return (long)n;
}

std::vector<std::string> read_lines(const std::string &data, bool ctrl_z, size_t chunk = 3)
{
    Source s;

    s.data  = data;
    s.chunk = chunk;

    text_reader reader;
    text_line   line;

    std::vector<std::string> lines;

    text_reader_init(&reader, read_source, &s, ctrl_z);

    while(text_reader_next(&reader, &line)) lines.emplace_back(line.text, line.length);

    EXPECT_FALSE(reader.failed);
    EXPECT_EQ(reader.number, lines.size());
    text_reader_free(&reader);

    return lines;
}

std::vector<std::string> split(const std::string &data, bool ctrl_z)
{
    text_file file;
    char     *copy = static_cast<char *>(malloc(data.size() + 1));

    memcpy(copy, data.data(), data.size());
    EXPECT_TRUE(text_file_split(&file, copy, data.size(), ctrl_z));

    std::vector<std::string> lines;

    for(size_t i = 0; i < file.count; i++) lines.emplace_back(file.lines[i].text, file.lines[i].length);

    text_file_free(&file);

    return lines;
}
}  // namespace

TEST(TextChars, Decode)
{
    size_t used;

    EXPECT_EQ(text_decode("A", 1, nullptr, &used), 'A');
    EXPECT_EQ(used, 1u);
    EXPECT_EQ(text_decode("\xC3\xA9x", 3, nullptr, &used), 0xE9u);
    EXPECT_EQ(used, 2u);

    // Not UTF-8: a byte of code page 437, where 0x82 is é.
    EXPECT_EQ(text_decode("\x82x", 2, nullptr, &used), 0xE9u);
    EXPECT_EQ(used, 1u);
    EXPECT_EQ(text_char_count("a\xC3\xA9\x82", 4), 3u);
    EXPECT_EQ(text_skip_chars("a\xC3\xA9z", 4, 2), 3u);
    EXPECT_EQ(text_skip_chars("ab", 2, 5), 2u);
}

TEST(TextChars, FoldAndCollate)
{
    EXPECT_EQ(text_fold('a'), (uint32_t)'A');
    EXPECT_EQ(text_fold(0xE9), 0xC9u);
    EXPECT_EQ(text_collate('e'), (uint32_t)'E');
    EXPECT_EQ(text_collate(0xE9), (uint32_t)'E');   // é
    EXPECT_EQ(text_collate(0xC7), (uint32_t)'C');   // Ç
    EXPECT_EQ(text_collate(0xDF), (uint32_t)'S');   // ß
    EXPECT_EQ(text_collate(0xFF), (uint32_t)'Y');   // ÿ
    EXPECT_EQ(text_collate(0x142), (uint32_t)'L');  // ł
    EXPECT_EQ(text_collate(0x17E), (uint32_t)'Z');  // ž
    EXPECT_EQ(text_collate(0xD7), 0xD7u);           // ×
    EXPECT_EQ(text_collate('1'), (uint32_t)'1');
}

TEST(TextChars, ReaderLines)
{
    EXPECT_EQ(read_lines("", false), std::vector<std::string>{});
    EXPECT_EQ(read_lines("one\r\ntwo\nthree", false), (std::vector<std::string>{"one", "two", "three"}));
    EXPECT_EQ(read_lines("a\n\nb\n", false), (std::vector<std::string>{"a", "", "b"}));
    EXPECT_EQ(read_lines("a\nb\x1A"
                         "c\n",
                         true),
              (std::vector<std::string>{"a", "b"}));
    EXPECT_EQ(read_lines("a\nb\x1A"
                         "c\n",
                         false),
              (std::vector<std::string>{"a", "b\x1A"
                                             "c"}));

    std::string long_line(200000, 'x');

    EXPECT_EQ(read_lines(long_line + "\nend\n", false, 70000), (std::vector<std::string>{long_line, "end"}));
}

TEST(TextChars, Split)
{
    EXPECT_EQ(split("", false), std::vector<std::string>{});
    EXPECT_EQ(split("one\r\ntwo\nthree", false), (std::vector<std::string>{"one", "two", "three"}));
    EXPECT_EQ(split("x\n\x1Ay\n", true), (std::vector<std::string>{"x"}));
    EXPECT_EQ(split("\n", false), (std::vector<std::string>{""}));
}