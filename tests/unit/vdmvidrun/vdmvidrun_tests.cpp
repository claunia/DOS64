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
 * @file vdmvidrun_tests.cpp
 * @brief Tests of which instructions the emulated CPU goes on with after a client's access to planar video memory,
 *        and of when the client goes on natively (D382).
 *
 * The instructions are the ones drawing loops are made of, DOOM's column and span loops among them, and the ones the
 * emulated CPU must leave to the processor: the FPU's, MMX's and SSE's, whose registers are the processor's, the
 * segment registers', the flags register's, far transfers, interrupts, and those that can raise an exception.
 */

#include "vidrun.h"

#include <gtest/gtest.h>

#include <initializer_list>
#include <vector>

namespace
{
/** What to do with the instruction of @p bytes, padded as code that follows it would be. */
VDM_RunNext next(std::initializer_list<uint8_t> bytes, bool i486 = true)
{
    std::vector<uint8_t> code(bytes);

    code.resize(code.size() + 16, 0x90);
    return VDM_ClassifyNext(code.data(), i486);
}

constexpr VDM_RunNext run  = VDM_RunNext::run;
constexpr VDM_RunNext port = VDM_RunNext::port;
constexpr VDM_RunNext stop = VDM_RunNext::stop;
}  // namespace

TEST(VdmVidRun, RunsDoomsColumnLoop)
{
    // DOOM 1.9's R_DrawColumn, mode X: the texel through the colour map, stored, then the next row and texel.
    EXPECT_EQ(next({0x89, 0xD3}), run);                    // MOV EBX,EDX
    EXPECT_EQ(next({0xC1, 0xEB, 0x10}), run);              // SHR EBX,16
    EXPECT_EQ(next({0x83, 0xE3, 0x7F}), run);              // AND EBX,127
    EXPECT_EQ(next({0x8A, 0x1C, 0x1E}), run);              // MOV BL,[ESI+EBX]
    EXPECT_EQ(next({0x8A, 0x04, 0x19}), run);              // MOV AL,[ECX+EBX]
    EXPECT_EQ(next({0x88, 0x07}), run);                    // MOV [EDI],AL
    EXPECT_EQ(next({0x83, 0xC7, 0x50}), run);              // ADD EDI,80
    EXPECT_EQ(next({0x01, 0xEA}), run);                    // ADD EDX,EBP
    EXPECT_EQ(next({0x4E}), run);                          // DEC ESI
    EXPECT_EQ(next({0x75, 0xE0}), run);                    // JNZ
    EXPECT_EQ(next({0x0F, 0x85, 0, 0, 0, 0}), run);        // JNZ rel32
    EXPECT_EQ(next({0xE2, 0xF0}), run);                    // LOOP
    EXPECT_EQ(next({0xC3}), run);                          // RET
    EXPECT_EQ(next({0xE8, 0, 0, 0, 0}), run);              // CALL rel32
    EXPECT_EQ(next({0xFF, 0xD0}), run);                    // CALL EAX
    EXPECT_EQ(next({0xFF, 0x24, 0x85, 0, 0, 0, 0}), run);  // JMP [table+EAX*4]
    EXPECT_EQ(next({0x55}), run);                          // PUSH EBP
    EXPECT_EQ(next({0x61}), run);                          // POPA
    EXPECT_EQ(next({0xF3, 0xAB}), run);                    // REP STOSD
    EXPECT_EQ(next({0x66, 0xA5}), run);                    // MOVSW
    EXPECT_EQ(next({0x0F, 0xB6, 0x06}), run);              // MOVZX EAX,BYTE [ESI]
    EXPECT_EQ(next({0x0F, 0xAF, 0xC3}), run);              // IMUL EAX,EBX
    EXPECT_EQ(next({0xF7, 0xEB}), run);                    // IMUL EBX
    EXPECT_EQ(next({0x0F, 0xAC, 0xD0, 0x10}), run);        // SHRD EAX,EDX,16
    EXPECT_EQ(next({0x8D, 0x04, 0x80}), run);              // LEA EAX,[EAX+EAX*4]
    EXPECT_EQ(next({0xFC}), run);                          // CLD
    EXPECT_EQ(next({0x26, 0x88, 0x05, 0, 0, 0, 0}), run);  // MOV ES:[addr],AL
    EXPECT_EQ(next({0x8C, 0xD8}), run);                    // MOV EAX,DS
}

