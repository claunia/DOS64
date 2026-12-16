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
 * @file decode_tests.cpp
 * @brief Tests of the x86 decoder: DEBUG's text, lengths, flow and memory operands, in 16, 32 and 64-bit code.
 */

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <x86/x86.h>

namespace
{

struct Case
{
    int                  mode;
    std::vector<uint8_t> bytes;
    const char          *text;
};

x86_instruction decode(int mode, const std::vector<uint8_t> &bytes, uint64_t address = 0x1000)
{
    x86_instruction in;

    x86_decode(bytes.data(), bytes.size(), address, mode, &in);
    return in;
}

/** The text with runs of blanks made one, to compare without the mnemonic's padding. */
std::string squeeze(const char *text)
{
    std::string out;

    for(const char *p = text; *p; p++)
        if(*p != ' ' || (out.size() && out.back() != ' ')) out += *p;

    return out;
}

}  // namespace

TEST(X86Decode, Text)
{
    const Case cases[] = {
        {64,                                                 {0x04, 0x05},                        "ADD AL,05"},
        {64,                         {0x48, 0x05, 0x78, 0x56, 0x34, 0x12},                 "ADD RAX,12345678"},
        {64,                         {0x48, 0x83, 0x44, 0xB3, 0x08, 0xFF}, "ADD QWORD PTR [RBX+RSI*4+08],-01"},
        {64, {0x48, 0xB8, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11},         "MOV RAX,1122334455667788"},
        {64,                                           {0xC6, 0x00, 0x12},            "MOV BYTE PTR [RAX],12"},
        {64,                               {0x4F, 0x8D, 0x64, 0xF5, 0xE0},           "LEA R12,[R13+R14*8-20]"},
        {64,                                                 {0x41, 0x57},                         "PUSH R15"},
        {64,                                                 {0xFF, 0x10},             "CALL QWORD PTR [RAX]"},
        {64,                                           {0x0F, 0xB6, 0x07},         "MOVZX EAX,BYTE PTR [RDI]"},
        {64,                                           {0x48, 0x63, 0x02},       "MOVSXD RAX,DWORD PTR [RDX]"},
        {64,                                                 {0xF3, 0xA4},                        "REP MOVSB"},
        {64,                                                 {0xF2, 0xAE},                      "REPNZ SCASB"},
        {64,                                     {0xF0, 0x0F, 0xC1, 0x01},              "LOCK XADD [RCX],EAX"},
        {64,                                     {0x48, 0x6B, 0xC3, 0x10},                 "IMUL RAX,RBX,+10"},
        {64,                                                 {0xD3, 0x38},           "SAR DWORD PTR [RAX],CL"},
        {64,                                                 {0x49, 0x90},                      "XCHG R8,RAX"},
        {64,                                                 {0xF3, 0x90},                            "PAUSE"},
        {64,                                                       {0xCC},                            "INT 3"},
        {64,                                           {0x0F, 0x22, 0xD8},                      "MOV CR3,RAX"},
        {64,                                                 {0xDC, 0xC2},                    "FADD ST(2),ST"},
        {64,                                                 {0xD8, 0xC2},                    "FADD ST,ST(2)"},
        {64,                                                 {0xDF, 0xE0},                        "FNSTSW AX"},
        {64,                                                 {0xDD, 0x00},              "FLD QWORD PTR [RAX]"},
        {64,                                           {0x0F, 0x28, 0x08},                "MOVAPS XMM1,[RAX]"},
        {64,                                     {0xF3, 0x0F, 0x10, 0x03},       "MOVSS XMM0,DWORD PTR [RBX]"},
        {64,                               {0x66, 0x48, 0x0F, 0x7E, 0xC8},                    "MOVQ RAX,XMM1"},
        {64,                                     {0x66, 0x0F, 0x6E, 0xC0},                    "MOVD XMM0,EAX"},
        {64,                                           {0x64, 0x89, 0x18},                 "MOV FS:[RAX],EBX"},
        {64,                                     {0xF3, 0x0F, 0xBC, 0xCA},                    "TZCNT ECX,EDX"},
        {64,                                           {0x0F, 0xBC, 0xCA},                      "BSF ECX,EDX"},
        {64,                                           {0x0F, 0x01, 0xF8},                           "SWAPGS"},
        {64,                                                 {0x48, 0x99},                              "CQO"},
        {64,                                                 {0x48, 0xCF},                            "IRETQ"},
        {64,                                                 {0x0F, 0x05},                          "SYSCALL"},
        {32,                                                       {0x60},                           "PUSHAD"},
        {32,                                                 {0x66, 0x98},                              "CBW"},
        {32,                                                       {0x98},                             "CWDE"},
        {32,                                           {0x8B, 0x04, 0x24},                    "MOV EAX,[ESP]"},
        {32,                               {0xA1, 0x78, 0x56, 0x34, 0x12},               "MOV EAX,[12345678]"},
        {32,                   {0x9A, 0x78, 0x56, 0x34, 0x12, 0x08, 0x00},               "CALL 0008:12345678"},
        {16,                                           {0x8B, 0x40, 0x12},                "MOV AX,[BX+SI+12]"},
        {16,                         {0xC7, 0x06, 0x34, 0x12, 0x78, 0x56},         "MOV WORD PTR [1234],5678"},
        {16,                                                 {0xCD, 0x21},                           "INT 21"},
        {16,                                           {0x26, 0x8A, 0x07},                   "MOV AL,ES:[BX]"},
        {16,                                                 {0xFF, 0x2F},                     "JMP FAR [BX]"},
        {16,                                                 {0x63, 0xC8},                       "ARPL AX,CX"},
    };

    for(const Case &c : cases)
    {
        x86_instruction in = decode(c.mode, c.bytes);

        EXPECT_TRUE(in.valid) << c.text;
        EXPECT_EQ(in.length, c.bytes.size()) << c.text;
        EXPECT_EQ(squeeze(in.text), c.text);
    }
}

