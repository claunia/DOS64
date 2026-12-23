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
 * @file vidrun.cpp
 * @brief Which of a native DPMI client's instructions the emulated CPU carries out after an access to planar or
 *        chain-4 video memory (D382).
 */

#include "vidrun.h"

#include <cstring>

namespace
{
/** The ModRM byte's reg field, the operation of a group's opcode. */
unsigned reg_of(uint8_t modrm) { return (modrm >> 3) & 7; }

/** True for a ModRM byte naming a register, not memory. */
bool register_operand(uint8_t modrm) { return (modrm & 0xC0) == 0xC0; }

/** The two-byte opcodes 0F @p opcode, with ModRM byte @p modrm where they have one. */
VDM_RunNext classify_0f(uint8_t opcode, uint8_t modrm, bool i486)
{
    if(opcode >= 0x80 && opcode <= 0x9F) return VDM_RunNext::run;  // Jcc rel16/32, SETcc

    switch(opcode)
    {
        case 0xA3:  // BT
        case 0xA4:  // SHLD imm8
        case 0xA5:  // SHLD CL
        case 0xAB:  // BTS
        case 0xAC:  // SHRD imm8
        case 0xAD:  // SHRD CL
        case 0xAF:  // IMUL r,r/m
        case 0xB3:  // BTR
        case 0xB6:  // MOVZX
        case 0xB7:
        case 0xBB:  // BTC
        case 0xBC:  // BSF
        case 0xBD:  // BSR
        case 0xBE:  // MOVSX
        case 0xBF:
            return VDM_RunNext::run;
        case 0xBA:  // BT, BTS, BTR, BTC with an immediate; /0 to /3 are not instructions.
            return reg_of(modrm) >= 4 ? VDM_RunNext::run : VDM_RunNext::stop;
        case 0xB0:  // CMPXCHG
        case 0xB1:
        case 0xC0:  // XADD
        case 0xC1:
            return i486 ? VDM_RunNext::run : VDM_RunNext::stop;
        default:
            return i486 && opcode >= 0xC8 && opcode <= 0xCF ? VDM_RunNext::run : VDM_RunNext::stop;  // BSWAP
    }
}
}  // namespace

