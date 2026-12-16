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

TEST(X86Decode, Sse4AndAvx)
{
    const Case cases[] = {
        {64,       {0x66, 0x0F, 0x38, 0x30, 0x08},       "PMOVZXBW XMM1,QWORD PTR [RAX]"},
        {64,       {0x66, 0x0F, 0x38, 0x10, 0xCA},             "PBLENDVB XMM1,XMM2,XMM0"},
        {64, {0x66, 0x0F, 0x3A, 0x14, 0xC8, 0x03},                  "PEXTRB EAX,XMM1,03"},
        {64, {0x66, 0x0F, 0x3A, 0x14, 0x08, 0x03},       "PEXTRB BYTE PTR [RAX],XMM1,03"},
        {64,       {0x66, 0x0F, 0x38, 0xDC, 0xCA},                    "AESENC XMM1,XMM2"},
        {64,             {0xC5, 0xF4, 0x58, 0xC2},               "VADDPS YMM0,YMM1,YMM2"},
        {64,       {0xC5, 0xDA, 0x58, 0x5B, 0x08}, "VADDSS XMM3,XMM4,DWORD PTR [RBX+08]"},
        {64,             {0xC5, 0xFC, 0x28, 0x29},                  "VMOVAPS YMM5,[RCX]"},
        {64,             {0xC5, 0xF2, 0x10, 0xC2},               "VMOVSS XMM0,XMM1,XMM2"},
        {64,             {0xC5, 0xFA, 0x10, 0x00},         "VMOVSS XMM0,DWORD PTR [RAX]"},
        {64,       {0xC4, 0x41, 0x34, 0x57, 0xC2},              "VXORPS YMM8,YMM9,YMM10"},
        {64,       {0xC5, 0xF5, 0x73, 0xD2, 0x04},                 "VPSRLQ YMM1,YMM2,04"},
        {64,             {0xC5, 0xFC, 0x51, 0xCA},                   "VSQRTPS YMM1,YMM2"},
        {64, {0xC4, 0xE3, 0x6D, 0x4A, 0xCB, 0x40},       "VBLENDVPS YMM1,YMM2,YMM3,YMM4"},
        {64,       {0xC4, 0xE2, 0x6D, 0xB8, 0xCB},          "VFMADD231PS YMM1,YMM2,YMM3"},
        {64,       {0xC4, 0xE2, 0xE9, 0xA9, 0x08},         "VFMADD213SD XMM1,XMM2,[RAX]"},
        {64,                   {0xC5, 0xF8, 0x77},                          "VZEROUPPER"},
        {64,                   {0xC5, 0xFC, 0x77},                            "VZEROALL"},
        {64, {0xC4, 0xE3, 0xFD, 0x00, 0xCA, 0x1B},                 "VPERMQ YMM1,YMM2,1B"},
        {64, {0xC4, 0xE3, 0x6D, 0x18, 0xCB, 0x01},       "VINSERTF128 YMM1,YMM2,XMM3,01"},
        {64,       {0xC4, 0xE2, 0x60, 0xF2, 0xC1},                    "ANDN EAX,EBX,ECX"},
        {64,       {0xC4, 0xE2, 0xF0, 0xF3, 0x0F},                      "BLSR RCX,[RDI]"},
        {64, {0xC4, 0xE3, 0x7B, 0xF0, 0xC3, 0x03},                     "RORX EAX,EBX,03"},
        {32,             {0xC5, 0xF4, 0x58, 0xC2},               "VADDPS YMM0,YMM1,YMM2"},
        {32,                         {0xC5, 0x00},             "LDS EAX,FWORD PTR [EAX]"},
    };

    for(const Case &c : cases)
    {
        x86_instruction in = decode(c.mode, c.bytes);

        EXPECT_TRUE(in.valid) << c.text;
        EXPECT_EQ(in.length, c.bytes.size()) << c.text;
        EXPECT_EQ(squeeze(in.text), c.text);
    }

    // Two operands with VEX.vvvv set, VPERMQ without VEX.W and VPBROADCASTD with it are no instructions.
    EXPECT_FALSE(decode(64, {0xC5, 0xF0, 0x28, 0xC0}).valid);
    EXPECT_FALSE(decode(64, {0xC4, 0xE3, 0x7D, 0x00, 0xCA, 0x1B}).valid);
    EXPECT_FALSE(decode(64, {0xC4, 0xE2, 0xFD, 0x58, 0xE3}).valid);
    EXPECT_TRUE(decode(64, {0xC4, 0xE2, 0x7D, 0x58, 0xE3}).valid);

    // VEX.L set on 128-bit-only instructions, and clear on 256-bit-only ones, makes no instruction.
    EXPECT_FALSE(decode(64, {0xC5, 0xFD, 0xC5, 0xC2, 0x03}).valid);
    EXPECT_FALSE(decode(64, {0xC4, 0xE2, 0x64, 0xF2, 0xC1}).valid);
    EXPECT_FALSE(decode(64, {0xC4, 0xE3, 0xF9, 0x00, 0xCA, 0x1B}).valid);
    EXPECT_TRUE(decode(64, {0xC5, 0xF9, 0xC5, 0xC2, 0x03}).valid);
}

