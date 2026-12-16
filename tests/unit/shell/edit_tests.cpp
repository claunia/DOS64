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
 * @file edit_tests.cpp
 * @brief Unit tests for lib/shell's line editor and history.
 */

#include <string>

#include <gtest/gtest.h>

#include <shell/edit.h>

namespace
{

void type(shell_editor *editor, const char *text)
{
    for(; *text; text++) shell_editor_do(editor, SHELL_EDIT_CHAR, *text);
}

std::string line(const shell_editor &editor) { return std::string(editor.text, editor.length); }

}  // namespace

TEST(ShellEdit, TypingAndMoving)
{
    shell_editor editor{};

    shell_editor_start(&editor, nullptr);
    type(&editor, "dir /w");
    EXPECT_EQ(line(editor), "dir /w");
    EXPECT_EQ(editor.cursor, 6u);

    shell_editor_do(&editor, SHELL_EDIT_HOME, 0);
    type(&editor, "*");
    EXPECT_EQ(line(editor), "*dir /w");

    shell_editor_do(&editor, SHELL_EDIT_END, 0);
    EXPECT_FALSE(shell_editor_do(&editor, SHELL_EDIT_RIGHT, 0));
    shell_editor_do(&editor, SHELL_EDIT_WORD_LEFT, 0);
    EXPECT_EQ(editor.cursor, 5u);
    shell_editor_do(&editor, SHELL_EDIT_WORD_LEFT, 0);
    EXPECT_EQ(editor.cursor, 0u);
    EXPECT_FALSE(shell_editor_do(&editor, SHELL_EDIT_LEFT, 0));
    shell_editor_do(&editor, SHELL_EDIT_WORD_RIGHT, 0);
    EXPECT_EQ(editor.cursor, 5u);

    shell_editor_do(&editor, SHELL_EDIT_INSERT, 0);
    type(&editor, "/p");
    EXPECT_EQ(line(editor), "*dir /p");
    type(&editor, "x");
    EXPECT_EQ(line(editor), "*dir /px") << "overstrike at the end adds";
}

TEST(ShellEdit, Deleting)
{
    shell_editor editor{};

    shell_editor_start(&editor, nullptr);
    type(&editor, "copy one two three");
    shell_editor_do(&editor, SHELL_EDIT_BACKSPACE, 0);
    EXPECT_EQ(line(editor), "copy one two thre");
    shell_editor_do(&editor, SHELL_EDIT_DELETE_WORD_LEFT, 0);
    EXPECT_EQ(line(editor), "copy one two ");
    shell_editor_do(&editor, SHELL_EDIT_HOME, 0);
    shell_editor_do(&editor, SHELL_EDIT_DELETE_WORD_RIGHT, 0);
    EXPECT_EQ(line(editor), "one two ");
    shell_editor_do(&editor, SHELL_EDIT_DELETE, 0);
    EXPECT_EQ(line(editor), "ne two ");
    shell_editor_do(&editor, SHELL_EDIT_WORD_RIGHT, 0);
    shell_editor_do(&editor, SHELL_EDIT_DELETE_TO_END, 0);
    EXPECT_EQ(line(editor), "ne ");
    shell_editor_do(&editor, SHELL_EDIT_LEFT, 0);
    shell_editor_do(&editor, SHELL_EDIT_DELETE_TO_START, 0);
    EXPECT_EQ(line(editor), " ");
    shell_editor_do(&editor, SHELL_EDIT_CLEAR, 0);
    EXPECT_EQ(line(editor), "");
    EXPECT_FALSE(shell_editor_do(&editor, SHELL_EDIT_BACKSPACE, 0));
}

TEST(ShellEdit, HistoryKeepsLines)
{
    shell_history history;

    shell_history_init(&history, 3);
    shell_history_add(&history, "one");
    shell_history_add(&history, "one");
    shell_history_add(&history, "@secret");
    shell_history_add(&history, "two");
    shell_history_add(&history, "three");
    shell_history_add(&history, "four");
    ASSERT_EQ(history.count, 3u);
    EXPECT_STREQ(history.lines[0], "two") << "the oldest goes first";

    history.min_length = 4;
    shell_history_add(&history, "abc");
    EXPECT_EQ(history.count, 3u);
    shell_history_free(&history);
}

TEST(ShellEdit, Recall)
{
    shell_history history;
    shell_editor  editor{};

    shell_history_init(&history, 10);
    shell_history_add(&history, "dir");
    shell_history_add(&history, "copy a b");
    shell_history_add(&history, "del x");
    shell_history_add(&history, "dir /w");

    shell_editor_start(&editor, &history);
    ASSERT_TRUE(shell_editor_do(&editor, SHELL_EDIT_PREVIOUS, 0));
    EXPECT_EQ(line(editor), "dir /w");
    shell_editor_do(&editor, SHELL_EDIT_PREVIOUS, 0);
    EXPECT_EQ(line(editor), "del x");
    shell_editor_do(&editor, SHELL_EDIT_NEXT, 0);
    EXPECT_EQ(line(editor), "dir /w");
    shell_editor_do(&editor, SHELL_EDIT_NEXT, 0);
    EXPECT_EQ(line(editor), "dir") << "round the end";

    // What was typed is matched.
    shell_editor_start(&editor, &history);
    type(&editor, "di");
    shell_editor_do(&editor, SHELL_EDIT_PREVIOUS, 0);
    EXPECT_EQ(line(editor), "dir /w");
    shell_editor_do(&editor, SHELL_EDIT_PREVIOUS, 0);
    EXPECT_EQ(line(editor), "dir");
    shell_editor_do(&editor, SHELL_EDIT_PREVIOUS, 0);
    EXPECT_EQ(line(editor), "dir /w");

    shell_editor_start(&editor, &history);
    type(&editor, "zz");
    EXPECT_FALSE(shell_editor_do(&editor, SHELL_EDIT_PREVIOUS, 0));
    EXPECT_EQ(line(editor), "zz");

    history.wrap = false;
    shell_editor_start(&editor, &history);
    shell_editor_do(&editor, SHELL_EDIT_NEXT, 0);
    EXPECT_EQ(line(editor), "dir") << "Down from a new line is the oldest";
    EXPECT_FALSE(shell_editor_do(&editor, SHELL_EDIT_PREVIOUS, 0));
    shell_history_free(&history);
}

