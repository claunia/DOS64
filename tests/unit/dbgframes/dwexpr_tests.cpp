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
 * @file dwexpr_tests.cpp
 * @brief Tests of DEBUG's DWARF expressions: every operation, the locations they give, reading and writing objects
 *        in pieces, the frame base, and DWARF 4 and 5 location lists.
 */

#include <cstring>
#include <map>
#include <vector>

#include <gtest/gtest.h>

#include "dwexpr.h"

namespace
{

// A program for expressions to look at: bytes of memory, registers by DWARF number, and what the callbacks give.
struct Machine
{
    std::map<uint64_t, uint8_t> memory;
    uint8_t                     regs[67][16] = {};
    bool                        known[67]    = {};
    uint64_t                    frame_base   = 0x7000;
    uint64_t                    cfa          = 0x8000;
    std::vector<uint64_t>       addresses{0x140001000, 0x140002000, 0x140003000, 0x10};
    std::vector<uint8_t>        called;

    void set_reg(unsigned reg, uint64_t value)
    {
        memcpy(regs[reg], &value, 8);
        known[reg] = true;
    }

    uint64_t reg(unsigned reg) const
    {
        uint64_t value;
        memcpy(&value, regs[reg], 8);
        return value;
    }

    void put(uint64_t address, uint64_t value, unsigned size = 8)
    {
        for(unsigned i = 0; i < size; i++) memory[address + i] = (uint8_t)(value >> (8 * i));
    }

    uint64_t get(uint64_t address, unsigned size = 8)
    {
        uint64_t value = 0;
        for(unsigned i = 0; i < size; i++) value |= (uint64_t)memory[address + i] << (8 * i);
        return value;
    }
};

bool read_memory(void *user, uint64_t address, void *buffer, size_t size)
{
    auto *m = static_cast<Machine *>(user);
    for(size_t i = 0; i < size; i++)
    {
        auto it = m->memory.find(address + i);
        if(it == m->memory.end()) return false;
        static_cast<uint8_t *>(buffer)[i] = it->second;
    }
    return true;
}

bool write_memory(void *user, uint64_t address, const void *buffer, size_t size)
{
    auto *m = static_cast<Machine *>(user);
    for(size_t i = 0; i < size; i++) m->memory[address + i] = static_cast<const uint8_t *>(buffer)[i];
    return true;
}

bool read_register(void *user, unsigned reg, void *buffer, size_t size)
{
    auto *m = static_cast<Machine *>(user);
    if(reg >= 67 || !m->known[reg] || size > 16) return false;
    memcpy(buffer, m->regs[reg], size);
    return true;
}

bool write_register(void *user, unsigned reg, const void *buffer, size_t size)
{
    auto *m = static_cast<Machine *>(user);
    if(reg >= 67 || size > 16) return false;
    memcpy(m->regs[reg], buffer, size);
    return true;
}

bool frame_base(void *user, uint64_t *value)
{
    *value = static_cast<Machine *>(user)->frame_base;
    return true;
}

bool call_frame_cfa(void *user, uint64_t *value)
{
    *value = static_cast<Machine *>(user)->cfa;
    return true;
}

bool debug_addr(void *user, uint64_t index, uint64_t *value)
{
    auto *m = static_cast<Machine *>(user);
    if(index >= m->addresses.size()) return false;
    *value = m->addresses[index];
    return true;
}

bool tls_address(void *, uint64_t offset, uint64_t *address)
{
    *address = 0x500000 + offset;
    return true;
}

bool object_address(void *, uint64_t *address)
{
    *address = 0x9000;
    return true;
}

// DIE 0x30 is int (4, signed), 0x38 unsigned char, 0x40 double, 0x48 float, 0x50 long (8, signed).
bool base_type(void *, uint64_t die, dwexpr_type *type)
{
    switch(die)
    {
        case 0x30:
            *type = {DW_ATE_SIGNED, 4};
            return true;
        case 0x38:
            *type = {DW_ATE_UNSIGNED_CHAR, 1};
            return true;
        case 0x40:
            *type = {DW_ATE_FLOAT, 8};
            return true;
        case 0x48:
            *type = {DW_ATE_FLOAT, 4};
            return true;
        case 0x50:
            *type = {DW_ATE_SIGNED, 8};
            return true;
        default:
            return false;
    }
}

bool die_location(void *user, uint64_t die, bool unit_relative, const uint8_t **expr, size_t *size)
{
    auto *m = static_cast<Machine *>(user);
    if(die != (unit_relative ? 0x1234u : 0x5678u)) return false;
    *expr = m->called.data();
    *size = m->called.size();
    return true;
}

class DwexprTest : public ::testing::Test
{
protected:
    Machine        m;
    dwexpr_context ctx{};