TEST(X86Decode, Gathers)
{
    // The bytes and text of llvm-mc and llvm-objdump.
    const Case cases[] = {
        {64,       {0xC4, 0xE2, 0x6D, 0x90, 0x04, 0x88},   "VPGATHERDD YMM0,DWORD PTR [RAX+YMM1*4],YMM2"},
        {64,       {0xC4, 0xE2, 0xED, 0x90, 0x04, 0xC8},   "VPGATHERDQ YMM0,QWORD PTR [RAX+XMM1*8],YMM2"},
        {64,       {0xC4, 0xE2, 0x6D, 0x91, 0x04, 0x88},   "VPGATHERQD XMM0,DWORD PTR [RAX+YMM1*4],XMM2"},
        {64,       {0xC4, 0xE2, 0xE9, 0x91, 0x04, 0xC8},   "VPGATHERQQ XMM0,QWORD PTR [RAX+XMM1*8],XMM2"},
        {64, {0xC4, 0x82, 0x59, 0x92, 0x5C, 0x88, 0x10}, "VGATHERDPS XMM3,DWORD PTR [R8+XMM9*4+10],XMM4"},
        {64,       {0xC4, 0xA2, 0x5D, 0x93, 0x1C, 0xA3},  "VGATHERQPS XMM3,DWORD PTR [RBX+YMM12*4],XMM4"},
        {64,       {0xC4, 0x62, 0x0D, 0x92, 0x2C, 0x24},   "VGATHERDPS YMM13,DWORD PTR [RSP+YMM4],YMM14"},
        {32,       {0xC4, 0xE2, 0xED, 0x91, 0x04, 0xC8},   "VPGATHERQQ YMM0,QWORD PTR [EAX+YMM1*8],YMM2"},
    };

    for(const Case &c : cases)
    {
        x86_instruction in = decode(c.mode, c.bytes);

        EXPECT_TRUE(in.valid) << c.text;
        EXPECT_EQ(in.length, c.bytes.size()) << c.text;
        EXPECT_EQ(squeeze(in.text), c.text);
    }

    // Without a base: a 32-bit displacement.
    x86_instruction in = decode(64, {0xC4, 0x62, 0x0D, 0x92, 0x2C, 0x65, 0x00, 0x10, 0x00, 0x00});

    EXPECT_EQ(in.length, 10);
    EXPECT_EQ(squeeze(in.text), "VGATHERDPS YMM13,DWORD PTR [YMM4*2+00001000],YMM14");

    // VSIB needs a SIB byte and memory.
    EXPECT_FALSE(decode(64, {0xC4, 0xE2, 0x6D, 0x90, 0x00}).valid);
    EXPECT_FALSE(decode(64, {0xC4, 0xE2, 0x6D, 0x90, 0xC1}).valid);
}