TEST(VdmVidRun, LeavesTheProcessorsOwnRegistersToIt)
{
    EXPECT_EQ(next({0xD9, 0x45, 0x08}), stop);        // FLD DWORD [EBP+8]
    EXPECT_EQ(next({0xDE, 0xC9}), stop);              // FMULP
    EXPECT_EQ(next({0x9B}), stop);                    // WAIT
    EXPECT_EQ(next({0x0F, 0x6F, 0x06}), stop);        // MOVQ MM0,[ESI]
    EXPECT_EQ(next({0x0F, 0x10, 0x06}), stop);        // MOVUPS XMM0,[ESI]
    EXPECT_EQ(next({0x66, 0x0F, 0x7F, 0x07}), stop);  // MOVDQA [EDI],XMM0
    EXPECT_EQ(next({0x0F, 0x77}), stop);              // EMMS
    EXPECT_EQ(next({0x0F, 0x31}), stop);              // RDTSC
    EXPECT_EQ(next({0x0F, 0xA2}), stop);              // CPUID
    EXPECT_EQ(next({0x0F, 0x44, 0xC3}), stop);        // CMOVE
}

TEST(VdmVidRun, StopsAtSegmentsFlagsAndFarTransfers)
{
    EXPECT_EQ(next({0x8E, 0xD8}), stop);              // MOV DS,AX
    EXPECT_EQ(next({0x1F}), stop);                    // POP DS
    EXPECT_EQ(next({0x06}), stop);                    // PUSH ES
    EXPECT_EQ(next({0x0F, 0xA9}), stop);              // POP GS
    EXPECT_EQ(next({0xC4, 0x06}), stop);              // LES
    EXPECT_EQ(next({0x0F, 0xB2, 0x06}), stop);        // LSS
    EXPECT_EQ(next({0x9C}), stop);                    // PUSHF
    EXPECT_EQ(next({0x9D}), stop);                    // POPF
    EXPECT_EQ(next({0x9A, 0, 0, 0, 0, 0, 0}), stop);  // CALL far
    EXPECT_EQ(next({0xEA, 0, 0, 0, 0, 0, 0}), stop);  // JMP far
    EXPECT_EQ(next({0xFF, 0x1E}), stop);              // CALL FAR [ESI]
    EXPECT_EQ(next({0xFF, 0x2E}), stop);              // JMP FAR [ESI]
    EXPECT_EQ(next({0xCB}), stop);                    // RETF
    EXPECT_EQ(next({0xCF}), stop);                    // IRET
    EXPECT_EQ(next({0xCD, 0x31}), stop);              // INT 31h
    EXPECT_EQ(next({0xCC}), stop);                    // INT 3
    EXPECT_EQ(next({0xF4}), stop);                    // HLT
    EXPECT_EQ(next({0x0F, 0x01, 0x06}), stop);        // SGDT
    EXPECT_EQ(next({0x0F, 0x20, 0xC0}), stop);        // MOV EAX,CR0
    EXPECT_EQ(next({0x0F, 0x32}), stop);              // RDMSR
}

TEST(VdmVidRun, StopsWhereAnExceptionCanBeRaised)
{
    EXPECT_EQ(next({0xF7, 0xF3}), VDM_RunNext::divide);  // DIV EBX: seen beforehand
    EXPECT_EQ(next({0xF7, 0xFB}), VDM_RunNext::divide);  // IDIV EBX
    EXPECT_EQ(next({0xF6, 0x36}), stop);                 // DIV BYTE [ESI]
    EXPECT_EQ(next({0xF7, 0x3E}), stop);                 // IDIV DWORD [ESI]
    EXPECT_EQ(next({0x62, 0x06}), stop);                 // BOUND
    EXPECT_EQ(next({0xCE}), stop);                       // INTO
    EXPECT_EQ(next({0xD4, 0x00}), stop);                 // AAM 0
    EXPECT_EQ(next({0x8D, 0xC0}), stop);                 // LEA with a register: invalid
    EXPECT_EQ(next({0x8C, 0xF8}), stop);                 // MOV EAX,segment register 7: invalid
    EXPECT_EQ(next({0x0F, 0x0B}), stop);                 // UD2
    EXPECT_EQ(next({0x0F, 0xBA, 0x06, 1}), stop);        // 0F BA /0: invalid
    EXPECT_EQ(next({0xC6, 0xF8, 0}), stop);              // C6 /7
    EXPECT_EQ(next({0xFE, 0x10}), stop);                 // FE /2
    EXPECT_EQ(next({0xFF, 0x38}), stop);                 // FF /7
    EXPECT_EQ(next({0x6C}), stop);                       // INSB
    EXPECT_EQ(next({0xF3, 0x6F}), stop);                 // REP OUTSW
}

