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
 * @file interp_hw_tests.cpp
 * @brief The model of the PC in the interpreter and in compiled programs: the blocks VARPTR maps go with their
 *        storage, and what QBasic gives that no screen shows.
 */

#include "comp_helpers.h"
#include "interp_helpers.h"

#include <gtest/gtest.h>

/** A procedure's arrays, mapped by VARSEG at each call, leave the model at its return: no Out of memory. */
TEST(MachineHw, FramesReleaseTheirBlocks)
{
    EXPECT_EQ(run_program("DECLARE SUB s ()\n"
                          "FOR i = 1 TO 2000: s: NEXT\n"
                          "PRINT \"DONE\"\n"
                          "SUB s\n"
                          "DIM a%(2000)\n"
                          "x = VARSEG(a%(0)) + VARPTR(b&)\n"
                          "END SUB\n"),
              "DONE\n");
}

/** The same in a compiled program: its runtime's frames give their blocks back as the interpreter's do. */
TEST(MachineHw, CompiledFramesReleaseTheirBlocks)
{
    EXPECT_EQ(run_compiled("DECLARE SUB s ()\n"
                           "FOR i = 1 TO 2000: s: NEXT\n"
                           "' $DYNAMIC\n"
                           "DIM a%(10000)\n"
                           "v = VARSEG(a%(0))\n"
                           "FOR i = 1 TO 200: ERASE a%: DIM a%(10000): IF VARSEG(a%(0)) <> v THEN PRINT \"MOVED\"\n"
                           "NEXT\n"
                           "PRINT \"DONE\"\n"
                           "SUB s\n"
                           "DIM a%(2000)\n"
                           "x = VARSEG(a%(0)) + VARPTR(b&)\n"
                           "END SUB\n",
                           rbx_options{}),
              "DONE\n");
}

/** REDIM and ERASE free an array's block: the next one may take its place. */
TEST(MachineHw, RedimAndEraseReleaseTheirBlocks)
{
    EXPECT_EQ(run_program("' $DYNAMIC\n"
                          "DIM a%(10000)\n"
                          "s = VARSEG(a%(0))\n"
                          "FOR i = 1 TO 200\n"
                          "REDIM a%(10000): IF VARSEG(a%(0)) <> s THEN PRINT \"MOVED\"\n"
                          "ERASE a%: DIM a%(10000): IF VARSEG(a%(0)) <> s THEN PRINT \"MOVED\"\n"
                          "NEXT\n"
                          "PRINT \"SAME\"\n"),
              "SAME\n");
}

/** CALL ABSOLUTE without the code: an interrupt nothing serves stops with Advanced feature unavailable. */
TEST(MachineHw, CallAbsoluteRefusesWhatItCannotRun)
{
    EXPECT_EQ(run_program("c$ = CHR$(205) + CHR$(99) + CHR$(203)\n"
                          "DEF SEG = VARSEG(c$): CALL ABSOLUTE(SADD(c$))\n"),
              "ERROR: Advanced feature unavailable\nAT: DEF SEG = VARSEG(c$): CALL ABSOLUTE(SADD(c$))\n");
}

/** A program's own SUB named ABSOLUTE is called, not QBasic's. */
TEST(MachineHw, OwnAbsoluteIsCalled)
{
    EXPECT_EQ(run_program("DECLARE SUB absolute (x%)\n"
                          "CALL absolute(3)\n"
                          "SUB absolute (x%)\n"
                          "PRINT \"MINE\"; x%\n"
                          "END SUB\n"),
              "MINE 3\n");
}