TEST(X86Decode, NewestVex)
{
    // The bytes of llvm-mc; LLVM writes CMPNLEXADD as CMPGXADD.
    const Case cases[] = {
        {64,       {0x66, 0x0F, 0x38, 0xCF, 0xCA},               "GF2P8MULB XMM1,XMM2"},
        {64, {0xC4, 0xE3, 0xED, 0xCE, 0x08, 0x05}, "VGF2P8AFFINEQB YMM1,YMM2,[RAX],05"},
        {64,       {0xC4, 0xE2, 0x6D, 0x50, 0xCB},           "VPDPBUSD YMM1,YMM2,YMM3"},
        {64,       {0xC4, 0xE2, 0x6F, 0x50, 0xCB},           "VPDPBSSD YMM1,YMM2,YMM3"},
        {64,       {0xC4, 0xE2, 0xED, 0xB4, 0xCB},        "VPMADD52LUQ YMM1,YMM2,YMM3"},
        {64,       {0xC4, 0xE2, 0x7E, 0x72, 0xCA},           "VCVTNEPS2BF16 XMM1,YMM2"},
        {64,       {0xC4, 0xE2, 0x6F, 0xCB, 0xCB},       "VSHA512RNDS2 YMM1,YMM2,XMM3"},
        {64,       {0xC4, 0xE2, 0x6E, 0xDA, 0xCB},           "VSM4KEY4 YMM1,YMM2,YMM3"},
        {64,       {0xC4, 0xE2, 0x69, 0xE6, 0x08},           "CMPBEXADD [RAX],ECX,EDX"},
        {64, {0xC4, 0x42, 0xA1, 0xEF, 0x51, 0x08},        "CMPNLEXADD [R9+08],R10,R11"},
    };

    for(const Case &c : cases)
    {
        x86_instruction in = decode(c.mode, c.bytes);

        EXPECT_TRUE(in.valid) << c.text;
        EXPECT_EQ(in.length, c.bytes.size()) << c.text;
        EXPECT_EQ(squeeze(in.text), c.text);
    }

    // CMPccXADD is 64-bit only, and takes memory only.
    EXPECT_FALSE(decode(32, {0xC4, 0xE2, 0x69, 0xE6, 0x08}).valid);
    EXPECT_FALSE(decode(64, {0xC4, 0xE2, 0x69, 0xE6, 0xC8}).valid);
}

TEST(X86Decode, Fma4AndXop)
{
    // The bytes of llvm-mc; VEX.W swaps the last two operands of FMA4 and of some XOP instructions.
    const Case cases[] = {
        {64,                   {0xC4, 0xE3, 0xE9, 0x68, 0xCC, 0x30},             "VFMADDPS XMM1,XMM2,XMM3,XMM4"},
        {64,                   {0xC4, 0xE3, 0x69, 0x68, 0xCB, 0x40},             "VFMADDPS XMM1,XMM2,XMM3,XMM4"},
        {64,             {0xC4, 0xE3, 0x6D, 0x68, 0x48, 0x08, 0x40},         "VFMADDPS YMM1,YMM2,[RAX+08],YMM4"},
        {64,                   {0xC4, 0xE3, 0xE9, 0x7F, 0x08, 0x40}, "VFNMSUBSD XMM1,XMM2,XMM4,QWORD PTR [RAX]"},
        {64,                   {0x8F, 0xE8, 0x6C, 0xA2, 0xCB, 0x40},               "VPCMOV YMM1,YMM2,YMM3,YMM4"},
        {64,                   {0x8F, 0xE8, 0xE8, 0xA2, 0x08, 0x30},              "VPCMOV XMM1,XMM2,XMM3,[RAX]"},
        {64,                   {0x8F, 0xE8, 0x78, 0xC0, 0xCA, 0x05},                      "VPROTB XMM1,XMM2,05"},
        {64,                         {0x8F, 0xE9, 0x60, 0x92, 0x08},                   "VPROTD XMM1,[RAX],XMM3"},
        {64,                         {0x8F, 0xE9, 0xE8, 0x93, 0x08},                   "VPROTQ XMM1,XMM2,[RAX]"},
        {64,                         {0x8F, 0xC9, 0xB0, 0x01, 0xFA},                            "T1MSKC R9,R10"},
        {64,                         {0x8F, 0xE9, 0xF8, 0x12, 0xC0},                               "LLWPCB RAX"},
        {64, {0x8F, 0xEA, 0x78, 0x10, 0xC1, 0x78, 0x56, 0x34, 0x12},                   "BEXTR EAX,ECX,12345678"},
    };

    for(const Case &c : cases)
    {
        x86_instruction in = decode(c.mode, c.bytes);

        EXPECT_TRUE(in.valid) << c.text;
        EXPECT_EQ(in.length, c.bytes.size()) << c.text;
        EXPECT_EQ(squeeze(in.text), c.text);
    }

    // 8F with ModRM.reg 0 is still POP.
    EXPECT_EQ(squeeze(decode(64, {0x8F, 0x00}).text), "POP QWORD PTR [RAX]");
}