TEST(VdmVidRun, LeavesPortsAndTheInterruptFlagToTheHost)
{
    EXPECT_EQ(next({0xEE}), port);              // OUT DX,AL: the map mask, between DOOM's columns
    EXPECT_EQ(next({0x66, 0xEF}), port);        // OUT DX,AX
    EXPECT_EQ(next({0xEF}), port);              // OUT DX,EAX
    EXPECT_EQ(next({0xE6, 0x43}), port);        // OUT 43h,AL
    EXPECT_EQ(next({0xEC}), port);              // IN AL,DX
    EXPECT_EQ(next({0xE5, 0x40}), port);        // IN AX,40h
    EXPECT_EQ(next({0xFA}), port);              // CLI
    EXPECT_EQ(next({0xFB}), port);              // STI
    EXPECT_EQ(next({0x66, 0x66, 0xEE}), stop);  // Forms the host does not carry out fault natively.
    EXPECT_EQ(next({0x2E, 0xEE}), stop);
    EXPECT_EQ(next({0xF3, 0xEC}), stop);
}

TEST(VdmVidRun, KnowsThe486sInstructions)
{
    EXPECT_EQ(next({0x0F, 0xC8}, true), run);  // BSWAP EAX
    EXPECT_EQ(next({0x0F, 0xC8}, false), stop);
    EXPECT_EQ(next({0x0F, 0xC1, 0x06}, true), run);        // XADD
    EXPECT_EQ(next({0x0F, 0xB1, 0x0E}, false), stop);      // CMPXCHG
    EXPECT_EQ(next({0xF0, 0x0F, 0xB1, 0x0E}, true), run);  // LOCK CMPXCHG
}

TEST(VdmVidRun, SkipsPrefixesButNotEndlessOnes)
{
    EXPECT_EQ(next({0x66, 0x67, 0x2E, 0x89, 0x07}), run);
    std::vector<uint8_t> code(32, 0x66);

    EXPECT_EQ(VDM_ClassifyNext(code.data(), true), stop);
}

TEST(VdmVidRun, GoesOnWhileVideoMemoryIsReached)
{
    VDM_RunBudget budget(100, 4);

    // Each step that reaches video memory starts the count again.
    for(uint64_t accesses = 101; accesses < 200; accesses++) EXPECT_TRUE(budget.step(accesses));

    EXPECT_TRUE(budget.step(199));
    EXPECT_TRUE(budget.step(199));
    EXPECT_TRUE(budget.step(199));
    EXPECT_FALSE(budget.step(199));  // The fourth step in a row without: the loop is over.
}

TEST(VdmVidRun, EndsAfterTheQuietStepsFromTheStart)
{
    VDM_RunBudget budget(7);

    for(uint32_t i = 1; i < VDM_RUN_QUIET_STEPS; i++) EXPECT_TRUE(budget.step(7));

    EXPECT_FALSE(budget.step(7));
}

namespace
{
/** The length of the instruction of @p bytes, in a 32-bit code segment or not, and whether it ends a straight run. */
VDM_RunStep decode(std::initializer_list<uint8_t> bytes, bool big = true)
{
    std::vector<uint8_t> code(bytes);

    code.resize(code.size() + 16, 0x90);
    return VDM_DecodeNext(code.data(), big, true);
}

/** True when @p bytes decode to an instruction to run of exactly their length, ending a straight run if @p last. */
bool runs(std::initializer_list<uint8_t> bytes, bool last = false, bool big = true)
{
    const VDM_RunStep step = decode(bytes, big);

    return step.next == VDM_RunNext::run && step.length == bytes.size() && step.last == last;
}
}  // namespace