VDM_RunNext VDM_ClassifyNext(const uint8_t *code, bool i486)
{
    unsigned prefixes = 0, operand = 0;
    bool     repeat = false;

    for(; prefixes < 14; prefixes++)
    {
        const uint8_t byte = code[prefixes];

        if(byte == 0x66)
            operand++;
        else if(byte == 0xF2 || byte == 0xF3)
            repeat = true;
        else if(byte != 0x26 && byte != 0x2E && byte != 0x36 && byte != 0x3E && byte != 0x64 && byte != 0x65 &&
                byte != 0x67 && byte != 0xF0)
            break;
    }

    if(prefixes == 14) return VDM_RunNext::stop;

    const uint8_t opcode = code[prefixes];
    const uint8_t modrm  = code[prefixes + 1];

    // The forms the host carries out for a native client's fault, with no prefix but the operand size's.
    const bool port =
        (opcode >= 0xE4 && opcode <= 0xE7) || (opcode >= 0xEC && opcode <= 0xEF) || opcode == 0xFA || opcode == 0xFB;

    if(port) return prefixes == operand && operand <= 1 ? VDM_RunNext::port : VDM_RunNext::stop;

    if(opcode == 0x0F) return classify_0f(code[prefixes + 1], code[prefixes + 2], i486);

    // ADD, OR, ADC, SBB, AND, SUB, XOR and CMP in their six forms each; the others in those rows are PUSH and POP of
    // segment registers, prefixes, and the decimal adjustments.
    if(opcode < 0x40)
    {
        if((opcode & 7) < 6) return VDM_RunNext::run;

        return opcode == 0x27 || opcode == 0x2F || opcode == 0x37 || opcode == 0x3F ? VDM_RunNext::run
                                                                                    : VDM_RunNext::stop;
    }

    if(opcode < 0x62) return VDM_RunNext::run;                     // INC, DEC, PUSH, POP, PUSHA, POPA
    if(opcode >= 0x68 && opcode <= 0x6B) return VDM_RunNext::run;  // PUSH imm, IMUL imm
    if(opcode >= 0x70 && opcode <= 0x8B) return VDM_RunNext::run;  // Jcc, group 1, TEST, XCHG, MOV
    if(opcode >= 0x90 && opcode <= 0x99) return VDM_RunNext::run;  // XCHG, CBW, CWD
    // REP CMPS and REP SCAS run to their end whatever cycles the emulated CPU is given, and it would then go on with
    // the instruction after them unseen: they are left to the processor.
    if(repeat && (opcode == 0xA6 || opcode == 0xA7 || opcode == 0xAE || opcode == 0xAF)) return VDM_RunNext::stop;
    if(opcode >= 0x9E && opcode <= 0xBF) return VDM_RunNext::run;  // SAHF, LAHF, MOV moffs, strings, MOV imm

    switch(opcode)
    {
        case 0x8C:  // MOV r/m,Sreg: only six segment registers.
            return reg_of(modrm) <= 5 ? VDM_RunNext::run : VDM_RunNext::stop;
        case 0x8D:  // LEA: a register operand is an invalid opcode.
            return register_operand(modrm) ? VDM_RunNext::stop : VDM_RunNext::run;
        case 0x8F:  // POP r/m
            return reg_of(modrm) == 0 ? VDM_RunNext::run : VDM_RunNext::stop;
        case 0xC2:  // RET near
        case 0xC3:
        case 0xC8:  // ENTER
        case 0xC9:  // LEAVE
        case 0xD7:  // XLAT
        case 0xE0:  // LOOPNE, LOOPE, LOOP, JCXZ
        case 0xE1:
        case 0xE2:
        case 0xE3:
        case 0xE8:  // CALL near
        case 0xE9:  // JMP near
        case 0xEB:  // JMP short
        case 0xF5:  // CMC
        case 0xF8:  // CLC
        case 0xF9:  // STC
        case 0xFC:  // CLD
        case 0xFD:  // STD
            return VDM_RunNext::run;
        case 0xC6:  // MOV r/m,imm
        case 0xC7:
            return reg_of(modrm) == 0 ? VDM_RunNext::run : VDM_RunNext::stop;
        case 0xC0:  // Shifts and rotates by an immediate, 1 and CL; /6 is not documented.
        case 0xC1:
        case 0xD0:
        case 0xD1:
        case 0xD2:
        case 0xD3:
            return reg_of(modrm) != 6 ? VDM_RunNext::run : VDM_RunNext::stop;
        case 0xF6:  // TEST, NOT, NEG, MUL, IMUL; DIV and IDIV can raise a divide error, which is seen beforehand only
        case 0xF7:  // for a register's divisor.
        {
            const unsigned which = reg_of(modrm);

            if(which >= 6) return register_operand(modrm) ? VDM_RunNext::divide : VDM_RunNext::stop;

            return which != 1 ? VDM_RunNext::run : VDM_RunNext::stop;
        }
        case 0xFE:  // INC, DEC r/m8
            return reg_of(modrm) <= 1 ? VDM_RunNext::run : VDM_RunNext::stop;
        case 0xFF:  // INC, DEC, CALL near, JMP near, PUSH; the far forms change CS.
        {
            const unsigned which = reg_of(modrm);

            return which <= 2 || which == 4 || which == 6 ? VDM_RunNext::run : VDM_RunNext::stop;
        }
        default:
            return VDM_RunNext::stop;
    }
}

namespace
{
/** The bytes of the ModRM byte at @p modrm and what follows it, SIB and displacement, with 32-bit addresses or not. */
unsigned modrm_length(const uint8_t *modrm, bool address32)
{
    const unsigned mod = modrm[0] >> 6, rm = modrm[0] & 7;

    if(mod == 3) return 1;

    if(!address32) return mod == 1 ? 2 : mod == 2 || (mod == 0 && rm == 6) ? 3 : 1;

    unsigned length = 1;

    if(rm == 4)
    {
        length++;

        if(mod == 0 && (modrm[1] & 7) == 5) return length + 4;
    }
    else if(mod == 0 && rm == 5)
        return length + 4;

    return length + (mod == 1 ? 1 : mod == 2 ? 4 : 0);
}
}  // namespace