TEST(X86Decode, Amx)
{
    // The bytes and text of llvm-mc and llvm-objdump.
    const Case cases[] = {
        {64,       {0xC4, 0xE2, 0x78, 0x49, 0x00},             "LDTILECFG [RAX]"},
        {64,       {0xC4, 0xE2, 0x78, 0x49, 0xC0},                 "TILERELEASE"},
        {64,       {0xC4, 0xE2, 0x7B, 0x49, 0xD8},               "TILEZERO TMM3"},
        {64, {0xC4, 0xE2, 0x7B, 0x4B, 0x0C, 0x88},  "TILELOADD TMM1,[RAX+RCX*4]"},
        {64, {0xC4, 0xE2, 0x7A, 0x4B, 0x3C, 0x88}, "TILESTORED [RAX+RCX*4],TMM7"},
        {64,       {0xC4, 0xE2, 0x63, 0x5E, 0xCA},      "TDPBSSD TMM1,TMM2,TMM3"},
        {64,       {0xC4, 0xE2, 0x69, 0x6C, 0xC1}, "TCMMIMFP16PS TMM0,TMM1,TMM2"},
    };

    for(const Case &c : cases)
    {
        x86_instruction in = decode(c.mode, c.bytes);

        EXPECT_TRUE(in.valid) << c.text;
        EXPECT_EQ(in.length, c.bytes.size()) << c.text;
        EXPECT_EQ(squeeze(in.text), c.text);
    }

    // AMX is 64-bit only, TILEZERO takes ModRM.rm 0, and tile loads need a SIB byte.
    EXPECT_FALSE(decode(32, {0xC4, 0xE2, 0x7B, 0x49, 0xD8}).valid);
    EXPECT_FALSE(decode(64, {0xC4, 0xE2, 0x7B, 0x49, 0xD9}).valid);
    EXPECT_FALSE(decode(64, {0xC4, 0xE2, 0x7B, 0x4B, 0x08}).valid);
}