TEST(VdmVidRun, KnowsTheLengthsOf32BitCode)
{
    EXPECT_TRUE(runs({0x89, 0xD3}));                          // MOV EBX,EDX
    EXPECT_TRUE(runs({0x8A, 0x1C, 0x1E}));                    // MOV BL,[ESI+EBX]: SIB
    EXPECT_TRUE(runs({0x88, 0x47, 0x50}));                    // MOV [EDI+50h],AL: disp8
    EXPECT_TRUE(runs({0x88, 0x87, 0, 1, 0, 0}));              // MOV [EDI+100h],AL: disp32
    EXPECT_TRUE(runs({0x8B, 0x05, 0x3C, 0xF1, 0x18, 0x40}));  // MOV EAX,[4018F13Ch]
    EXPECT_TRUE(runs({0x8B, 0x04, 0x85, 0, 0, 0, 0}));        // MOV EAX,[table+EAX*4]: SIB without base
    EXPECT_TRUE(runs({0x8B, 0x44, 0x24, 0x08}));              // MOV EAX,[ESP+8]
    EXPECT_TRUE(runs({0x8B, 0x84, 0x24, 0, 1, 0, 0}));        // MOV EAX,[ESP+100h]
    EXPECT_TRUE(runs({0xC1, 0xEB, 0x10}));                    // SHR EBX,16
    EXPECT_TRUE(runs({0x83, 0xE3, 0x7F}));                    // AND EBX,127
    EXPECT_TRUE(runs({0x81, 0xC7, 0x40, 0x01, 0, 0}));        // ADD EDI,140h
    EXPECT_TRUE(runs({0x81, 0x44, 0x24, 0x04, 1, 0, 0, 0}));  // ADD DWORD [ESP+4],1
    EXPECT_TRUE(runs({0x66, 0x81, 0xC7, 0x40, 0x01}));        // ADD DI,140h
    EXPECT_TRUE(runs({0xC7, 0x05, 0, 0, 0, 0, 1, 0, 0, 0}));  // MOV DWORD [addr],1
    EXPECT_TRUE(runs({0x66, 0xC7, 0x05, 0, 0, 0, 0, 1, 0}));  // MOV WORD [addr],1
    EXPECT_TRUE(runs({0xC6, 0x07, 0x2A}));                    // MOV BYTE [EDI],2Ah
    EXPECT_TRUE(runs({0x69, 0xC0, 0x40, 0x01, 0, 0}));        // IMUL EAX,EAX,140h
    EXPECT_TRUE(runs({0x6B, 0xC0, 0x50}));                    // IMUL EAX,EAX,80
    EXPECT_TRUE(runs({0xB8, 0x00, 0xA0, 0x0A, 0x00}));        // MOV EAX,0AA000h
    EXPECT_TRUE(runs({0xB0, 0x0F}));                          // MOV AL,0Fh
    EXPECT_TRUE(runs({0xA1, 0x3C, 0xF1, 0x18, 0x40}));        // MOV EAX,[moffs32]
    EXPECT_TRUE(runs({0x05, 0x00, 0x01, 0x00, 0x00}));        // ADD EAX,100h
    EXPECT_TRUE(runs({0x24, 0x0F}));                          // AND AL,0Fh
    EXPECT_TRUE(runs({0x68, 0, 0, 0, 0}));                    // PUSH imm32
    EXPECT_TRUE(runs({0x6A, 0x01}));                          // PUSH imm8
    EXPECT_TRUE(runs({0xA9, 0, 0, 0, 0}));                    // TEST EAX,imm32
    EXPECT_TRUE(runs({0xF7, 0xC3, 1, 0, 0, 0}));              // TEST EBX,1
    EXPECT_TRUE(runs({0xF6, 0x07, 0x80}));                    // TEST BYTE [EDI],80h
    EXPECT_TRUE(runs({0xF7, 0xEB}));                          // IMUL EBX
    EXPECT_TRUE(runs({0x0F, 0xB6, 0x04, 0x1E}));              // MOVZX EAX,BYTE [ESI+EBX]
    EXPECT_TRUE(runs({0x0F, 0xAC, 0xD0, 0x10}));              // SHRD EAX,EDX,16
    EXPECT_TRUE(runs({0x0F, 0xBA, 0xE0, 0x03}));              // BT EAX,3
    EXPECT_TRUE(runs({0x0F, 0x94, 0xC0}));                    // SETE AL
    EXPECT_TRUE(runs({0x0F, 0xC8}));                          // BSWAP EAX
    EXPECT_TRUE(runs({0x26, 0x88, 0x05, 0, 0, 0, 0}));        // MOV ES:[addr],AL
    EXPECT_TRUE(runs({0xC8, 0x10, 0x00, 0x00}));              // ENTER 10h,0
    EXPECT_TRUE(runs({0xA4}));                                // MOVSB
    EXPECT_TRUE(runs({0x4E}));                                // DEC ESI
}