VDM_RunStep VDM_DecodeNext(const uint8_t *code, bool big, bool i486)
{
    VDM_RunStep step{VDM_ClassifyNext(code, i486), 0, true};

    if(step.next != VDM_RunNext::run && step.next != VDM_RunNext::divide) return step;

    unsigned prefixes  = 0;
    bool     operand32 = big, address32 = big, repeat = false;

    for(;; prefixes++)
    {
        const uint8_t byte = code[prefixes];

        if(byte == 0x66)
            operand32 = !big;
        else if(byte == 0x67)
            address32 = !big;
        else if(byte == 0xF2 || byte == 0xF3)
            repeat = true;
        else if(byte != 0x26 && byte != 0x2E && byte != 0x36 && byte != 0x3E && byte != 0x64 && byte != 0x65 &&
                byte != 0xF0)
            break;
    }

    const uint8_t *at     = code + prefixes;
    const uint8_t  opcode = at[0];
    const unsigned full   = operand32 ? 4 : 2;  // An immediate or displacement of the operand size.
    unsigned       length = 1;
    bool           last   = false;

    if(opcode == 0x0F)
    {
        const uint8_t second = at[1];

        length = 2;

        if(second >= 0x80 && second <= 0x8F)  // Jcc rel16/32
        {
            length += full;
            last = true;
        }
        else if(second < 0xC8)  // Everything else run has a ModRM byte; SHLD, SHRD and group 8 an immediate too.
            length += modrm_length(at + 2, address32) + (second == 0xA4 || second == 0xAC || second == 0xBA ? 1 : 0);
    }
    else if(opcode < 0x40)
    {
        const unsigned form = opcode & 7;

        length += form < 4 ? modrm_length(at + 1, address32) : form == 4 ? 1 : form == 5 ? full : 0;
    }
    else if(opcode < 0x62 || (opcode >= 0x90 && opcode <= 0x99) || opcode == 0x9E || opcode == 0x9F || opcode == 0xC9 ||
            opcode == 0xD7 || opcode == 0xF5 || opcode == 0xF8 || opcode == 0xF9 || opcode == 0xFC || opcode == 0xFD)
        length = 1;  // No operand bytes.
    else if((opcode >= 0xA4 && opcode <= 0xA7) || (opcode >= 0xAA && opcode <= 0xAF))
    {
        // A REP string instruction ends a straight run, and is given as many cycles as its count, all at once.
        last        = repeat;
        step.repeat = repeat ? (address32 ? 32 : 16) : 0;
    }
    else if(opcode >= 0x70 && opcode <= 0x7F)
    {
        length++;
        last = true;
    }
    else if(opcode >= 0xE0 && opcode <= 0xE3)
    {
        length++;
        last = true;
    }
    else if(opcode >= 0xA0 && opcode <= 0xA3)
        length += address32 ? 4 : 2;
    else if(opcode >= 0xB0 && opcode <= 0xB7)
        length++;
    else if(opcode >= 0xB8 && opcode <= 0xBF)
        length += full;
    else
        switch(opcode)
        {
            case 0x68:
            case 0xA9:
                length += full;
                break;
            case 0x6A:
            case 0xA8:
                length++;
                break;
            case 0x69:
            case 0x81:
            case 0xC7:
                length += modrm_length(at + 1, address32) + full;
                break;
            case 0x6B:
            case 0x80:
            case 0x82:
            case 0x83:
            case 0xC0:
            case 0xC1:
            case 0xC6:
                length += modrm_length(at + 1, address32) + 1;
                break;
            case 0xC2:
                length += 2;
                last = true;
                break;
            case 0xC3:
                last = true;
                break;
            case 0xC8:
                length += 3;
                break;
            case 0xE8:
            case 0xE9:
                length += full;
                last = true;
                break;
            case 0xEB:
                length++;
                last = true;
                break;
            case 0xF6:
            case 0xF7:
                length += modrm_length(at + 1, address32) + (reg_of(at[1]) == 0 ? (opcode == 0xF6 ? 1 : full) : 0);
                break;
            case 0xFF:
                length += modrm_length(at + 1, address32);
                last = reg_of(at[1]) == 2 || reg_of(at[1]) == 4;
                break;
            default:  // 84h to 8Fh, D0h to D3h and FEh: a ModRM byte.
                length += modrm_length(at + 1, address32);
                break;
        }

    step.length = static_cast<uint8_t>(prefixes + length);
    step.last   = last;
    return step;
}

