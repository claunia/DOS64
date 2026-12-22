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
 * @file edit_view_tests.cpp
 * @brief RBASIC's editor model: lines checked when the cursor leaves them, as QBasic 1.1's editor was seen to do.
 *
 * What QBasic 1.1 did, measured in its editor on MS-DOS 6.22: a line is listed again when the cursor leaves it
 * (`print  x+1, "a" : goto 10 'hi` became `PRINT x + 1, "a": GOTO 10 'hi`); Enter on a line with an error leaves the
 * cursor on it at the error's column (`x = (`: Expected: expression, column 5) and makes no new line; typing `sub foo`
 * makes the SUB, its END SUB and an empty line between, the cursor on that line; Home goes to the first character
 * that is not a blank; a selection across lines takes whole lines.
 */

#include <gtest/gtest.h>

#include <string>

#include "edit/edit.h"

namespace
{
struct Doc
{
    rbe_doc  doc{};
    rbe_view view{};

    explicit Doc(const std::string &text = "")
    {
        doc.prog = rbf_program_new();
        if(!text.empty()) rbf_program_load(doc.prog, text.data(), text.size());
        rbe_view_init(&view, &doc, doc.prog->procs[0]);
    }

    ~Doc() { rbf_program_free(doc.prog); }

    std::string line(uint32_t n) const
    {
        char buf[600];
        rbe_line_text(&view, n, buf, sizeof(buf));
        return buf;
    }

    void type(const std::string &s)
    {
        for(char c : s) rbe_type(&view, c, false);
    }

    std::string save() const
    {
        size_t      len  = 0;
        char       *text = rbf_program_save(doc.prog, &len);
        std::string out;
        for(size_t i = 0; i < len; i++)
            if(text[i] != '\r') out += text[i];
        free(text);
        return out;
    }
};
}  // namespace

TEST(EditView, AnEmptyProgramHasTheLineToTypeOn)
{
    Doc d;
    EXPECT_EQ(rbe_lines(&d.view), 1u);
    EXPECT_EQ(d.line(0), "");
}

TEST(EditView, ALineIsListedWhenTheCursorLeavesIt)
{
    Doc d;
    d.type("print  x+1, \"a\" : goto 10 'hi");
    EXPECT_EQ(d.line(0), "print  x+1, \"a\" : goto 10 'hi");
    rbe_result r = rbe_enter(&d.view);
    EXPECT_EQ(r.status, RBE_OK);
    EXPECT_EQ(d.line(0), "PRINT x + 1, \"a\": GOTO 10 'hi");
    EXPECT_EQ(d.view.cursor.line, 1u);
    EXPECT_EQ(d.view.cursor.col, 0u);
    EXPECT_TRUE(d.doc.modified);
}

TEST(EditView, AnErrorKeepsTheCursorOnItsLine)
{
    Doc d;
    d.type("x = (");
    rbe_result r = rbe_enter(&d.view);
    EXPECT_EQ(r.status, RBE_ERROR);
    EXPECT_STREQ(r.message, "Expected: expression");
    EXPECT_EQ(r.col, 5u);
    EXPECT_EQ(d.view.cursor.line, 0u);
    EXPECT_EQ(d.view.cursor.col, 5u);
    EXPECT_EQ(d.line(0), "x = (");
    // Left without a change, it is not checked again.
    r = rbe_goto(&d.view, 1, 0);
    EXPECT_EQ(r.status, RBE_OK);
    EXPECT_EQ(d.view.cursor.line, 1u);
}

TEST(EditView, MovingAwayChecksTheLine)
{
    Doc d("a = 1\nb = 2\n");
    rbe_goto(&d.view, 0, 5);
    d.type(" +");
    rbe_result r = rbe_goto(&d.view, 1, 0);
    EXPECT_EQ(r.status, RBE_ERROR);
    EXPECT_EQ(d.view.cursor.line, 0u);
    rbe_backspace(&d.view);
    rbe_backspace(&d.view);
    d.type("+2");
    r = rbe_goto(&d.view, 1, 0);
    EXPECT_EQ(r.status, RBE_OK);
    EXPECT_EQ(d.line(0), "a = 1 + 2");
}