TEST(X86Decode, Opmask)
{
    // The bytes of llvm-mc: W and the 66 prefix choose the mask's size.
    const Case cases[] = {
        {64,             {0xC5, 0xEC, 0x41, 0xCB},           "KANDW K1,K2,K3"},
        {64,       {0xC4, 0xE1, 0xED, 0x41, 0xCB},           "KANDD K1,K2,K3"},
        {64,             {0xC5, 0xF9, 0x90, 0x08},  "KMOVB K1,BYTE PTR [RAX]"},
        {64,       {0xC4, 0xE1, 0xF8, 0x91, 0x08}, "KMOVQ QWORD PTR [RAX],K1"},
        {64,       {0xC4, 0xE1, 0xFB, 0x92, 0xC8},             "KMOVQ K1,RAX"},
        {64, {0xC4, 0xE3, 0xF9, 0x30, 0xCA, 0x03},        "KSHIFTRW K1,K2,03"},
    };

    for(const Case &c : cases)
    {
        x86_instruction in = decode(c.mode, c.bytes);

        EXPECT_TRUE(in.valid) << c.text;
        EXPECT_EQ(in.length, c.bytes.size()) << c.text;
        EXPECT_EQ(squeeze(in.text), c.text);
    }

    // KANDW needs VEX.L set, KNOTW clear.
    EXPECT_FALSE(decode(64, {0xC5, 0xE8, 0x41, 0xCB}).valid);
    EXPECT_FALSE(decode(64, {0xC5, 0xFC, 0x44, 0xCA}).valid);
}

TEST(X86Decode, Evex)
{
    // The bytes of llvm-mc: masks, zeroing, broadcasts, rounding, disp8*N, registers above 15, VSIB.
    const Case cases[] = {
        {64,             {0x62, 0xF1, 0x6C, 0x48, 0x58, 0xCB},                             "VADDPS ZMM1,ZMM2,ZMM3"},
        {64,       {0x62, 0xF1, 0x6C, 0xC9, 0x58, 0x48, 0x01},                  "VADDPS ZMM1{K1}{Z},ZMM2,[RAX+40]"},
        {64,       {0x62, 0xF1, 0x6C, 0x58, 0x58, 0x48, 0x02},        "VADDPS ZMM1,ZMM2,DWORD PTR [RAX+08]{1TO16}"},
        {64,             {0x62, 0xF1, 0x6C, 0x18, 0x58, 0xCB},                    "VADDPS ZMM1,ZMM2,ZMM3,{RN-SAE}"},
        {64,             {0x62, 0xA1, 0xED, 0x00, 0x58, 0xCB},                          "VADDPD XMM17,XMM18,XMM19"},
        {64,       {0x62, 0xF1, 0x6C, 0x4A, 0xC2, 0xCB, 0x03},                        "VCMPPS K1{K2},ZMM2,ZMM3,03"},
        {64,       {0x62, 0xF3, 0x7D, 0x18, 0x1D, 0xD1, 0x03},                      "VCVTPS2PH YMM1,ZMM2,{SAE},03"},
        {64,       {0x62, 0xF1, 0xED, 0x39, 0xD4, 0x48, 0x20},    "VPADDQ YMM1{K1},YMM2,QWORD PTR [RAX+100]{1TO4}"},
        {64,             {0x62, 0xF1, 0x7F, 0xC9, 0x6F, 0x08},                        "VMOVDQU8 ZMM1{K1}{Z},[RAX]"},
        {64,       {0x62, 0xF1, 0x7C, 0x48, 0x29, 0x48, 0x40},                           "VMOVAPS [RAX+1000],ZMM1"},
        {64, {0x62, 0xF2, 0x7D, 0x49, 0x90, 0x4C, 0x90, 0x40},    "VPGATHERDD ZMM1{K1},DWORD PTR [RAX+ZMM2*4+100]"},
        {64,       {0x62, 0xF2, 0x7D, 0x41, 0xA3, 0x0C, 0xD0},      "VSCATTERQPS DWORD PTR [RAX+ZMM18*8]{K1},YMM1"},
        {64,       {0x62, 0xF3, 0x7D, 0x48, 0x19, 0xD1, 0x01},                        "VEXTRACTF32X4 XMM1,ZMM2,01"},
        {64,             {0x62, 0xF1, 0x6D, 0x48, 0x76, 0xCB},                             "VPCMPEQD K1,ZMM2,ZMM3"},
        {64,             {0x62, 0xF1, 0xEE, 0x38, 0x2A, 0xC8},                  "VCVTSI2SS XMM1,XMM2,{RD-SAE},RAX"},
        {64,       {0x62, 0xF2, 0x7D, 0x49, 0x62, 0x48, 0x05},                       "VPEXPANDB ZMM1{K1},[RAX+05]"},
        {64, {0x62, 0xC3, 0xFD, 0x5E, 0x71, 0x70, 0x01, 0x82}, "VPSHLDQ ZMM22{K6},ZMM0,QWORD PTR [R8+08]{1TO8},82"},
        {64,       {0x62, 0xF5, 0x7E, 0x09, 0x10, 0x48, 0x01},                 "VMOVSH XMM1{K1},WORD PTR [RAX+02]"},
        {64,             {0x62, 0xF2, 0x67, 0x48, 0x68, 0xD4},                        "VP2INTERSECTD K2,ZMM3,ZMM4"},
    };

    for(const Case &c : cases)
    {
        x86_instruction in = decode(c.mode, c.bytes);

        EXPECT_TRUE(in.valid) << c.text;
        EXPECT_EQ(in.length, c.bytes.size()) << c.text;
        EXPECT_EQ(squeeze(in.text), c.text);
    }

    // EVEX.L'L 11 without rounding, zeroing a store, a mask where none is taken, and an extension bit outside
    // 64-bit code are no instructions; outside 64-bit code 62 with a memory ModRM is BOUND.
    EXPECT_FALSE(decode(64, {0x62, 0xF1, 0x6C, 0x68, 0x58, 0xCB}).valid);
    EXPECT_FALSE(decode(64, {0x62, 0xF1, 0x7C, 0xC9, 0x29, 0x08}).valid);
    EXPECT_FALSE(decode(64, {0x62, 0xF3, 0x7D, 0x09, 0x14, 0xC8, 0x01}).valid);
    EXPECT_EQ(squeeze(decode(32, {0x62, 0x08}).text), "BOUND ECX,[EAX]");
    EXPECT_EQ(squeeze(decode(32, {0x62, 0xF1, 0x6C, 0x48, 0x58, 0xCB}).text), "VADDPS ZMM1,ZMM2,ZMM3");
}