const VDM_Line &VDM_LineCache::get(uint32_t address, const uint8_t *code, bool big, bool i486)
{
    VDM_Line &line = lines_[(address ^ (address >> 9)) % entries];

    if(line.valid && line.address == address && line.big == big && std::memcmp(line.bytes, code, line.length) == 0)
        return line;

    line         = VDM_Line{};
    line.address = address;
    line.big     = big;
    line.valid   = true;

    unsigned offset = 0;

    while(line.count < UINT8_MAX)
    {
        const VDM_RunStep step = VDM_DecodeNext(code + offset, big, i486);

        if(step.next != VDM_RunNext::run)
        {
            line.next = step.next;
            break;
        }

        // An instruction that does not fit ends the run before it, which the next one starts with.
        if(offset + step.length > VDM_LINE_BYTES) break;

        line.count++;
        line.last = static_cast<uint8_t>(offset);
        offset += step.length;

        if(step.last)
        {
            line.repeat = step.repeat;
            break;
        }
    }

    line.length = static_cast<uint8_t>(offset);
    std::memcpy(line.bytes, code, offset);
    return line;
}

void VDM_LineCache::clear()
{
    for(VDM_Line &line : lines_) line.valid = false;
}

bool VDM_DivideFaults(const uint8_t *code, bool big, const uint32_t (&regs)[8])
{
    unsigned prefixes  = 0;
    bool     operand32 = big;

    for(; prefixes < 14; prefixes++)
    {
        const uint8_t byte = code[prefixes];

        if(byte == 0x66)
            operand32 = !big;
        else if(byte != 0x26 && byte != 0x2E && byte != 0x36 && byte != 0x3E && byte != 0x64 && byte != 0x65 &&
                byte != 0x67 && byte != 0xF0 && byte != 0xF2 && byte != 0xF3)
            break;
    }

    const uint8_t  opcode = code[prefixes], modrm = code[prefixes + 1];
    const bool     is_signed = reg_of(modrm) == 7;
    const unsigned rm        = modrm & 7;

    if((opcode != 0xF6 && opcode != 0xF7) || reg_of(modrm) < 6 || !register_operand(modrm)) return true;

    // The dividend is twice the divisor's size: AX, DX:AX or EDX:EAX.
    unsigned bits;
    uint64_t divisor, dividend;

    if(opcode == 0xF6)
    {
        bits     = 8;
        divisor  = rm < 4 ? regs[rm] & 0xFF : (regs[rm - 4] >> 8) & 0xFF;  // AL to BL, then AH to BH
        dividend = regs[0] & 0xFFFF;
    }
    else if(!operand32)
    {
        bits     = 16;
        divisor  = regs[rm] & 0xFFFF;
        dividend = (uint64_t{regs[2] & 0xFFFF} << 16) | (regs[0] & 0xFFFF);
    }
    else
    {
        bits     = 32;
        divisor  = regs[rm];
        dividend = (uint64_t{regs[2]} << 32) | regs[0];
    }

    if(!divisor) return true;

    if(!is_signed) return (dividend / divisor) >> bits != 0;

    // Signed: both are sign-extended from their sizes, and the quotient must fit in the divisor's size.
    const auto extend = [](uint64_t value, unsigned width)
    {
        const uint64_t sign = uint64_t{1} << (width - 1);

        return width == 64 ? static_cast<int64_t>(value)
                           : static_cast<int64_t>((value & ((sign << 1) - 1)) ^ sign) - static_cast<int64_t>(sign);
    };
    const int64_t signed_dividend = extend(dividend, bits * 2), signed_divisor = extend(divisor, bits);

    // INT64_MIN / -1 does not fit in 64 bits either, which C leaves undefined: it faults.
    if(signed_dividend == INT64_MIN && signed_divisor == -1) return true;

    const int64_t quotient = signed_dividend / signed_divisor;
    const int64_t limit    = int64_t{1} << (bits - 1);

    return quotient < -limit || quotient >= limit;
}