TEST(EditView, EnterSplitsAndIndents)
{
    Doc d("FOR i = 1 TO 3\n    PRINT i: PRINT j\nNEXT\n");
    rbe_goto(&d.view, 1, 13);
    rbe_result r = rbe_enter(&d.view);
    EXPECT_EQ(r.status, RBE_OK);
    EXPECT_EQ(d.line(1), "    PRINT i:");
    EXPECT_EQ(d.view.cursor.line, 2u);
    EXPECT_EQ(d.view.cursor.col, 4u);
    rbe_goto(&d.view, 3, 0);
    EXPECT_EQ(d.line(2), "    PRINT j");
    EXPECT_EQ(d.line(3), "NEXT");
}

TEST(EditView, EnterAtTheEndOfALineMakesAnIndentedEmptyLine)
{
    Doc d("IF a THEN\n    b = 1\nEND IF\n");
    rbe_goto(&d.view, 1, 9);
    rbe_enter(&d.view);
    EXPECT_EQ(rbe_lines(&d.view), 5u);
    EXPECT_EQ(d.line(2), "");
    EXPECT_EQ(d.view.cursor.col, 4u);
    d.type("c = 2");
    rbe_goto(&d.view, 3, 0);
    EXPECT_EQ(d.line(2), "    c = 2");
}

TEST(EditView, TypingASubMakesItsProcedure)
{
    Doc d("PRINT 1\n");
    rbe_goto(&d.view, 1, 0);
    d.type("sub foo");
    rbe_result r = rbe_enter(&d.view);
    ASSERT_EQ(r.status, RBE_NEW_PROC);
    ASSERT_NE(r.proc, nullptr);
    EXPECT_EQ(d.doc.prog->nprocs, 2u);
    EXPECT_EQ(d.doc.prog->procs[0]->nlines, 1u);
    rbe_view sub;
    rbe_view_init(&sub, &d.doc, r.proc);
    char buf[64];
    rbe_line_text(&sub, 0, buf, sizeof(buf));
    EXPECT_STREQ(buf, "SUB foo");
    rbe_line_text(&sub, 1, buf, sizeof(buf));
    EXPECT_STREQ(buf, "");
    rbe_line_text(&sub, 2, buf, sizeof(buf));
    EXPECT_STREQ(buf, "END SUB");
    EXPECT_EQ(rbe_header(r.proc), 0u);
}

TEST(EditView, EditingASubsOwnHeaderMakesNoOther)
{
    Doc d("SUB foo\nEND SUB\n");
    ASSERT_EQ(d.doc.prog->nprocs, 2u);
    rbe_view v;
    rbe_view_init(&v, &d.doc, d.doc.prog->procs[1]);
    rbe_goto(&v, 0, 7);
    for(char c : std::string(" (a)")) rbe_type(&v, c, false);
    rbe_result r = rbe_goto(&v, 1, 0);
    EXPECT_EQ(r.status, RBE_OK);
    EXPECT_EQ(d.doc.prog->nprocs, 2u);
    char buf[64];
    rbe_line_text(&v, 0, buf, sizeof(buf));
    EXPECT_STREQ(buf, "SUB foo (a)");
}

TEST(EditView, ASecondSubOfTheSameNameIsADuplicate)
{
    Doc d("SUB foo\nEND SUB\n");
    d.type("FUNCTION foo");
    rbe_result r = rbe_enter(&d.view);
    EXPECT_EQ(r.status, RBE_DUPLICATE);
    EXPECT_STREQ(r.message, "Duplicate definition");
}

TEST(EditView, HomeGoesToTheFirstCharacter)
{
    Doc d("    PRINT 1\n\n");
    EXPECT_EQ(rbe_first_column(&d.view, 0), 4u);
    EXPECT_EQ(rbe_first_column(&d.view, 1), 0u);
}

TEST(EditView, TypingPastTheEndPadsWithBlanks)
{
    Doc d("A = 1\n");
    rbe_goto(&d.view, 0, 10);
    d.type("'c");
    EXPECT_EQ(d.line(0), "A = 1     'c");
}