TEST(X86Decode, ApxRegisters)
{
    // REX2 and EVEX's fifth register bits, with the bytes of llvm-mc.
    const Case cases[] = {
        {64,                                           {0xD5, 0x58, 0x01, 0xC8},                     "ADD R16,R17"},
        {64,                                     {0xD5, 0x55, 0x8A, 0x77, 0x01},               "MOV R30B,[R31+01]"},
        {64,                                           {0xD5, 0xC0, 0xAF, 0x0A},                 "IMUL R17D,[RDX]"},
        {64,                               {0xD5, 0x78, 0x8D, 0x44, 0x51, 0x04},          "LEA R16,[R17+R18*2+04]"},
        {64,                                                 {0xD5, 0x18, 0x58},                        "POPP R16"},
        {64,                                                 {0xD5, 0x19, 0x55},                       "PUSHP R29"},
        {64, {0xD5, 0x00, 0xA1, 0x78, 0x56, 0x34, 0x12, 0x00, 0x00, 0x00, 0x00},         "JMPABS 0000000012345678"},
        {64,                               {0x62, 0xF9, 0x6C, 0x48, 0x58, 0x08},          "VADDPS ZMM1,ZMM2,[R16]"},
        {64,                   {0x62, 0x99, 0x68, 0x08, 0x58, 0x4C, 0xF7, 0x04}, "VADDPS XMM1,XMM2,[R31+R30*8+40]"},
        {64,                               {0x62, 0xFA, 0x7D, 0x48, 0x7C, 0xCA},          "VPBROADCASTD ZMM1,R18D"},
        {64,                               {0x62, 0xE1, 0xFE, 0x08, 0x2D, 0xE1},              "VCVTSS2SI R20,XMM1"},
    };

    for(const Case &c : cases)
    {
        x86_instruction in = decode(c.mode, c.bytes);

        EXPECT_TRUE(in.valid) << c.text;
        EXPECT_EQ(in.length, c.bytes.size()) << c.text;
        EXPECT_EQ(squeeze(in.text), c.text);
    }

    // REX2 takes no Jcc, moffs MOV, LOOP, relative call or jump, nor MOV to CR; SIB base 101 with mod 00 is no base,
    // even with B4, as GNU objdump reads it.
    EXPECT_FALSE(decode(64, {0xD5, 0x00, 0x74, 0x05}).valid);
    EXPECT_FALSE(decode(64, {0xD5, 0x00, 0xE8, 0x00, 0x00, 0x00, 0x00}).valid);
    EXPECT_FALSE(decode(64, {0xD5, 0x80, 0x22, 0xC0}).valid);
    EXPECT_EQ(squeeze(decode(64, {0xD5, 0x7B, 0x03, 0x1C, 0x7D, 0x1D, 0xE2, 0xAD, 0x9C}).text),
              "ADD R19,[R31*2-63521DE3]");
}