    void SetUp() override
    {
        ctx.user           = &m;
        ctx.address_size   = 8;
        ctx.offset_size    = 4;
        ctx.version        = 5;
        ctx.read_memory    = read_memory;
        ctx.write_memory   = write_memory;
        ctx.read_register  = read_register;
        ctx.write_register = write_register;
        ctx.frame_base     = frame_base;
        ctx.call_frame_cfa = call_frame_cfa;
        ctx.debug_addr     = debug_addr;
        ctx.tls_address    = tls_address;
        ctx.object_address = object_address;
        ctx.base_type      = base_type;
        ctx.die_location   = die_location;
    }

    dwexpr_status eval(const std::vector<uint8_t> &expr, dwloc *loc, std::vector<uint64_t> initial = {})
    { return dwexpr_evaluate(&ctx, expr.data(), expr.size(), initial.data(), initial.size(), loc); }

    // The value an expression leaves on its stack, through DW_OP_stack_value.
    uint64_t value(std::vector<uint8_t> expr)
    {
        dwloc loc;
        expr.push_back(0x9F);
        EXPECT_EQ(eval(expr, &loc), DWEXPR_OK);
        EXPECT_EQ(loc.count, 1u);
        EXPECT_EQ(loc.pieces[0].kind, DWLOC_VALUE);
        return loc.pieces[0].value;
    }