TEST(EditView, OvertypeReplaces)
{
    Doc d("A = 1\n");
    rbe_goto(&d.view, 0, 4);
    rbe_type(&d.view, '7', true);
    rbe_goto(&d.view, 1, 0);
    EXPECT_EQ(d.line(0), "A = 7");
}

TEST(EditView, BackspaceJoinsLines)
{
    Doc d("A = 1\nB = 2\n");
    rbe_goto(&d.view, 1, 0);
    rbe_backspace(&d.view);
    EXPECT_EQ(d.view.cursor.line, 0u);
    EXPECT_EQ(d.view.cursor.col, 5u);
    EXPECT_EQ(d.line(0), "A = 1B = 2");
    EXPECT_EQ(rbe_lines(&d.view), 2u);
}

TEST(EditView, DelJoinsTheNextLine)
{
    Doc d("A = 1\n:B = 2\n");
    rbe_goto(&d.view, 0, 5);
    rbe_delete(&d.view);
    EXPECT_EQ(d.line(0), "A = 1: B = 2");
    EXPECT_EQ(rbe_lines(&d.view), 2u);
}

TEST(EditView, TabGoesToTheNextStop)
{
    Doc d;
    rbe_tab(&d.view, 8, false);
    d.type("X");
    EXPECT_EQ(d.line(0), "        X");
    EXPECT_EQ(d.view.cursor.col, 9u);
}

TEST(EditView, WordsLeftAndRight)
{
    Doc d("PRINT alpha, beta\nGOTO top\n");
    rbe_word_right(&d.view);
    EXPECT_EQ(d.view.cursor.col, 6u);
    rbe_word_right(&d.view);
    EXPECT_EQ(d.view.cursor.col, 13u);
    rbe_word_right(&d.view);
    EXPECT_EQ(d.view.cursor.line, 1u);
    EXPECT_EQ(d.view.cursor.col, 0u);
    rbe_word_left(&d.view);
    EXPECT_EQ(d.view.cursor.line, 0u);
    EXPECT_EQ(d.view.cursor.col, 13u);
}

TEST(EditView, ASelectionAcrossLinesTakesWholeLines)
{
    Doc d("A = 1\nB = 2\nC = 3\n");
    rbe_mark(&d.view);
    rbe_goto(&d.view, 1, 0);
    rbe_pos from, to;
    bool    lines = false;
    ASSERT_TRUE(rbe_selection(&d.view, &from, &to, &lines));
    EXPECT_TRUE(lines);
    EXPECT_EQ(from.line, 0u);
    EXPECT_EQ(to.line, 0u);
    rbe_goto(&d.view, 1, 2);
    ASSERT_TRUE(rbe_selection(&d.view, &from, &to, &lines));
    EXPECT_EQ(to.line, 1u);
    size_t len  = 0;
    char  *text = rbe_copy(&d.view, &len);
    ASSERT_NE(text, nullptr);
    EXPECT_EQ(std::string(text, len), "A = 1\nB = 2\n");
    free(text);
    rbe_clear(&d.view);
    EXPECT_EQ(rbe_lines(&d.view), 2u);
    EXPECT_EQ(d.line(0), "C = 3");
}

TEST(EditView, ASelectionWithinALine)
{
    Doc d("PRINT alpha\n");
    rbe_goto(&d.view, 0, 6);
    rbe_mark(&d.view);
    rbe_goto(&d.view, 0, 9);
    size_t len  = 0;
    char  *text = rbe_copy(&d.view, &len);
    EXPECT_EQ(std::string(text, len), "alp");
    free(text);
    rbe_clear(&d.view);
    EXPECT_EQ(d.line(0), "PRINT ha");
    EXPECT_EQ(d.view.cursor.col, 6u);
}

TEST(EditView, PastingLinesPutsThemBefore)
{
    Doc d("A = 1\nB = 2\n");
    rbe_goto(&d.view, 1, 0);
    const char clip[] = "x=3\ny=4\n";
    rbe_result r      = rbe_paste(&d.view, clip, sizeof(clip) - 1);
    EXPECT_EQ(r.status, RBE_OK);
    EXPECT_EQ(d.line(1), "x = 3");
    EXPECT_EQ(d.line(2), "y = 4");
    EXPECT_EQ(d.line(3), "B = 2");
    EXPECT_EQ(d.view.cursor.line, 3u);
}

