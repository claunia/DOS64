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

TEST(X86Assemble, Avx)
{
    // The bytes llvm-mc gives.
    EXPECT_EQ(assemble(64, "VADDPS YMM0,YMM1,YMM2"), (std::vector<uint8_t>{0xC5, 0xF4, 0x58, 0xC2}));
    EXPECT_EQ(assemble(64, "VXORPS YMM8,YMM9,YMM10"), (std::vector<uint8_t>{0xC4, 0x41, 0x34, 0x57, 0xC2}));
    EXPECT_EQ(assemble(64, "VMOVSS XMM0,DWORD PTR [RAX]"), (std::vector<uint8_t>{0xC5, 0xFA, 0x10, 0x00}));
    EXPECT_EQ(assemble(64, "VMOVSS XMM0,XMM1,XMM2"), (std::vector<uint8_t>{0xC5, 0xF2, 0x10, 0xC2}));
    EXPECT_EQ(assemble(64, "VPERMQ YMM1,YMM2,1B"), (std::vector<uint8_t>{0xC4, 0xE3, 0xFD, 0x00, 0xCA, 0x1B}));
    EXPECT_EQ(assemble(64, "VBLENDVPS YMM1,YMM2,YMM3,YMM4"),
              (std::vector<uint8_t>{0xC4, 0xE3, 0x6D, 0x4A, 0xCB, 0x40}));
    EXPECT_EQ(assemble(64, "VZEROALL"), (std::vector<uint8_t>{0xC5, 0xFC, 0x77}));
    EXPECT_EQ(assemble(64, "SHLX RSP,RCX,RSI"), (std::vector<uint8_t>{0xC4, 0xE2, 0xC9, 0xF7, 0xE1}));
    EXPECT_EQ(assemble(64, "PEXTRB EAX,XMM1,3"), (std::vector<uint8_t>{0x66, 0x0F, 0x3A, 0x14, 0xC8, 0x03}));
    EXPECT_EQ(round_trip(64, "VFMADD231PS YMM1,YMM2,YMM3"), "VFMADD231PS YMM1,YMM2,YMM3");
    EXPECT_EQ(round_trip(64, "VINSERTF128 YMM1,YMM2,XMM3,01"), "VINSERTF128 YMM1,YMM2,XMM3,01");
    EXPECT_EQ(round_trip(64, "PBLENDVB XMM1,XMM2,XMM0"), "PBLENDVB XMM1,XMM2,XMM0");

    // VSIB: the index vector's size and VEX.W choose the form.
    EXPECT_EQ(assemble(64, "VPGATHERDD YMM0,DWORD PTR [RAX+YMM1*4],YMM2"),
              (std::vector<uint8_t>{0xC4, 0xE2, 0x6D, 0x90, 0x04, 0x88}));
    EXPECT_EQ(assemble(64, "VPGATHERQD XMM0,[RAX+YMM1*4],XMM2"),
              (std::vector<uint8_t>{0xC4, 0xE2, 0x6D, 0x91, 0x04, 0x88}));
    EXPECT_EQ(assemble(64, "VGATHERDPD YMM3,[RBX+XMM9*8],YMM4"),
              (std::vector<uint8_t>{0xC4, 0xA2, 0xDD, 0x92, 0x1C, 0xCB}));
    EXPECT_EQ(assemble(64, "VGATHERDPS YMM13,[R13+YMM4*8-80],YMM14"),
              (std::vector<uint8_t>{0xC4, 0x42, 0x0D, 0x92, 0x6C, 0xE5, 0x80}));
    EXPECT_EQ(round_trip(32, "VGATHERDPD XMM3,QWORD PTR [EBX+XMM7*8],XMM4"),
              "VGATHERDPD XMM3,QWORD PTR [EBX+XMM7*8],XMM4");
    EXPECT_TRUE(assemble(64, "VPGATHERDQ YMM0,[RAX+YMM1*8],YMM2").empty());
    EXPECT_TRUE(assemble(64, "VPGATHERDD YMM0,[RAX+RBX],YMM2").empty());
    EXPECT_TRUE(assemble(64, "VMOVDQU XMM0,[RAX+XMM1]").empty());

    // The newest VEX instructions.
    EXPECT_EQ(assemble(64, "VGF2P8AFFINEQB YMM1,YMM2,[RAX],5"),
              (std::vector<uint8_t>{0xC4, 0xE3, 0xED, 0xCE, 0x08, 0x05}));
    EXPECT_EQ(assemble(64, "VPDPWUSDS XMM1,XMM2,XMM3"), (std::vector<uint8_t>{0xC4, 0xE2, 0x69, 0xD3, 0xCB}));
    EXPECT_EQ(assemble(64, "CMPNLEXADD [R9+8],R10,R11"), (std::vector<uint8_t>{0xC4, 0x42, 0xA1, 0xEF, 0x51, 0x08}));
    EXPECT_TRUE(assemble(32, "CMPBEXADD [EAX],ECX,EDX").empty());
    EXPECT_TRUE(assemble(64, "VPEXTRW EAX,YMM2,3").empty());
    EXPECT_EQ(assemble(64, "VPEXTRW EAX,XMM2,3"), (std::vector<uint8_t>{0xC5, 0xF9, 0xC5, 0xC2, 0x03}));

    // FMA4 and XOP: VEX.W chooses which of the last two operands may be memory.
    EXPECT_EQ(assemble(64, "VFNMSUBSD XMM1,XMM2,XMM4,QWORD PTR [RAX]"),
              (std::vector<uint8_t>{0xC4, 0xE3, 0xE9, 0x7F, 0x08, 0x40}));
    EXPECT_EQ(assemble(64, "VPROTD XMM1,[RAX],XMM3"), (std::vector<uint8_t>{0x8F, 0xE9, 0x60, 0x92, 0x08}));
    EXPECT_EQ(assemble(64, "VPROTQ XMM1,XMM2,[RAX]"), (std::vector<uint8_t>{0x8F, 0xE9, 0xE8, 0x93, 0x08}));
    EXPECT_EQ(assemble(64, "LLWPCB RAX"), (std::vector<uint8_t>{0x8F, 0xE9, 0xF8, 0x12, 0xC0}));
    EXPECT_EQ(round_trip(64, "VFMADDPS XMM1,XMM2,XMM3,XMM4"), "VFMADDPS XMM1,XMM2,XMM3,XMM4");

    // AMX: a tile load's memory takes a SIB byte even without an index.
    EXPECT_EQ(assemble(64, "TILELOADD TMM2,[RAX]"), (std::vector<uint8_t>{0xC4, 0xE2, 0x7B, 0x4B, 0x14, 0x20}));
    EXPECT_EQ(assemble(64, "TILERELEASE"), (std::vector<uint8_t>{0xC4, 0xE2, 0x78, 0x49, 0xC0}));
    EXPECT_EQ(assemble(64, "TDPBF16PS TMM4,TMM5,TMM6"), (std::vector<uint8_t>{0xC4, 0xE2, 0x4A, 0x5C, 0xE5}));
    EXPECT_TRUE(assemble(32, "TILEZERO TMM3").empty());

    // Opmask instructions.
    EXPECT_EQ(assemble(64, "KXNORQ K1,K2,K3"), (std::vector<uint8_t>{0xC4, 0xE1, 0xEC, 0x46, 0xCB}));
    EXPECT_EQ(assemble(64, "KMOVD K1,[RAX]"), (std::vector<uint8_t>{0xC4, 0xE1, 0xF9, 0x90, 0x08}));
    EXPECT_EQ(assemble(64, "KMOVW EAX,K1"), (std::vector<uint8_t>{0xC5, 0xF8, 0x93, 0xC1}));

    // AVX-512: EVEX only where the operands need it, as their marks, registers or sizes do.
    EXPECT_EQ(assemble(64, "VADDPS ZMM1{K1}{Z},ZMM2,[RAX+40]"),
              (std::vector<uint8_t>{0x62, 0xF1, 0x6C, 0xC9, 0x58, 0x48, 0x01}));
    EXPECT_EQ(assemble(64, "VADDPS ZMM1,ZMM2,DWORD PTR [RAX+8]{1TO16}"),
              (std::vector<uint8_t>{0x62, 0xF1, 0x6C, 0x58, 0x58, 0x48, 0x02}));
    EXPECT_EQ(assemble(64, "VADDPS ZMM1,ZMM2,ZMM3,{RN-SAE}"),
              (std::vector<uint8_t>{0x62, 0xF1, 0x6C, 0x18, 0x58, 0xCB}));
    EXPECT_EQ(assemble(64, "VCVTPS2PH YMM1,ZMM2,{SAE},3"),
              (std::vector<uint8_t>{0x62, 0xF3, 0x7D, 0x18, 0x1D, 0xD1, 0x03}));
    EXPECT_EQ(assemble(64, "VPGATHERDD ZMM1{K1},[RAX+ZMM2*4+100]"),
              (std::vector<uint8_t>{0x62, 0xF2, 0x7D, 0x49, 0x90, 0x4C, 0x90, 0x40}));
    EXPECT_EQ(assemble(64, "VADDPD XMM17,XMM18,XMM19"), (std::vector<uint8_t>{0x62, 0xA1, 0xED, 0x00, 0x58, 0xCB}));
    EXPECT_EQ(assemble(64, "VADDPS YMM1,YMM2,YMM3"), (std::vector<uint8_t>{0xC5, 0xEC, 0x58, 0xCB}));
    EXPECT_TRUE(assemble(64, "VMOVAPS [RAX]{K1}{Z},ZMM1").empty());
    EXPECT_TRUE(assemble(64, "VPEXTRB EAX{K1},XMM1,1").empty());

    // APX's R16 to R31: REX2 for legacy instructions, EVEX's bits for the others.
    EXPECT_EQ(assemble(64, "ADD R16,R17"), (std::vector<uint8_t>{0xD5, 0x58, 0x01, 0xC8}));
    EXPECT_EQ(assemble(64, "MOVZX R16D,BYTE PTR [R17]"), (std::vector<uint8_t>{0xD5, 0xD0, 0xB6, 0x01}));
    EXPECT_EQ(assemble(64, "PUSHP R29"), (std::vector<uint8_t>{0xD5, 0x19, 0x55}));
    EXPECT_EQ(assemble(64, "VADDPS XMM1,XMM2,[R31+R30*8+40]"),
              (std::vector<uint8_t>{0x62, 0x99, 0x68, 0x08, 0x58, 0x4C, 0xF7, 0x04}));
    EXPECT_TRUE(assemble(64, "MOV AH,R16B").empty());
    EXPECT_TRUE(assemble(32, "ADD R16,R17").empty());

    // APX's map 4: a new data destination, no flags, CCMPcc's default flags; plain forms stay legacy.
    EXPECT_EQ(assemble(64, "ADD RBX,RDX,RCX"), (std::vector<uint8_t>{0x62, 0xF4, 0xE4, 0x18, 0x01, 0xCA}));
    EXPECT_EQ(assemble(64, "{NF} ADD EDX,ECX"), (std::vector<uint8_t>{0x62, 0xF4, 0x7C, 0x0C, 0x01, 0xCA}));
    EXPECT_EQ(assemble(64, "CTESTL {DFV=CF} EDX,08070605"),
              (std::vector<uint8_t>{0x62, 0xF4, 0x0C, 0x0C, 0xF7, 0xC2, 0x05, 0x06, 0x07, 0x08}));
    EXPECT_EQ(assemble(64, "PUSH2 RBX,RDX"), (std::vector<uint8_t>{0x62, 0xF4, 0x64, 0x18, 0xFF, 0xF2}));
    EXPECT_EQ(assemble(64, "{NF} ANDN ECX,EAX,EDX"), (std::vector<uint8_t>{0x62, 0xF2, 0x7C, 0x0C, 0xF2, 0xCA}));
    EXPECT_EQ(assemble(64, "ADD EDX,ECX"), (std::vector<uint8_t>{0x01, 0xCA}));
    EXPECT_TRUE(assemble(64, "{NF} ADC EDX,ECX").empty());

    // VEX.W chooses forms outside 64-bit code too.
    EXPECT_EQ(assemble(32, "VPSRLVQ XMM1,XMM2,XMM3"), (std::vector<uint8_t>{0xC4, 0xE2, 0xE9, 0x45, 0xCB}));
    EXPECT_EQ(round_trip(32, "VPSRLVQ XMM1,XMM2,XMM3"), "VPSRLVQ XMM1,XMM2,XMM3");
    EXPECT_EQ(round_trip(32, "VPERMQ YMM1,YMM2,1B"), "VPERMQ YMM1,YMM2,1B");

    // YMM registers need VEX.
    EXPECT_TRUE(assemble(64, "ADDPS YMM0,YMM1").empty());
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