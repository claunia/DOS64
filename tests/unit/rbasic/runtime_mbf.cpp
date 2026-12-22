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
 * @file runtime_mbf.cpp
 * @brief /MBF: MKS$, MKD$, CVS and CVD in Microsoft Binary Format in the interpreter and in compiled programs, whose
 *        header carries the switch, as QBasic 1.1 /MBF gives them.
 */

#include "comp_helpers.h"
#include "runtime/string.h"

#include <gtest/gtest.h>

namespace
{
// Measured on QBasic 1.1 /MBF: MKS$(1) is 00 00 00 81, MKD$(-1) ends 80 81, CVS takes them back; Overflow (6) for
// what Microsoft Binary Format cannot hold. PUT of a SINGLE still writes IEEE 754.
const char *program  = "s$ = MKS$(1): FOR i = 1 TO 4: PRINT ASC(MID$(s$, i, 1));: NEXT: PRINT\n"
                       "d$ = MKD$(-1): PRINT ASC(MID$(d$, 7, 1)); ASC(MID$(d$, 8, 1))\n"
                       "PRINT CVS(s$); CVD(d$); CVS(MKSMBF$(2.5)); CVI(MKI$(-2))\n"
                       "ON ERROR GOTO bad\n"
                       "x$ = MKS$(3E+38)\n"
                       "END\n"
                       "bad: PRINT \"Error\"; ERR: RESUME NEXT\n";
const char *expected = " 0  0  0  129\n 128  129\n 1 -1  2.5 -2\nError 6\n";
// Without it, CVS reads MKSMBF$'s bytes as IEEE 754's
const char *ieee     = " 0  0  128  63\n 240  191\n 1 -1 -1.175494E-37 -2\n";

struct Mbf : ::testing::Test
{
    void TearDown() override { rbrt_set_mbf(false); }
};
}  // namespace

TEST_F(Mbf, Interpreter)
{
    EXPECT_EQ(run_program(program), ieee);
    rbrt_set_mbf(true);
    EXPECT_EQ(run_program(program), expected);
}

TEST_F(Mbf, CompiledProgramCarriesTheSwitch)
{
    rbf_program *p   = rbf_program_new();
    std::string  src = program;
    rbf_program_load(p, src.data(), src.size());
    rbir_program *ir = nullptr;
    rbc_error     err;
    ASSERT_TRUE(rbc_check(p, &ir, &err));
    rbx_options o{};
    EXPECT_FALSE(reinterpret_cast<const rbx_header *>(compile_program(ir, p, o).data())->flags & RBX_HF_MBF);
    o.mbf                        = true;
    std::vector<uint8_t> section = compile_program(ir, p, o);
    ASSERT_FALSE(section.empty());
    const rbx_header *header = reinterpret_cast<const rbx_header *>(section.data());
    EXPECT_TRUE(header->flags & RBX_HF_MBF);
    // RBRT.OVL tells the runtime what the header says
    rbrt_set_mbf(header->flags & RBX_HF_MBF);
    TestHost h;
    EXPECT_EQ(run_section(section, p, h, false), expected);
    rbir_program_free(ir);
    rbf_program_free(p);
}