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
 * @file vidrun.h
 * @brief When the emulated CPU, carrying out a native DPMI client's access to planar or chain-4 video memory, goes on
 *        with the client's next instructions (D382).
 *
 * The planes of the VGA's planar modes and mode 13h's chain-4 are reached only through DOSBox's page handlers, which
 * carry out the map mask, the latches and the write modes, so an access there faults and the emulated CPU carries it
 * out (D101, D375). A loop drawing a column or a span faults once a pixel; instead, the emulated CPU goes on with the
 * instructions that follow, for as long as they keep reaching video memory, so that the loop costs one fault. It runs
 * only instructions whose effect it gives exactly as the processor would, on the registers and memory both share:
 * anything that reaches the FPU, MMX or SSE, the segment registers, the flags register as a whole, a far transfer, an
 * interrupt, or the time stamp counter, or that can raise an exception, ends the run, and the client goes on
 * natively from it; a division of a register is carried out only when its operands are seen to raise no divide
 * error. IN, OUT, CLI and STI are carried out by the host between two runs, as when they fault natively. The
 * instructions are decoded a straight run at a time, up to a jump, a call or a return, which is kept for the next
 * pass of a loop while its code stays the same.
 */

#ifndef DOS64_VDM_VIDRUN_H
#define DOS64_VDM_VIDRUN_H

#include <cstdint>

/** What the emulated CPU does with the client's next instruction. */
enum class VDM_RunNext
{
    run,   ///< Carries it out.
    port,  ///< IN, OUT, CLI or STI, as the host carries them out when they fault natively, then goes on.
    stop,  ///< Ends the run: the client carries it out natively.
    /// DIV or IDIV of a register, carried out when VDM_DivideFaults() says it raises no divide error, else as stop.
    divide,
};

/**
 * What to do with the instruction at @p code, read as far as its prefixes, opcode and ModRM byte, at most 15 bytes.
 *
 * @param i486 whether the emulated CPU has the 486's instructions (BSWAP, CMPXCHG, XADD).
 */
VDM_RunNext VDM_ClassifyNext(const uint8_t *code, bool i486);

/** The client's next instruction, as the emulated CPU takes it. */
struct VDM_RunStep
{
    VDM_RunNext next   = VDM_RunNext::stop;
    uint8_t     length = 0;   ///< Its bytes, when it is to run.
    bool        last = true;  ///< It may leave the straight line: a jump, call or return, or a REP string instruction.
    uint8_t     repeat = 0;   ///< For a REP MOVS, STOS or LODS, its address size, 16 or 32: CX or ECX counts.
};

/**
 * What to do with the instruction at @p code and, for one to run, its length and whether it ends a straight run of
 * instructions, which the emulated CPU then carries out in one go.
 *
 * @param big whether the code segment is 32-bit, which sets the default operand and address sizes.
 */
VDM_RunStep VDM_DecodeNext(const uint8_t *code, bool big, bool i486);

/**
 * Whether the DIV or IDIV at @p code, of a register, raises a divide error with the registers @p regs (EAX, ECX, EDX,
 * EBX, ESP, EBP, ESI and EDI, in that order): when its divisor is 0, or its quotient does not fit.
 *
 * @param big whether the code segment is 32-bit, which sets the default operand size.
 */
bool VDM_DivideFaults(const uint8_t *code, bool big, const uint32_t (&regs)[8]);

/// The bytes of code a straight run of instructions decoded at once may take.
constexpr unsigned VDM_LINE_BYTES = 64;

/// The bytes of code to give VDM_LineCache::get(): a line's, and the longest instruction past them.
constexpr unsigned VDM_LINE_CODE = VDM_LINE_BYTES + 16;

/** A straight run of the client's instructions, as decoded once and carried out by the emulated CPU in one go. */
struct VDM_Line
{
    uint32_t    address = 0;      ///< Its linear address.
    bool        big     = false;  ///< Decoded as 32-bit code.
    bool        valid   = false;
    uint8_t     count   = 0;                 ///< The instructions to carry out; none when the first is not to run.
    uint8_t     length  = 0;                 ///< Their bytes.
    VDM_RunNext next    = VDM_RunNext::run;  ///< What the instruction after them is: run, if decoding merely stopped.
    uint8_t     repeat = 0;  ///< The last is a REP MOVS, STOS or LODS of this address size, 16 or 32: CX or ECX counts.
    uint8_t     last   = 0;  ///< Where the last instruction starts, from the run's address.
    uint8_t     bytes[VDM_LINE_BYTES] = {};  ///< Their code, compared each time, as code may change.
};

/**
 * The straight runs of instructions decoded lately, so that a loop is decoded once, not at each pass. A run is used
 * again only while the code at its address is still the same, byte for byte, as programs may change their code.
 */
class VDM_LineCache
{
public:
    /**
     * The straight run at linear address @p address, whose code, VDM_LINE_CODE bytes of it, is at @p code: the one
     * decoded before if the code is the same, or a new one.
     */
    const VDM_Line &get(uint32_t address, const uint8_t *code, bool big, bool i486);

    /** Forgets every run, as a new client starts. */
    void clear();

private:
    static constexpr unsigned entries = 512;

    VDM_Line lines_[entries];
};

/** The most steps the emulated CPU goes on without reaching video memory before the client goes on natively. */
constexpr uint32_t VDM_RUN_QUIET_STEPS = 256;

/**
 * Whether a run goes on: it ends once @p quiet steps of the emulated CPU in a row reached no video memory, the code
 * having left its drawing loop. A REP string instruction counts a step for each part the emulated CPU carries out.
 */
class VDM_RunBudget
{
public:
    explicit VDM_RunBudget(uint64_t accesses, uint32_t quiet = VDM_RUN_QUIET_STEPS) : quiet_(quiet), last_(accesses) {}

    /**
     * After @p count steps, with @p accesses video memory accesses counted so far: true while the run goes on. Steps
     * that reached video memory start the count again.
     */
    bool step(uint64_t accesses, uint32_t count = 1)
    {
        if(accesses != last_)
        {
            last_  = accesses;
            steps_ = 0;
            return true;
        }

        steps_ += count;
        return steps_ < quiet_;
    }

private:
    uint32_t quiet_;
    uint32_t steps_ = 0;
    uint64_t last_;
};

#endif  // DOS64_VDM_VIDRUN_H