TEST(EditView, CtrlYDeletesTheLine)
{
    Doc    d("A = 1\nB = 2\n");
    size_t len  = 0;
    char  *text = rbe_delete_line(&d.view, &len);
    EXPECT_EQ(std::string(text, len), "A = 1\n");
    free(text);
    EXPECT_EQ(d.line(0), "B = 2");
}

TEST(EditView, FindAndWholeWords)
{
    Doc     d("PRINT total\nt = 1\nPRINT t\n");
    rbe_pos at{};
    ASSERT_TRUE(rbe_find(&d.view, "t", RBE_FIND_WHOLE, rbe_pos{0, 0}, &at));
    EXPECT_EQ(at.line, 1u);
    EXPECT_EQ(at.col, 0u);
    ASSERT_TRUE(rbe_find(&d.view, "T", 0, rbe_pos{0, 5}, &at));
    EXPECT_EQ(at.line, 0u);
    EXPECT_EQ(at.col, 6u);
    EXPECT_FALSE(rbe_find(&d.view, "TOTAL", RBE_FIND_CASE, rbe_pos{0, 0}, &at));
}

TEST(EditView, SavedAsQBasicSaves)
{
    Doc d;
    d.type("print 1");
    rbe_enter(&d.view);
    d.type("sub hi");
    rbe_result r = rbe_enter(&d.view);
    ASSERT_EQ(r.status, RBE_NEW_PROC);
    rbe_view sub;
    rbe_view_init(&sub, &d.doc, r.proc);
    rbe_goto(&sub, 1, 0);
    for(char c : std::string("print 2")) rbe_type(&sub, c, false);
    rbe_commit(&sub);
    EXPECT_EQ(d.save(), "PRINT 1\n\nSUB hi\nPRINT 2\nEND SUB\n\n");
}

TEST(EditView, TabIndentsTheLinesSelected)
{
    // QBasic 1.1: a = 1, b = 2, c = 3, Ctrl+Home, Shift+Down twice, Tab: the lines selected move 8 columns right.
    Doc       d("a = 1\nb = 2\nc = 3\n");
    rbe_view *v = &d.view;
    EXPECT_FALSE(rbe_indent(v, 8, false)) << "nothing selected: Tab is the cursor's";
    rbe_mark(v);
    rbe_goto(v, 2, 0);
    ASSERT_TRUE(rbe_indent(v, 8, false));
    EXPECT_EQ(d.line(0), "        a = 1");
    EXPECT_EQ(d.line(1), "        b = 2");
    EXPECT_EQ(d.line(2), "c = 3") << "the selection ends at its column 0";
    rbe_pos from, to;
    bool    lines;
    ASSERT_TRUE(rbe_selection(v, &from, &to, &lines)) << "the lines stay selected";
    EXPECT_TRUE(lines);
    EXPECT_EQ(from.line, 0u);
    EXPECT_EQ(to.line, 1u);

    // Shift+Tab takes away up to 8 leading blanks, and no more than a line has.
    ASSERT_TRUE(rbe_indent(v, 8, false));
    ASSERT_TRUE(rbe_indent(v, 8, true));
    EXPECT_EQ(d.line(0), "        a = 1");
    rbe_unmark(v);
    rbe_goto(v, 0, 0);
    rbe_mark(v);
    rbe_goto(v, 3, 0);
    ASSERT_TRUE(rbe_indent(v, 8, true));
    ASSERT_TRUE(rbe_indent(v, 8, true));
    EXPECT_EQ(d.line(0), "a = 1");
    EXPECT_EQ(d.line(1), "b = 2");
    EXPECT_EQ(d.line(2), "c = 3");

    // A selection within a line is not indented.
    rbe_unmark(v);
    rbe_goto(v, 0, 0);
    rbe_mark(v);
    rbe_goto(v, 0, 3);
    EXPECT_FALSE(rbe_indent(v, 8, false));
}