TEST(X86Decode, InvalidAndCutShort)
{
    // Not in 64-bit code, a register LEA, an F3 on an MMX opcode, and an instruction cut short: one byte, a DB.
    const Case cases[] = {
        {64,                   {0x06}, "DB 06"},
        {64,             {0x8D, 0xC0}, "DB 8D"},
        {64, {0xF3, 0x0F, 0xFC, 0xC1}, "DB F3"},
        {64, {0x48, 0xB8, 0x01, 0x02}, "DB 48"},
    };

    for(const Case &c : cases)
    {
        x86_instruction in = decode(c.mode, c.bytes);

        EXPECT_FALSE(in.valid) << c.text;
        EXPECT_EQ(in.length, 1);
        EXPECT_EQ(squeeze(in.text), c.text);
    }
}

TEST(X86Decode, FlowAndTargets)
{
    x86_instruction jump = decode(64, {0xEB, 0x10}, 0x2000);

    EXPECT_EQ(jump.flow, X86_FLOW_JUMP);
    EXPECT_TRUE(jump.has_target);
    EXPECT_EQ(jump.target, 0x2012u);
    EXPECT_EQ(squeeze(jump.text), "JMP 0000000000002012");

    x86_instruction call = decode(64, {0xE8, 0xFB, 0xFF, 0xFF, 0xFF}, 0x2000);

    EXPECT_EQ(call.flow, X86_FLOW_CALL);
    EXPECT_EQ(call.target, 0x2000u);

    x86_instruction branch = decode(16, {0x75, 0xFE}, 0x100);

    EXPECT_EQ(branch.flow, X86_FLOW_BRANCH);
    EXPECT_EQ(squeeze(branch.text), "JNZ 0100");
    EXPECT_EQ(decode(64, {0xC3}).flow, X86_FLOW_RETURN);
    EXPECT_EQ(decode(64, {0xCD, 0x21}).flow, X86_FLOW_INTERRUPT);
    EXPECT_EQ(decode(64, {0xF3, 0xAA}).flow, X86_FLOW_REPEAT);
    EXPECT_EQ(decode(64, {0xE2, 0xFE}).flow, X86_FLOW_BRANCH);
}

TEST(X86Decode, MemoryOperands)
{
    // RIP-relative: from the end of the instruction, immediates included.
    x86_instruction rip = decode(64, {0xC7, 0x05, 0x10, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00}, 0x1000);

    EXPECT_TRUE(rip.memory.present);
    EXPECT_TRUE(rip.memory.rip);
    EXPECT_EQ(rip.memory.address, 0x101Au);
    EXPECT_EQ(rip.memory.size, 4);
    EXPECT_EQ(squeeze(rip.text), "MOV DWORD PTR [000000000000101A],00000001");

    x86_instruction sib = decode(64, {0x48, 0x8B, 0x44, 0x9E, 0xF8});

    EXPECT_EQ(sib.memory.base, 6);
    EXPECT_EQ(sib.memory.index, 3);
    EXPECT_EQ(sib.memory.scale, 4);
    EXPECT_EQ(sib.memory.displacement, -8);
    EXPECT_EQ(sib.memory.size, 8);

    x86_instruction bx_si = decode(16, {0x8B, 0x00});

    EXPECT_EQ(bx_si.memory.base, 3);
    EXPECT_EQ(bx_si.memory.index, 6);
}