TEST(VdmVidRun, EndsStraightRunsAtJumpsCallsReturnsAndRepeats)
{
    EXPECT_TRUE(runs({0x75, 0xE0}, true));                    // JNZ rel8
    EXPECT_TRUE(runs({0x0F, 0x85, 0, 0, 0, 0}, true));        // JNZ rel32
    EXPECT_TRUE(runs({0xE2, 0xF0}, true));                    // LOOP
    EXPECT_TRUE(runs({0xE8, 0, 0, 0, 0}, true));              // CALL rel32
    EXPECT_TRUE(runs({0xE9, 0, 0, 0, 0}, true));              // JMP rel32
    EXPECT_TRUE(runs({0xEB, 0x10}, true));                    // JMP rel8
    EXPECT_TRUE(runs({0xC3}, true));                          // RET
    EXPECT_TRUE(runs({0xC2, 0x08, 0x00}, true));              // RET 8
    EXPECT_TRUE(runs({0xFF, 0xD0}, true));                    // CALL EAX
    EXPECT_TRUE(runs({0xFF, 0x24, 0x85, 0, 0, 0, 0}, true));  // JMP [table+EAX*4]
    EXPECT_TRUE(runs({0xFF, 0x05, 0, 0, 0, 0}));              // INC DWORD [addr]
    EXPECT_TRUE(runs({0xF3, 0xAB}, true));                    // REP STOSD
    EXPECT_TRUE(runs({0xF3, 0x66, 0xA5}, true));              // REP MOVSW
}

TEST(VdmVidRun, KnowsTheLengthsOf16BitCode)
{
    EXPECT_TRUE(runs({0x88, 0x05}, false, false));                          // MOV [DI],AL
    EXPECT_TRUE(runs({0x88, 0x45, 0x50}, false, false));                    // MOV [DI+50h],AL
    EXPECT_TRUE(runs({0x88, 0x85, 0, 1}, false, false));                    // MOV [DI+100h],AL
    EXPECT_TRUE(runs({0x8B, 0x06, 0x34, 0x12}, false, false));              // MOV AX,[1234h]
    EXPECT_TRUE(runs({0x81, 0xC7, 0x40, 0x01}, false, false));              // ADD DI,140h
    EXPECT_TRUE(runs({0x66, 0x81, 0xC7, 0x40, 0x01, 0, 0}, false, false));  // ADD EDI,140h
    EXPECT_TRUE(runs({0xB8, 0x00, 0xA0}, false, false));                    // MOV AX,0A000h
    EXPECT_TRUE(runs({0xA1, 0x34, 0x12}, false, false));                    // MOV AX,[moffs16]
    EXPECT_TRUE(runs({0x67, 0x8A, 0x04, 0x1E}, false, false));              // MOV AL,[ESI+EBX]
    EXPECT_TRUE(runs({0x75, 0xF0}, true, false));                           // JNZ rel8
    EXPECT_TRUE(runs({0xE8, 0, 0}, true, false));                           // CALL rel16
    EXPECT_TRUE(runs({0x0F, 0x85, 0, 0}, true, false));                     // JNZ rel16
}

TEST(VdmVidRun, GivesNoLengthToWhatDoesNotRun)
{
    EXPECT_EQ(decode({0xD9, 0x45, 0x08}).next, VDM_RunNext::stop);
    EXPECT_EQ(decode({0xEE}).next, VDM_RunNext::port);
    EXPECT_EQ(decode({0xEE}).length, 0);
}

namespace
{
/** VDM_LINE_CODE bytes of code from @p bytes on, padded with what follows them. */
std::vector<uint8_t> code_of(std::initializer_list<uint8_t> bytes, uint8_t padding = 0xF4)
{
    std::vector<uint8_t> code(bytes);

    code.resize(VDM_LINE_CODE, padding);
    return code;
}
}  // namespace