    dwexpr_status status(const std::vector<uint8_t> &expr)
    {
        dwloc loc;
        return eval(expr, &loc);
    }
};

TEST_F(DwexprTest, Literals)
{
    EXPECT_EQ(value({0x30}), 0u);
    EXPECT_EQ(value({0x4F}), 31u);
    EXPECT_EQ(value({0x08, 0xFF}), 0xFFu);
    EXPECT_EQ(value({0x09, 0xFF}), ~0ull);
    EXPECT_EQ(value({0x0A, 0x34, 0x12}), 0x1234u);
    EXPECT_EQ(value({0x0B, 0x00, 0x80}), (uint64_t)-32768);
    EXPECT_EQ(value({0x0C, 0x78, 0x56, 0x34, 0x12}), 0x12345678u);
    EXPECT_EQ(value({0x0D, 0xFE, 0xFF, 0xFF, 0xFF}), (uint64_t)-2);
    EXPECT_EQ(value({0x0E, 1, 2, 3, 4, 5, 6, 7, 8}), 0x0807060504030201u);
    EXPECT_EQ(value({0x0F, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}), ~0ull);
    EXPECT_EQ(value({0x10, 0xE5, 0x8E, 0x26}), 624485u);
    EXPECT_EQ(value({0x11, 0xC0, 0xBB, 0x78}), (uint64_t)-123456);
}

TEST_F(DwexprTest, AddressesAreMovedWithTheImage)
{
    ctx.bias = 0x10000;
    EXPECT_EQ(value({0x03, 0x00, 0x10, 0x00, 0x40, 0x01, 0, 0, 0}), 0x140011000u);
    EXPECT_EQ(value({0xA1, 0x01}), 0x140012000u);  // DW_OP_addrx 1
    EXPECT_EQ(value({0xA2, 0x03}), 0x10u);         // DW_OP_constx 3: not moved
    EXPECT_EQ(value({0xFB, 0x00}), 0x140011000u);  // DW_OP_GNU_addr_index
    EXPECT_EQ(status({0xA1, 0x09}), DWEXPR_UNSUPPORTED);
    ctx.debug_addr = nullptr;
    EXPECT_EQ(status({0xA1, 0x00}), DWEXPR_UNSUPPORTED);
}

TEST_F(DwexprTest, StackOperations)
{
    EXPECT_EQ(value({0x31, 0x12, 0x22}), 2u);                    // dup plus
    EXPECT_EQ(value({0x31, 0x32, 0x13}), 1u);                    // drop
    EXPECT_EQ(value({0x31, 0x32, 0x14}), 1u);                    // over
    EXPECT_EQ(value({0x31, 0x32, 0x33, 0x15, 0x02}), 1u);        // pick 2
    EXPECT_EQ(value({0x31, 0x32, 0x16}), 1u);                    // swap
    EXPECT_EQ(value({0x31, 0x32, 0x33, 0x17}), 2u);              // rot: 3 1 2, top 2
    EXPECT_EQ(value({0x31, 0x32, 0x33, 0x17, 0x13}), 1u);        // then 1
    EXPECT_EQ(value({0x31, 0x32, 0x33, 0x17, 0x13, 0x13}), 3u);  // then 3
    EXPECT_EQ(status({0x13}), DWEXPR_STACK);
    EXPECT_EQ(status({0x31, 0x14}), DWEXPR_STACK);
    EXPECT_EQ(status({0x31, 0x15, 0x01}), DWEXPR_STACK);
    EXPECT_EQ(status({0x31, 0x32, 0x17}), DWEXPR_STACK);
    std::vector<uint8_t> deep(DWEXPR_STACK_MAX + 1, 0x30);
    EXPECT_EQ(status(deep), DWEXPR_STACK);
}

TEST_F(DwexprTest, Arithmetic)
{
    EXPECT_EQ(value({0x09, 0xF9, 0x19}), 7u);                  // abs -7
    EXPECT_EQ(value({0x3C, 0x35, 0x1A}), 4u);                  // 12 and 5
    EXPECT_EQ(value({0x09, 0xF9, 0x32, 0x1B}), (uint64_t)-3);  // -7 div 2, signed
    EXPECT_EQ(value({0x37, 0x39, 0x1C}), (uint64_t)-2);        // 7 minus 9
    EXPECT_EQ(value({0x37, 0x33, 0x1D}), 1u);                  // 7 mod 3
    EXPECT_EQ(value({0x09, 0xFF, 0x32, 0x1D}), 1u);            // generic mod is unsigned
    EXPECT_EQ(value({0x37, 0x36, 0x1E}), 42u);
    EXPECT_EQ(value({0x37, 0x1F}), (uint64_t)-7);
    EXPECT_EQ(value({0x30, 0x20}), ~0ull);
    EXPECT_EQ(value({0x3C, 0x33, 0x21}), 15u);
    EXPECT_EQ(value({0x3C, 0x23, 0x80, 0x01}), 140u);  // plus_uconst 128
    EXPECT_EQ(value({0x31, 0x08, 63, 0x24}), 1ull << 63);
    EXPECT_EQ(value({0x09, 0x80, 0x34, 0x25}), 0x0FFFFFFFFFFFFFF8u);  // shr is logical
    EXPECT_EQ(value({0x09, 0x80, 0x34, 0x26}), (uint64_t)-8);         // shra is not
    EXPECT_EQ(value({0x3C, 0x3A, 0x27}), 6u);
    EXPECT_EQ(status({0x31, 0x30, 0x1B}), DWEXPR_DIVIDE);
    EXPECT_EQ(status({0x31, 0x30, 0x1D}), DWEXPR_DIVIDE);
}

TEST_F(DwexprTest, ComparisonsAreSigned)
{
    EXPECT_EQ(value({0x33, 0x33, 0x29}), 1u);
    EXPECT_EQ(value({0x33, 0x34, 0x2E}), 1u);
    EXPECT_EQ(value({0x09, 0xFF, 0x31, 0x2D}), 1u);  // -1 lt 1
    EXPECT_EQ(value({0x09, 0xFF, 0x31, 0x2B}), 0u);  // -1 gt 1
    EXPECT_EQ(value({0x33, 0x33, 0x2A}), 1u);
    EXPECT_EQ(value({0x33, 0x33, 0x2C}), 1u);
}

TEST_F(DwexprTest, AddressSizeFour)
{
    ctx.address_size = 4;
    EXPECT_EQ(value({0x09, 0xFF}), 0xFFFFFFFFu);
    EXPECT_EQ(value({0x0C, 0xFF, 0xFF, 0xFF, 0xFF, 0x23, 0x02}), 1u);  // wraps
    EXPECT_EQ(value({0x09, 0xFF, 0x31, 0x2D}), 1u);
    EXPECT_EQ(value({0x03, 0x78, 0x56, 0x34, 0x12}), 0x12345678u);
}

TEST_F(DwexprTest, Branches)
{
    // Sum 1 to 10: a loop with bra and skip. Stack: counter, sum.
    std::vector<uint8_t> loop = {
        0x3A,              // lit10 (counter)
        0x30,              // lit0 (sum)
        0x14,              // over: counter sum counter        <- offset 2
        0x28, 0x03, 0x00,  // bra +3 when counter != 0
        0x2F, 0x09, 0x00,  // skip +9 to the end
        0x14,              // over
        0x22,              // plus: counter sum+counter
        0x16,              // swap
        0x31, 0x1C,        // lit1 minus
        0x16,              // swap: counter-1 sum
        0x2F, 0xF0, 0xFF,  // skip -16 to offset 2
    };
    EXPECT_EQ(value(loop), 55u);
    EXPECT_EQ(status({0x2F, 0x10, 0x00}), DWEXPR_MALFORMED);
    EXPECT_EQ(status({0x2F, 0xFD, 0xFF}), DWEXPR_LIMIT);  // skips to itself
}

TEST_F(DwexprTest, Registers)
{
    m.set_reg(DW_X86_RBP, 0x7FF0);
    m.set_reg(20, 0x4000);
    dwloc loc;
    ASSERT_EQ(eval({0x56}, &loc), DWEXPR_OK);
    EXPECT_EQ(loc.count, 1u);
    EXPECT_EQ(loc.pieces[0].kind, DWLOC_REGISTER);
    EXPECT_EQ(loc.pieces[0].value, 6u);
    EXPECT_EQ(loc.pieces[0].bit_size, 0u);
}

TEST_F(DwexprTest, RegisterLocations)
{
    dwloc loc;
    ASSERT_EQ(eval({0x90, 0x21}, &loc), DWEXPR_OK);
    EXPECT_EQ(loc.pieces[0].kind, DWLOC_REGISTER);
    EXPECT_EQ(loc.pieces[0].value, 33u);
    m.set_reg(DW_X86_RBP, 0x7FF0);
    m.set_reg(20, 0x4000);
    EXPECT_EQ(value({0x76, 0x70}), 0x7FE0u);            // breg6 -16
    EXPECT_EQ(value({0x92, 0x14, 0x08}), 0x4008u);      // bregx 20 +8
    EXPECT_EQ(status({0x71, 0x00}), DWEXPR_REGISTER);   // RDX is not known
    EXPECT_EQ(status({0x56, 0x31}), DWEXPR_MALFORMED);  // a register is a location; nothing may follow
}

TEST_F(DwexprTest, FrameBaseAndCfa)
{
    EXPECT_EQ(value({0x91, 0x68}), 0x6FE8u);  // fbreg -24
    EXPECT_EQ(value({0x9C}), 0x8000u);
    dwloc loc;
    ASSERT_EQ(eval({0x91, 0x10}, &loc), DWEXPR_OK);
    EXPECT_EQ(loc.pieces[0].kind, DWLOC_MEMORY);
    EXPECT_EQ(loc.pieces[0].value, 0x7010u);

    uint64_t base;
    m.set_reg(DW_X86_RBP, 0x7FF0);
    const uint8_t reg6[] = {0x56}, cfa[] = {0x9C}, breg[] = {0x77, 0x10};
    ASSERT_EQ(dwexpr_frame_base(&ctx, reg6, 1, &base), DWEXPR_OK);
    EXPECT_EQ(base, 0x7FF0u);
    ASSERT_EQ(dwexpr_frame_base(&ctx, cfa, 1, &base), DWEXPR_OK);
    EXPECT_EQ(base, 0x8000u);
    EXPECT_EQ(dwexpr_frame_base(&ctx, breg, 2, &base), DWEXPR_REGISTER);
    ctx.frame_base = nullptr;
    EXPECT_EQ(status({0x91, 0x00}), DWEXPR_UNSUPPORTED);
}

TEST_F(DwexprTest, Dereferencing)
{
    m.put(0x2000, 0x1122334455667788);
    EXPECT_EQ(value({0x0A, 0x00, 0x20, 0x06}), 0x1122334455667788u);
    EXPECT_EQ(value({0x0A, 0x00, 0x20, 0x94, 0x02}), 0x7788u);
    EXPECT_EQ(value({0x0A, 0x02, 0x20, 0x94, 0x01}), 0x66u);
    EXPECT_EQ(status({0x0A, 0x00, 0x30, 0x06}), DWEXPR_MEMORY);
    EXPECT_EQ(status({0x0A, 0x00, 0x20, 0x94, 0x09}), DWEXPR_MALFORMED);
    EXPECT_EQ(status({0x31, 0x31, 0x18}), DWEXPR_UNSUPPORTED);  // xderef
}

TEST_F(DwexprTest, InitialStackAndObjectAddress)
{
    dwloc loc;
    ASSERT_EQ(eval({0x23, 0x10}, &loc, {0x9000}), DWEXPR_OK);  // a member at +16
    EXPECT_EQ(loc.pieces[0].kind, DWLOC_MEMORY);
    EXPECT_EQ(loc.pieces[0].value, 0x9010u);
    EXPECT_EQ(value({0x97, 0x23, 0x04}), 0x9004u);
    uint64_t       v;
    const uint8_t  expr[]    = {0x22};
    const uint64_t initial[] = {3, 4};
    ASSERT_EQ(dwexpr_value(&ctx, expr, 1, initial, 2, &v), DWEXPR_OK);
    EXPECT_EQ(v, 7u);
}

TEST_F(DwexprTest, ImplicitLocations)
{
    dwloc loc;
    ASSERT_EQ(eval({}, &loc), DWEXPR_OK);
    EXPECT_EQ(loc.count, 1u);
    EXPECT_EQ(loc.pieces[0].kind, DWLOC_EMPTY);

    std::vector<uint8_t> implicit = {0x9E, 0x04, 0xDE, 0xAD, 0xBE, 0xEF};
    ASSERT_EQ(eval(implicit, &loc), DWEXPR_OK);
    EXPECT_EQ(loc.pieces[0].kind, DWLOC_IMPLICIT);
    ASSERT_EQ(loc.pieces[0].size, 4u);
    EXPECT_EQ(loc.pieces[0].bytes[0], 0xDE);
    uint32_t word;
    ASSERT_EQ(dwloc_read(&ctx, &loc, &word, 4), DWEXPR_OK);
    EXPECT_EQ(word, 0xEFBEADDEu);
    EXPECT_EQ(dwloc_write(&ctx, &loc, &word, 4), DWEXPR_UNAVAILABLE);

    ASSERT_EQ(eval({0xA0, 0x78, 0x56, 0x34, 0x12, 0x08}, &loc), DWEXPR_OK);
    EXPECT_EQ(loc.pieces[0].kind, DWLOC_IMPLICIT_POINTER);
    EXPECT_EQ(loc.pieces[0].value, 0x12345678u);
    EXPECT_EQ(loc.pieces[0].offset, 8);
    ctx.version = 2;  // DWARF 2's reference was address-sized
    ASSERT_EQ(eval({0xF2, 1, 0, 0, 0, 0, 0, 0, 0, 0x00}, &loc), DWEXPR_OK);
    EXPECT_EQ(loc.pieces[0].value, 1u);
}

TEST_F(DwexprTest, EntryValuesAreUnavailable)
{
    dwloc loc;
    // DW_OP_entry_value(DW_OP_reg5) DW_OP_stack_value
    ASSERT_EQ(eval({0xA3, 0x01, 0x55, 0x9F}, &loc), DWEXPR_OK);
    EXPECT_EQ(loc.pieces[0].kind, DWLOC_UNAVAILABLE);
    // In pieces, only the entry value's piece is: reg3 piece 4, entry_value(reg4) plus_uconst 1 stack_value piece 4.
    m.set_reg(DW_X86_RBX, 0xAABBCCDD);
    ASSERT_EQ(eval({0x53, 0x93, 0x04, 0xA3, 0x01, 0x54, 0x23, 0x01, 0x9F, 0x93, 0x04}, &loc), DWEXPR_OK);
    ASSERT_EQ(loc.count, 2u);
    EXPECT_EQ(loc.pieces[0].kind, DWLOC_REGISTER);
    EXPECT_EQ(loc.pieces[1].kind, DWLOC_UNAVAILABLE);
    uint64_t v;
    EXPECT_EQ(dwloc_read(&ctx, &loc, &v, 8), DWEXPR_UNAVAILABLE);
    EXPECT_EQ(dwloc_read(&ctx, &loc, &v, 4), DWEXPR_OK);
    EXPECT_EQ(v & 0xFFFFFFFF, 0xAABBCCDDu);
    // GDB's form too.
    ASSERT_EQ(eval({0xF3, 0x01, 0x55, 0x9F}, &loc), DWEXPR_OK);
    EXPECT_EQ(loc.pieces[0].kind, DWLOC_UNAVAILABLE);
}

TEST_F(DwexprTest, Pieces)
{
    // A 16-byte structure: 8 bytes in RAX, 4 in memory at 0x2000, 4 as a value 0x55.
    m.set_reg(DW_X86_RAX, 0x0123456789ABCDEF);
    m.put(0x2000, 0xCAFEBABE, 4);
    dwloc loc;
    ASSERT_EQ(eval({0x50, 0x93, 0x08, 0x0A, 0x00, 0x20, 0x93, 0x04, 0x08, 0x55, 0x9F, 0x93, 0x04}, &loc), DWEXPR_OK);
    ASSERT_EQ(loc.count, 3u);
    EXPECT_EQ(loc.pieces[0].kind, DWLOC_REGISTER);
    EXPECT_EQ(loc.pieces[0].bit_size, 64u);
    EXPECT_EQ(loc.pieces[1].kind, DWLOC_MEMORY);
    EXPECT_EQ(loc.pieces[1].value, 0x2000u);
    EXPECT_EQ(loc.pieces[2].kind, DWLOC_VALUE);
    uint8_t object[16];
    ASSERT_EQ(dwloc_read(&ctx, &loc, object, 16), DWEXPR_OK);
    uint64_t lo, hi;
    memcpy(&lo, object, 8);
    memcpy(&hi, object + 8, 8);
    EXPECT_EQ(lo, 0x0123456789ABCDEFu);
    EXPECT_EQ(hi, 0x00000055CAFEBABEu);

    // Written back: the register and the memory change, the value cannot.
    lo = 0x1111111111111111;
    hi = 0x22222222;
    memcpy(object, &lo, 8);
    memcpy(object + 8, &hi, 8);
    EXPECT_EQ(dwloc_write(&ctx, &loc, object, 12), DWEXPR_OK);
    EXPECT_EQ(m.reg(DW_X86_RAX), 0x1111111111111111u);
    EXPECT_EQ(m.get(0x2000, 4), 0x22222222u);
    EXPECT_EQ(dwloc_write(&ctx, &loc, object, 16), DWEXPR_UNAVAILABLE);

    // A location after the last piece has no size.
    EXPECT_EQ(status({0x50, 0x93, 0x08, 0x51}), DWEXPR_MALFORMED);
    // An empty piece: optimized out.
    ASSERT_EQ(eval({0x93, 0x04, 0x51, 0x93, 0x04}, &loc), DWEXPR_OK);
    EXPECT_EQ(loc.pieces[0].kind, DWLOC_EMPTY);
    EXPECT_EQ(loc.pieces[1].kind, DWLOC_REGISTER);
}

TEST_F(DwexprTest, BitPieces)
{
    // Bits 0-3 from bits 4-7 of RCX, bits 4-11 from memory at 0x3000 from bit 2, bits 12-15 from a value.
    m.set_reg(DW_X86_RCX, 0xA0);
    m.put(0x3000, 0x3FC, 2);  // bits 2-9 set
    dwloc loc;
    ASSERT_EQ(eval({0x52, 0x9D, 0x04, 0x04, 0x0A, 0x00, 0x30, 0x9D, 0x08, 0x02, 0x36, 0x9F, 0x9D, 0x04, 0x00}, &loc),
              DWEXPR_OK);
    ASSERT_EQ(loc.count, 3u);
    EXPECT_EQ(loc.pieces[0].bit_offset, 4u);
    uint16_t v;
    ASSERT_EQ(dwloc_read(&ctx, &loc, &v, 2), DWEXPR_OK);
    EXPECT_EQ(v, 0x6FFAu);

    v = 0x0005;  // bits 0-3 = 5 into RCX's bits 4-7; bits 4-11 = 0 into memory bits 2-9
    ASSERT_EQ(dwloc_write(&ctx, &loc, &v, 1), DWEXPR_OK);
    EXPECT_EQ(m.reg(DW_X86_RCX), 0x50u);
    EXPECT_EQ(m.get(0x3000, 2), 0x3C0u);  // bits 6-9 kept, 2-5 cleared
}

TEST_F(DwexprTest, VectorRegisters)
{
    uint8_t xmm[16];
    for(int i = 0; i < 16; i++) xmm[i] = (uint8_t)(i + 1);
    memcpy(m.regs[DW_X86_XMM0 + 1], xmm, 16);
    m.known[DW_X86_XMM0 + 1] = true;
    dwloc loc;
    ASSERT_EQ(eval({0x90, 18}, &loc), DWEXPR_OK);
    uint8_t out[16];
    ASSERT_EQ(dwloc_read(&ctx, &loc, out, 16), DWEXPR_OK);
    EXPECT_EQ(memcmp(out, xmm, 16), 0);
    double d = 2.5;
    ASSERT_EQ(dwloc_write(&ctx, &loc, &d, 8), DWEXPR_OK);
    EXPECT_EQ(memcmp(m.regs[18], &d, 8), 0);
    EXPECT_EQ(m.regs[18][8], 9);  // the high half kept
}

TEST_F(DwexprTest, LargeMemoryObjects)
{
    for(unsigned i = 0; i < 300; i++) m.memory[0x4000 + i] = (uint8_t)i;
    dwloc loc;
    ASSERT_EQ(eval({0x0A, 0x00, 0x40}, &loc), DWEXPR_OK);
    std::vector<uint8_t> out(300);
    ASSERT_EQ(dwloc_read(&ctx, &loc, out.data(), out.size()), DWEXPR_OK);
    for(unsigned i = 0; i < 300; i++) ASSERT_EQ(out[i], (uint8_t)i);
}

TEST_F(DwexprTest, TypedOperations)
{
    // const_type int -1, convert to long: sign extended.
    EXPECT_EQ(value({0xA4, 0x30, 0x04, 0xFF, 0xFF, 0xFF, 0xFF, 0xA8, 0x50}), ~0ull);
    // const_type unsigned char 0xFF, convert to long: not.
    EXPECT_EQ(value({0xA4, 0x38, 0x01, 0xFF, 0xA8, 0x50}), 0xFFu);
    // int -7 div int 2 in its type.
    EXPECT_EQ(value({0xA4, 0x30, 0x04, 0xF9, 0xFF, 0xFF, 0xFF, 0xA4, 0x30, 0x04, 0x02, 0, 0, 0, 0x1B}), 0xFFFFFFFDu);
    // regval_type: the low 4 bytes of RSI as int; deref_type: 1 byte as unsigned char.
    m.set_reg(DW_X86_RSI, 0x1234567880000000);
    EXPECT_EQ(value({0xA5, 0x04, 0x30, 0xA8, 0x50}), 0xFFFFFFFF80000000u);
    m.put(0x2000, 0x9A, 1);
    EXPECT_EQ(value({0x0A, 0x00, 0x20, 0xA6, 0x01, 0x38}), 0x9Au);
    // An integer converted to double, multiplied, and back to the generic type.
    EXPECT_EQ(value({0x35, 0xA8, 0x40, 0x34, 0xA8, 0x40, 0x1E, 0xA8, 0x00}), 20u);
    // A float reinterpreted as its bits.
    EXPECT_EQ(value({0x31, 0xA8, 0x48, 0xA9, 0x30, 0xA8, 0x00}), 0x3F800000u);
    EXPECT_EQ(status({0xA4, 0x99, 0x01, 0x00}), DWEXPR_UNSUPPORTED);  // no such type
}

TEST_F(DwexprTest, CallsAndThreadLocals)
{
    m.called = {0x23, 0x05};                                          // plus_uconst 5
    EXPECT_EQ(value({0x31, 0x98, 0x34, 0x12}), 6u);                   // call2 0x1234
    EXPECT_EQ(value({0x31, 0x99, 0x34, 0x12, 0x00, 0x00}), 6u);       // call4
    EXPECT_EQ(value({0x31, 0x9A, 0x78, 0x56, 0x00, 0x00}), 6u);       // call_ref, section relative
    EXPECT_EQ(status({0x31, 0x98, 0x00, 0x00}), DWEXPR_UNSUPPORTED);  // no such DIE
    m.called = {0x98, 0x34, 0x12};                                    // calls itself
    EXPECT_EQ(status({0x98, 0x34, 0x12}), DWEXPR_LIMIT);

    EXPECT_EQ(value({0x38, 0x9B}), 0x500008u);
    EXPECT_EQ(value({0x38, 0xE0}), 0x500008u);
}

TEST_F(DwexprTest, MalformedExpressions)
{
    EXPECT_EQ(status({0x0C, 0x01}), DWEXPR_MALFORMED);
    EXPECT_EQ(status({0x10, 0x80}), DWEXPR_MALFORMED);
    EXPECT_EQ(status({0x01}), DWEXPR_MALFORMED);
    EXPECT_EQ(status({0x9E, 0x08, 0x01}), DWEXPR_MALFORMED);
    EXPECT_EQ(status({0x9F}), DWEXPR_STACK);
    EXPECT_EQ(value({0x96, 0x31, 0xF0}), 1u);  // nop and GNU_uninit do nothing
}

class LoclistTest : public ::testing::Test
{
protected:
    Machine              m;
    dwloclist_context    ctx{};
    std::vector<uint8_t> data;

