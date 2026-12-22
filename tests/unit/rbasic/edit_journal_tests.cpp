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
 * @file edit_journal_tests.cpp
 * @brief The editor's journal, which takes back an edit a stopped program cannot go on after (D340).
 */

#include <gtest/gtest.h>

#include <cstdlib>
#include <cstring>

#include "interp_helpers.h"

extern "C"
{
#include "edit/edit.h"
}

TEST(EditJournal, TakesAnEditBack)
{
    rbe_doc     doc  = {};
    rbe_journal j    = {};
    doc.prog         = rbf_program_new();
    const char *text = "x = 1\nPRINT x\n";
    rbf_program_load(doc.prog, text, strlen(text));
    doc.journal = &j;

    rbe_view v;
    rbe_view_init(&v, &doc, doc.prog->procs[0]);
    rbe_goto(&v, 1, 0);
    rbe_type_text(&v, "y = 2: ", 7);
    rbe_goto(&v, 0, 0);
    char  *cut = nullptr;
    size_t len = 0;
    cut        = rbe_delete_line(&v, &len);
    free(cut);
    rbe_result r = rbe_enter(&v);
    EXPECT_EQ(r.status, RBE_OK);
    EXPECT_GT(j.n, 0u);

    EXPECT_TRUE(rbe_journal_undo(&doc));
    EXPECT_EQ(j.n, 0u);
    ASSERT_EQ(doc.prog->procs[0]->nlines, 2u);
    EXPECT_EQ(listed_line(doc.prog, 0, 0), "x = 1");
    EXPECT_EQ(listed_line(doc.prog, 0, 1), "PRINT x");

    // A SUB typed in the module makes a procedure, which the journal takes away
    rbe_view_init(&v, &doc, doc.prog->procs[0]);
    rbe_goto(&v, 2, 0);
    rbe_type_text(&v, "SUB T", 5);
    r = rbe_commit(&v);
    EXPECT_EQ(r.status, RBE_NEW_PROC);
    EXPECT_EQ(doc.prog->nprocs, 2u);
    EXPECT_TRUE(rbe_journal_undo(&doc));
    EXPECT_EQ(doc.prog->nprocs, 1u);
    EXPECT_EQ(doc.prog->procs[0]->nlines, 2u);

    rbe_journal_free(&j);
    rbf_program_free(doc.prog);
}