TEST(ShellEdit, HistoryKeys)
{
    shell_history history;
    shell_editor  editor{};

    shell_history_init(&history, 10);
    shell_history_add(&history, "first");
    shell_history_add(&history, "echo hello world");

    shell_editor_start(&editor, &history);
    type(&editor, "echo ");
    ASSERT_TRUE(shell_editor_do(&editor, SHELL_EDIT_FILL, 0));
    EXPECT_EQ(line(editor), "echo hello world");

    shell_editor_start(&editor, &history);
    shell_editor_do(&editor, SHELL_EDIT_LAST, 0);
    EXPECT_EQ(line(editor), "echo hello world");
    shell_editor_do(&editor, SHELL_EDIT_FORGET, 0);
    EXPECT_EQ(history.count, 1u);
    EXPECT_EQ(line(editor), "first");

    shell_editor_start(&editor, &history);
    type(&editor, "later");
    shell_editor_do(&editor, SHELL_EDIT_KEEP, 0);
    EXPECT_EQ(line(editor), "");
    EXPECT_EQ(history.count, 2u);
    EXPECT_STREQ(history.lines[1], "later");
    shell_history_free(&history);
}

TEST(ShellEdit, Replace)
{
    shell_editor editor{};

    shell_editor_start(&editor, nullptr);
    type(&editor, "copy au b:");
    ASSERT_TRUE(shell_editor_replace(&editor, 5, 7, "AUTOEXEC.BAT"));
    EXPECT_EQ(line(editor), "copy AUTOEXEC.BAT b:");
    EXPECT_EQ(editor.cursor, 17u);
    ASSERT_TRUE(shell_editor_replace(&editor, 5, 17, "\"Long Name.txt\""));
    EXPECT_EQ(line(editor), "copy \"Long Name.txt\" b:");

    std::string big(SHELL_EDIT_MAX, 'x');

    EXPECT_FALSE(shell_editor_replace(&editor, 0, 0, big.c_str()));
    EXPECT_EQ(line(editor), "copy \"Long Name.txt\" b:");
}

TEST(ShellEdit, Utf8Characters)
{
    shell_editor editor{};

    shell_editor_start(&editor, nullptr);
    type(&editor, "caf");
    ASSERT_TRUE(shell_editor_insert(&editor, "\xC3\xA9", 2));
    type(&editor, "!");
    EXPECT_EQ(line(editor), "caf\xC3\xA9!");
    EXPECT_EQ(shell_text_cells(editor.text, editor.length), 5u);

    // Left goes over the whole é, and Backspace takes it whole.
    shell_editor_do(&editor, SHELL_EDIT_LEFT, 0);
    shell_editor_do(&editor, SHELL_EDIT_LEFT, 0);
    EXPECT_EQ(editor.cursor, 3u);
    shell_editor_do(&editor, SHELL_EDIT_RIGHT, 0);
    EXPECT_EQ(editor.cursor, 5u);
    shell_editor_do(&editor, SHELL_EDIT_BACKSPACE, 0);
    EXPECT_EQ(line(editor), "caf!");

    // Overstrike puts a character over a longer one; Delete takes a whole one.
    shell_editor_set(&editor, "\xE2\x82\xAC"
                              "5");
    shell_editor_do(&editor, SHELL_EDIT_HOME, 0);
    editor.overstrike = true;
    ASSERT_TRUE(shell_editor_insert(&editor, "$", 1));
    EXPECT_EQ(line(editor), "$5");
    editor.overstrike = false;
    shell_editor_set(&editor, "\xC3\xB1x");
    shell_editor_do(&editor, SHELL_EDIT_HOME, 0);
    shell_editor_do(&editor, SHELL_EDIT_DELETE, 0);
    EXPECT_EQ(line(editor), "x");
}

TEST(ShellEdit, Utf8Fill)
{
    shell_history history;
    shell_editor  editor{};

    shell_history_init(&history, 10);
    shell_history_add(&history, "dir \xC3\xA9t\xC3\xA9.txt");

    // F3 goes on from the same character of the last line, not the same byte.
    shell_editor_start(&editor, &history);
    type(&editor, "type ");
    ASSERT_TRUE(shell_editor_do(&editor, SHELL_EDIT_FILL, 0));
    EXPECT_EQ(line(editor), "type t\xC3\xA9.txt");
    shell_history_free(&history);

    EXPECT_EQ(shell_text_previous("a\xE2\x82\xAC", 4), 1u);
    EXPECT_EQ(shell_text_next("a\xE2\x82\xAC", 4, 1), 4u);
}

TEST(ShellEdit, WideCharacters)
{
    const std::string text = "日本語.TXT ｱ한€";

    // One a character, until wide ones take two cells in a double-byte code page; half-width katakana take one.
    EXPECT_EQ(shell_text_cells(text.data(), text.size()), 11u);
    shell_text_set_wide(true);
    EXPECT_EQ(shell_text_cells(text.data(), text.size()), 15u);
    shell_text_set_wide(false);
    EXPECT_EQ(shell_text_cells(text.data(), text.size()), 11u);
}