TEST(VdmVidRun, DecodesALoopsStraightRunOnce)
{
    // MOV BL,[ESI+EBX]; MOV AL,[ECX+EBX]; MOV [EDI],AL; ADD EDI,80; DEC ESI; JNZ: one run of six.
    const auto    code = code_of({0x8A, 0x1C, 0x1E, 0x8A, 0x04, 0x19, 0x88, 0x07, 0x83, 0xC7, 0x50, 0x4E, 0x75, 0xF2});
    VDM_LineCache cache;
    const VDM_Line &line = cache.get(0x40100000, code.data(), true, true);

    EXPECT_EQ(line.count, 6);
    EXPECT_EQ(line.length, 14);
    EXPECT_EQ(line.next, VDM_RunNext::run);

    // The same code at the same address is the same run.
    EXPECT_EQ(&cache.get(0x40100000, code.data(), true, true), &line);
}

TEST(VdmVidRun, DecodesAgainCodeThatChanged)
{
    auto          code = code_of({0x88, 0x07, 0x47, 0xEB, 0xFB});  // MOV [EDI],AL; INC EDI; JMP back
    VDM_LineCache cache;

    EXPECT_EQ(cache.get(0x1000, code.data(), true, true).count, 3);

    code[2] = 0xFA;  // INC EDI becomes CLI.

    const VDM_Line &line = cache.get(0x1000, code.data(), true, true);

    EXPECT_EQ(line.count, 1);
    EXPECT_EQ(line.next, VDM_RunNext::port);
}

TEST(VdmVidRun, TellsWhatEndsARun)
{
    VDM_LineCache cache;

    const auto port = code_of({0x88, 0x07, 0xEE});  // MOV [EDI],AL; OUT DX,AL
    EXPECT_EQ(cache.get(0x2000, port.data(), true, true).count, 1);
    EXPECT_EQ(cache.get(0x2000, port.data(), true, true).next, VDM_RunNext::port);

    const auto fpu = code_of({0xD9, 0x45, 0x08});  // FLD: nothing to run.
    EXPECT_EQ(cache.get(0x3000, fpu.data(), true, true).count, 0);
    EXPECT_EQ(cache.get(0x3000, fpu.data(), true, true).next, VDM_RunNext::stop);

    // 16-bit and 32-bit code at one address are decoded apart: MOV AX,0A000h is followed by ADD [BX+SI],AL.
    const auto mov = code_of({0xB8, 0x00, 0xA0, 0x00, 0x00, 0xC3});
    EXPECT_EQ(cache.get(0x4000, mov.data(), true, true).count, 2);
    EXPECT_EQ(cache.get(0x4000, mov.data(), false, true).count, 3);
}

TEST(VdmVidRun, EndsARunBeforeAnInstructionThatDoesNotFit)
{
    std::vector<uint8_t> code(VDM_LINE_CODE, 0x90);  // NOPs (XCHG EAX,EAX) all the way.
    VDM_LineCache        cache;
    const VDM_Line      &line = cache.get(0x5000, code.data(), true, true);

    EXPECT_EQ(line.count, VDM_LINE_BYTES);
    EXPECT_EQ(line.length, VDM_LINE_BYTES);
    EXPECT_EQ(line.next, VDM_RunNext::run);
}

namespace
{
/** Whether the division of @p bytes faults with EAX @p eax, EDX @p edx and EBX @p ebx; ECX holds 0. */
bool faults(std::initializer_list<uint8_t> bytes, uint32_t eax, uint32_t edx, uint32_t ebx, bool big = true)
{
    const uint32_t regs[8] = {eax, 0, edx, ebx, 0, 0, 0, 0};

    return VDM_DivideFaults(code_of(bytes).data(), big, regs);
}
}  // namespace