    void SetUp() override
    {
        ctx.address_size = 8;
        ctx.user         = &m;
        ctx.debug_addr   = debug_addr;
    }

    void address(uint64_t a, unsigned size = 8)
    {
        for(unsigned i = 0; i < size; i++) data.push_back((uint8_t)(a >> (8 * i)));
    }

    void uleb(uint64_t v)
    {
        do
        {
            uint8_t b = v & 0x7F;
            v >>= 7;
            data.push_back(b | (v ? 0x80 : 0));
        } while(v);
    }

    void attach()
    {
        ctx.data = data.data();
        ctx.size = data.size();
    }

    // The first byte of the expression found at pc, or -1 when none holds.
    int find(uint64_t offset, uint64_t pc)
    {
        const uint8_t *expr;
        size_t         size;
        dwexpr_status  s = dwloclist_find(&ctx, offset, pc, &expr, &size);
        if(s == DWEXPR_UNAVAILABLE) return -1;
        EXPECT_EQ(s, DWEXPR_OK);
        return s == DWEXPR_OK && size ? expr[0] : -2;
    }
};

TEST_F(LoclistTest, Dwarf4)
{
    ctx.version = 4;
    ctx.base    = 0x140001000;
    // [0x10, 0x20) reg0; base selection 0x140005000; [0x0, 0x8) reg1; end.
    address(0x10);
    address(0x20);
    data.insert(data.end(), {0x01, 0x00, 0x50});
    address(~0ull);
    address(0x140005000);
    address(0x0);
    address(0x8);
    data.insert(data.end(), {0x01, 0x00, 0x51});
    address(0);
    address(0);
    attach();
    EXPECT_EQ(find(0, 0x140001010), 0x50);
    EXPECT_EQ(find(0, 0x14000101F), 0x50);
    EXPECT_EQ(find(0, 0x140001020), -1);
    EXPECT_EQ(find(0, 0x140005004), 0x51);
    EXPECT_EQ(find(0, 0x140001004), -1);

    ctx.bias = 0x100000;  // the image moved
    EXPECT_EQ(find(0, 0x140101010), 0x50);
    EXPECT_EQ(find(0, 0x140105004), 0x51);

    // Walking it: two entries, then the end.
    uint64_t          offset = 0;
    dwloclist_entry   entry;
    bool              done;
    dwloclist_context walk = ctx;
    ASSERT_EQ(dwloclist_next(&walk, &offset, &entry, &done), DWEXPR_OK);
    EXPECT_FALSE(done);
    EXPECT_EQ(entry.begin, 0x140101010u);
    EXPECT_EQ(entry.end, 0x140101020u);
    ASSERT_EQ(dwloclist_next(&walk, &offset, &entry, &done), DWEXPR_OK);
    EXPECT_EQ(entry.begin, 0x140105000u);
    ASSERT_EQ(dwloclist_next(&walk, &offset, &entry, &done), DWEXPR_OK);
    EXPECT_TRUE(done);
    EXPECT_EQ(offset, data.size());
}

TEST_F(LoclistTest, Dwarf4AddressSizeFour)
{
    ctx.version      = 4;
    ctx.address_size = 4;
    address(0xFFFFFFFF, 4);
    address(0x1000, 4);
    address(0x0, 4);
    address(0x10, 4);
    data.insert(data.end(), {0x01, 0x00, 0x52});
    address(0, 4);
    address(0, 4);
    attach();
    EXPECT_EQ(find(0, 0x1008), 0x52);
}

TEST_F(LoclistTest, Dwarf5)
{
    ctx.version = 5;
    ctx.base    = 0x140001000;
    // offset_pair [0x10, 0x20) reg0
    data.insert(data.end(), {0x04, 0x10, 0x20, 0x01, 0x50});
    // base_addressx 1 (0x140002000), offset_pair [0, 4) reg1
    data.insert(data.end(), {0x01, 0x01, 0x04, 0x00, 0x04, 0x01, 0x51});
    // startx_length 2 (0x140003000) +0x10 reg2
    data.insert(data.end(), {0x03, 0x02, 0x10, 0x01, 0x52});
    // startx_endx 0, 1: [0x140001000, 0x140002000) reg3: after the first, so the first wins in its range
    data.insert(data.end(), {0x02, 0x00, 0x01, 0x01, 0x53});
    // base_address 0x150000000, offset_pair [0, 8) reg4
    data.push_back(0x06);
    address(0x150000000);
    data.insert(data.end(), {0x04, 0x00, 0x08, 0x01, 0x54});
    // start_end [0x160000000, 0x160000010) reg5
    data.push_back(0x07);
    address(0x160000000);
    address(0x160000010);
    data.insert(data.end(), {0x01, 0x55});
    // start_length 0x170000000 +4 reg6
    data.push_back(0x08);
    address(0x170000000);
    data.insert(data.end(), {0x04, 0x01, 0x56});
    // a GNU view pair, ignored
    data.insert(data.end(), {0x09, 0x01, 0x02});
    data.push_back(0x00);
    size_t second = data.size();
    // default_location reg7, then offset_pair [0, 2) reg8, end
    data.insert(data.end(), {0x05, 0x01, 0x57, 0x04, 0x00, 0x02, 0x01, 0x58, 0x00});
    attach();

    EXPECT_EQ(find(0, 0x140001018), 0x50);
    EXPECT_EQ(find(0, 0x140002002), 0x51);
    EXPECT_EQ(find(0, 0x14000300F), 0x52);
    EXPECT_EQ(find(0, 0x140001100), 0x53);
    EXPECT_EQ(find(0, 0x150000007), 0x54);
    EXPECT_EQ(find(0, 0x160000000), 0x55);
    EXPECT_EQ(find(0, 0x170000003), 0x56);
    EXPECT_EQ(find(0, 0x180000000), -1);
    EXPECT_EQ(find(second, 0x140001001), 0x58);
    EXPECT_EQ(find(second, 0x140009000), 0x57);  // the default

    ctx.debug_addr = nullptr;
    const uint8_t *expr;
    size_t         size;
    EXPECT_EQ(dwloclist_find(&ctx, 5, 0x140002002, &expr, &size), DWEXPR_UNSUPPORTED);
}

TEST_F(LoclistTest, Malformed)
{
    ctx.version = 5;
    data        = {0x04, 0x10};  // truncated
    attach();
    const uint8_t *expr;
    size_t         size;
    EXPECT_EQ(dwloclist_find(&ctx, 0, 0, &expr, &size), DWEXPR_MALFORMED);
    data = {0x0A};  // no such entry
    attach();
    EXPECT_EQ(dwloclist_find(&ctx, 0, 0, &expr, &size), DWEXPR_MALFORMED);
    EXPECT_EQ(dwloclist_find(&ctx, 9, 0, &expr, &size), DWEXPR_MALFORMED);
}

TEST_F(LoclistTest, LoclistxOffsets)
{
    // A .debug_loclists header of 12 bytes, the offsets table of two entries at 12, then the lists.
    std::vector<uint8_t> section = {0, 0, 0, 0, 5, 0, 8, 0, 2, 0, 0, 0, 8, 0, 0, 0, 0x0B, 0, 0, 0};
    uint64_t             offset;
    ASSERT_EQ(dwloclists_offset(section.data(), section.size(), 12, 0, 4, &offset), DWEXPR_OK);
    EXPECT_EQ(offset, 20u);
    ASSERT_EQ(dwloclists_offset(section.data(), section.size(), 12, 1, 4, &offset), DWEXPR_OK);
    EXPECT_EQ(offset, 23u);
    EXPECT_EQ(dwloclists_offset(section.data(), section.size(), 12, 2, 4, &offset), DWEXPR_MALFORMED);
    EXPECT_EQ(dwloclists_offset(section.data(), section.size(), 12, 0, 3, &offset), DWEXPR_MALFORMED);
}

}  // namespace