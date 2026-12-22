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
 * @file edit_chain_tests.cpp
 * @brief CHAIN and RUN file$ as the IDE runs them (D339, D340): a load the user cancels stops the program before its
 *        CHAIN, which then goes on as at a breakpoint.
 */

#include <gtest/gtest.h>

#include "interp_helpers.h"

namespace
{
int cancels = 1;

/** The IDE's load, whose "Save it now?" is cancelled the first time. */
int load(void *ctx, const char *name, const rbir_program **out)
{
    if(cancels > 0)
    {
        cancels--;
        return RBI_LOAD_CANCELLED;
    }
    return TestHost::load(ctx, name, out);
}
}  // namespace

TEST(EditChain, ACancelledLoadStopsBeforeTheChain)
{
    TestHost h;
    h.files->write_file("NEXT.BAS", "PRINT \"next\"\n");
    const char  *text = "PRINT \"first\"\nCHAIN \"NEXT\"\nPRINT \"never\"\n";
    rbf_program *p    = rbf_program_new();
    rbf_program_load(p, text, strlen(text));
    rbir_program *ir = nullptr;
    rbc_error     err;
    ASSERT_TRUE(rbc_check(p, &ir, &err)) << err.text;
    rbi_host host  = h.host();
    host.load      = load;
    cancels        = 1;
    rbi_machine *m = rbi_new(ir, &host, 0);
    ASSERT_EQ(rbi_run(m, 0), RBI_BREAK) << "Cancel leaves the program stopped";
    EXPECT_EQ(ir->stmts[rbi_stmt(m)].line, 1u) << "at its CHAIN";
    EXPECT_EQ(rbi_program(m), ir);
    ASSERT_EQ(rbi_run(m, 0), RBI_END) << "Continue loads it again";
    EXPECT_NE(rbi_program(m), ir);
    EXPECT_EQ(trim_output(screen_text(m)), "first\nnext");
    rbi_free(m);
    rbir_program_free(ir);
    rbf_program_free(p);
}