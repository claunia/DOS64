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
 * @file assemble_tests.cpp
 * @brief Tests of the x86 assembler: what DEBUG's A command takes, back through the decoder.
 */

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <x86/x86.h>

namespace
{

std::string squeeze(const char *text)
{
    std::string out;

    for(const char *p = text; *p; p++)
        if(*p != ' ' || (out.size() && out.back() != ' ')) out += *p;

    return out;
}

std::vector<uint8_t> assemble(int mode, const char *text, uint64_t address = 0x1000)
{
    uint8_t     out[64];
    const char *error;
    size_t      n = x86_assemble(text, address, mode, out, sizeof(out), &error);

    return std::vector<uint8_t>(out, out + n);
}

std::string round_trip(int mode, const char *text)
{
    std::vector<uint8_t> bytes = assemble(mode, text);

    if(bytes.empty()) return "(not assembled)";

    x86_instruction in;

    x86_decode(bytes.data(), bytes.size(), 0x1000, mode, &in);
    return in.length == bytes.size() ? squeeze(in.text) : "(wrong length)";
}

}  // namespace

TEST(X86Assemble, RoundTrip)
{
    const struct
    {
        int         mode;
        const char *text;
    } cases[] = {
        {64, "ADD QWORD PTR [RBX+RSI*4+08],-01"},
        {64,         "MOV RAX,1122334455667788"},
        {64,           "LEA R12,[R13+R14*8-20]"},
        {64,                         "PUSH R15"},
        {64,             "CALL QWORD PTR [RAX]"},
        {64,             "JMP 0000000000001010"},
        {64,             "JMP 0000000000002000"},
        {64,       "MOVSXD RAX,DWORD PTR [RDX]"},
        {64,                        "REP MOVSB"},
        {64,              "LOCK XADD [RCX],EAX"},
        {64,                 "IMUL RAX,RBX,+10"},
        {64,                      "XCHG R8,RAX"},
        {64,                            "PAUSE"},
        {64,                            "INT 3"},
        {64,                      "MOV CR3,RAX"},
        {64,                    "FADD ST,ST(2)"},
        {64,                   "FADDP ST(1),ST"},
        {64,                        "FNSTSW AX"},
        {64,       "MOVSS XMM0,DWORD PTR [RBX]"},
        {64,                    "MOVQ RAX,XMM1"},
        {64,                 "MOVDQU XMM8,[R9]"},
        {64,                    "PSRLQ XMM1,04"},
        {64,                 "MOV FS:[RAX],EBX"},
        {64,                    "TZCNT ECX,EDX"},
        {64,                           "LFENCE"},
        {64,                           "SWAPGS"},
        {64,       "MOV ECX,[0000000000001100]"},
        {64,                       "MOV SPL,AL"},
        {64,                    "MOV EAX,[R12]"},
        {64,                    "PUSH 89ABCDEF"},
        {64,           "JRCXZ 0000000000001010"},
        {32,                           "PUSHAD"},
        {32,                              "CBW"},
        {32,               "MOV EAX,[12345678]"},
        {32,               "CALL 0008:12345678"},
        {32,                          "INC EAX"},
        {32,                   "JECXZ 00001010"},
        {16,                "MOV AX,[BX+SI+12]"},
        {16,         "MOV WORD PTR [1234],5678"},
        {16,                   "MOV AL,ES:[BX]"},
        {16,                     "JMP FAR [BX]"},
        {16,                         "JMP 1100"},
        {16,              "MOV EAX,[EBX+ECX*2]"},
        {16,                            "LODSW"},
    };

    for(const auto &c : cases) EXPECT_EQ(round_trip(c.mode, c.text), c.text);
}

TEST(X86Assemble, EquivalentForms)
{
    // Synonyms, hints, spacing and case give the same instruction.
    EXPECT_EQ(round_trip(64, "je 1010"), "JZ 0000000000001010");
    EXPECT_EQ(round_trip(64, "jmp short 1010"), "JMP 0000000000001010");
    EXPECT_EQ(round_trip(64, "mov rax, [ rbx + 8 ]"), "MOV RAX,[RBX+08]");
    EXPECT_EQ(round_trip(64, "MOV EAX,[RBP]"), "MOV EAX,[RBP+00]");
    EXPECT_EQ(round_trip(64, "SAL EAX,1"), "SHL EAX,1");
    EXPECT_EQ(round_trip(64, "INT3"), "INT 3");
    EXPECT_EQ(round_trip(16, "MOV AX,[DI+BX]"), "MOV AX,[BX+DI]");
}

TEST(X86Assemble, ShortestForm)
{
    // A sign-extended byte, a short jump, the accumulator's form.
    EXPECT_EQ(assemble(64, "ADD EAX,1"), (std::vector<uint8_t>{0x83, 0xC0, 0x01}));
    EXPECT_EQ(assemble(64, "ADD EAX,1000"), (std::vector<uint8_t>{0x05, 0x00, 0x10, 0x00, 0x00}));
    EXPECT_EQ(assemble(64, "JMP 1002", 0x1000), (std::vector<uint8_t>{0xEB, 0x00}));
    EXPECT_EQ(assemble(16, "MOV AL,[1234]"), (std::vector<uint8_t>{0xA0, 0x34, 0x12}));
}

TEST(X86Assemble, DataAndErrors)
{
    EXPECT_EQ(assemble(64, "DB 1,2,'Hi'"), (std::vector<uint8_t>{1, 2, 'H', 'i'}));
    EXPECT_EQ(assemble(64, "DW 1234,FFFF"), (std::vector<uint8_t>{0x34, 0x12, 0xFF, 0xFF}));
    EXPECT_EQ(assemble(64, "DD 12345678"), (std::vector<uint8_t>{0x78, 0x56, 0x34, 0x12}));
    EXPECT_EQ(assemble(64, "DQ 1").size(), 8u);

    uint8_t     out[16];
    const char *error = nullptr;

    EXPECT_EQ(x86_assemble("MOV AH,SPL", 0, 64, out, sizeof(out), &error), 0u);
    EXPECT_NE(error, nullptr);
    EXPECT_EQ(x86_assemble("PUSH RAX", 0, 32, out, sizeof(out), &error), 0u);
    EXPECT_EQ(x86_assemble("FROB EAX", 0, 32, out, sizeof(out), &error), 0u);
    EXPECT_EQ(x86_assemble("MOV EAX,[EBX+", 0, 32, out, sizeof(out), &error), 0u);
    EXPECT_EQ(x86_assemble("DB 100", 0, 32, out, sizeof(out), &error), 0u);
}