TEST(VdmVidRun, SeesADivideErrorBeforehand)
{
    // DOOM's FixedDiv: IDIV EBX of EDX:EAX.
    EXPECT_FALSE(faults({0xF7, 0xFB}, 0x00010000, 0, 2));
    EXPECT_FALSE(faults({0xF7, 0xFB}, 0xFFFF0000, 0xFFFFFFFF, 2));          // -65536 / 2
    EXPECT_TRUE(faults({0xF7, 0xFB}, 1, 0, 0));                             // by zero
    EXPECT_TRUE(faults({0xF7, 0xFB}, 0, 1, 1));                             // 2^32 does not fit
    EXPECT_FALSE(faults({0xF7, 0xFB}, 0x7FFFFFFF, 0, 1));                   // 2^31 - 1 does
    EXPECT_TRUE(faults({0xF7, 0xFB}, 0x80000000, 0, 1));                    // 2^31 does not
    EXPECT_FALSE(faults({0xF7, 0xFB}, 0x80000000, 0xFFFFFFFF, 1));          // -2^31 does
    EXPECT_TRUE(faults({0xF7, 0xFB}, 0x80000000, 0xFFFFFFFF, 0xFFFFFFFF));  // -2^31 / -1 does not
    EXPECT_TRUE(faults({0xF7, 0xFB}, 0, 0x80000000, 0xFFFFFFFF));           // -2^63 / -1 does not either

    // DIV EBX, unsigned.
    EXPECT_FALSE(faults({0xF7, 0xF3}, 0xFFFFFFFF, 0, 1));
    EXPECT_FALSE(faults({0xF7, 0xF3}, 0, 1, 2));  // 2^32 / 2
    EXPECT_TRUE(faults({0xF7, 0xF3}, 0, 2, 2));   // 2^33 / 2

    // DIV BX, 16-bit: DX:AX; and in 16-bit code without a prefix.
    EXPECT_FALSE(faults({0x66, 0xF7, 0xF3}, 0x0000FFFF, 0, 1));
    EXPECT_TRUE(faults({0x66, 0xF7, 0xF3}, 0, 1, 1));
    EXPECT_FALSE(faults({0xF7, 0xF3}, 0, 1, 2, false));
    EXPECT_TRUE(faults({0xF7, 0xF3}, 0xDEAD0000, 0, 0xFFFF0000, false));  // BX is 0, whatever EBX's top half

    // DIV BL and DIV BH, 8-bit: AX.
    EXPECT_FALSE(faults({0xF6, 0xF3}, 0x00FF, 0, 1));
    EXPECT_TRUE(faults({0xF6, 0xF3}, 0x0100, 0, 1));
    EXPECT_FALSE(faults({0xF6, 0xF7}, 0x0100, 0, 0x0200));  // BH = 2
    EXPECT_TRUE(faults({0xF6, 0xF7}, 0x0100, 0, 0x00FF));   // BH = 0

    // IDIV BL: -128 fits, 128 does not.
    EXPECT_FALSE(faults({0xF6, 0xFB}, 0xFF80, 0, 1));
    EXPECT_TRUE(faults({0xF6, 0xFB}, 0x0080, 0, 1));

    // Not a division of a register: seen as faulting, so left to the processor.
    EXPECT_TRUE(faults({0xF7, 0x3E}, 1, 0, 1));
}

TEST(VdmVidRun, EndsARunBeforeADivision)
{
    VDM_LineCache   cache;
    const auto      code = code_of({0x99, 0xF7, 0xFB, 0xC3});  // CDQ; IDIV EBX; RET
    const VDM_Line &line = cache.get(0x6000, code.data(), true, true);

    EXPECT_EQ(line.count, 1);
    EXPECT_EQ(line.next, VDM_RunNext::divide);
}

TEST(VdmVidRun, GivesARepeatItsCountAndLeavesComparisonsToTheProcessor)
{
    EXPECT_EQ(decode({0xF3, 0xA5}).repeat, 32);               // REP MOVSD: ECX counts
    EXPECT_EQ(decode({0xF3, 0x67, 0xA5}).repeat, 16);         // with 16-bit addresses, CX
    EXPECT_EQ(decode({0xF3, 0xAA}, false).repeat, 16);        // REP STOSB in 16-bit code
    EXPECT_EQ(decode({0xA5}).repeat, 0);                      // MOVSD alone
    EXPECT_EQ(decode({0xF3, 0xA6}).next, VDM_RunNext::stop);  // REPE CMPSB
    EXPECT_EQ(decode({0xF2, 0xAE}).next, VDM_RunNext::stop);  // REPNE SCASB
    EXPECT_EQ(decode({0xA6}).next, VDM_RunNext::run);         // CMPSB alone

    // Quake's copy of a row: MOV ECX,EBX; REP MOVSD, the run's last instruction, two bytes in.
    VDM_LineCache   cache;
    const auto      code = code_of({0x89, 0xD9, 0xF3, 0xA5, 0x01, 0xC6});
    const VDM_Line &line = cache.get(0x7000, code.data(), true, true);

    EXPECT_EQ(line.count, 2);
    EXPECT_EQ(line.repeat, 32);
    EXPECT_EQ(line.last, 2);
}