TEST(X86Decode, ApxInstructions)
{
    // EVEX map 4 and APX's EVEX forms of VEX instructions, with the bytes of llvm-mc.
    const Case cases[] = {
        {64,             {0x62, 0xF4, 0xE4, 0x18, 0x01, 0xCA},             "ADD RBX,RDX,RCX"},
        {64,             {0x62, 0xF4, 0xE4, 0x1C, 0x01, 0xCA},        "{NF} ADD RBX,RDX,RCX"},
        {64,             {0x62, 0xF4, 0x65, 0x18, 0x01, 0xCA},                "ADD BX,DX,CX"},
        {64,             {0x62, 0xF4, 0x64, 0x08, 0x38, 0xCA},     "CCMPS {DFV=OF,SF} DL,CL"},
        {64,             {0x62, 0xF4, 0x64, 0x18, 0x40, 0xCA},           "CMOVO EBX,ECX,EDX"},
        {64,             {0x62, 0xF4, 0x7C, 0x08, 0x40, 0xCA},             "CFCMOVO ECX,EDX"},
        {64,             {0x62, 0xF4, 0x64, 0x1C, 0x40, 0xCA},         "CFCMOVO EBX,ECX,EDX"},
        {64,             {0x62, 0xF4, 0x7F, 0x18, 0x40, 0xC2},                   "SETZUO DL"},
        {64,             {0x62, 0xF4, 0xE4, 0x18, 0x8F, 0xC2},               "POP2P RBX,RDX"},
        {64,             {0x62, 0xF4, 0x64, 0x18, 0xFF, 0xF2},               "PUSH2 RBX,RDX"},
        {64, {0x62, 0xF4, 0x65, 0x1C, 0x24, 0x48, 0x01, 0x05}, "{NF} SHLD BX,[RAX+01],CX,05"},
        {64,             {0x62, 0xF2, 0x7C, 0x0C, 0xF2, 0xCA},       "{NF} ANDN ECX,EAX,EDX"},
        {64,             {0x62, 0xF1, 0x7F, 0x08, 0x92, 0xCA},                "KMOVD K1,EDX"},
    };

    for(const Case &c : cases)
    {
        x86_instruction in = decode(c.mode, c.bytes);

        EXPECT_TRUE(in.valid) << c.text;
        EXPECT_EQ(in.length, c.bytes.size()) << c.text;
        EXPECT_EQ(squeeze(in.text), c.text);
    }

    // NF where the instruction has none (ADC), F3 on ADD, map 4 outside 64-bit code.
    EXPECT_FALSE(decode(64, {0x62, 0xF4, 0x64, 0x1C, 0x11, 0xCA}).valid);
    EXPECT_FALSE(decode(64, {0x62, 0xF4, 0x66, 0x18, 0x01, 0xCA}).valid);
    EXPECT_FALSE(decode(32, {0x62, 0xF4, 0x64, 0x18, 0x01, 0xCA}).valid);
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