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
 * @file cfi_tests.cpp
 * @brief Tests of DEBUG's call frame information: sections of images the SDK built, every CFA operation and pointer
 *        encoding in sections made here, .eh_frame_hdr, and walking stacks through modules, by the frame pointer, to
 *        their end, and the test program's own stack.
 *
 * The SDK's sections in data/ come from the debug build's CLIBTEST.EXE (.eh_frame, which LLVM libc's functions fill),
 * CPPTEST.EXE (the start of its .eh_frame, with C++'s personality and LSDAs), TESTDLL.DLL and DLLTEST.EXE
 * (.debug_frame); each .txt beside them is llvm-dwarfdump's table of rows for it, with each register's rule on a line
 * of its own.
 */

#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#if defined(__linux__)
#include <link.h>
#endif

#include "cfi.h"

namespace
{

std::vector<uint8_t> load(const std::string &name)
{
    std::ifstream file(std::string(DBGFRAMES_DATA) + "/" + name, std::ios::binary);
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(file), {});
}

const char *const register_names[CFI_REGS] = {
    "RAX",  "RDX",  "RCX",  "RBX",  "RSI",  "RDI",   "RBP",   "RSP",   "R8",    "R9",    "R10",
    "R11",  "R12",  "R13",  "R14",  "R15",  "RIP",   "XMM0",  "XMM1",  "XMM2",  "XMM3",  "XMM4",
    "XMM5", "XMM6", "XMM7", "XMM8", "XMM9", "XMM10", "XMM11", "XMM12", "XMM13", "XMM14", "XMM15"};

std::string signed_text(int64_t value) { return (value < 0 ? "-" : "+") + std::to_string(value < 0 ? -value : value); }

// A row as llvm-dwarfdump writes it.
std::string render(const cfi_row &row)
{
    std::string text = "CFA=";
    if(row.cfa.kind == CFI_RULE_REGISTER)
        text += std::string(register_names[row.cfa.reg]) + signed_text(row.cfa.offset);
    else
        text += "<expr>";
    std::string rules;
    for(unsigned reg = 0; reg < CFI_REGS; reg++)
    {
        const cfi_rule &rule = row.regs[reg];
        std::string     what;
        switch(rule.kind)
        {
            case CFI_RULE_UNSPECIFIED:
                continue;
            case CFI_RULE_OFFSET:
                what = "[CFA" + signed_text(rule.offset) + "]";
                break;
            case CFI_RULE_VAL_OFFSET:
                what = "CFA" + signed_text(rule.offset);
                break;
            case CFI_RULE_UNDEFINED:
                what = "undefined";
                break;
            case CFI_RULE_SAME:
                what = "same";
                break;
            case CFI_RULE_REGISTER:
                what = register_names[rule.reg];
                break;
            default:
                what = "<expr>";
                break;
        }
        rules += (rules.empty() ? "" : ", ") + std::string(register_names[reg]) + "=" + what;
    }
    return rules.empty() ? text : text + ": " + rules;
}

struct Expected
{
    uint64_t                                      begin, end;
    std::vector<std::pair<uint64_t, std::string>> rows;
};

std::vector<Expected> load_expected(const std::string &name)
{
    std::vector<Expected> fdes;
    std::vector<uint8_t>  bytes = load(name);
    std::istringstream    text(std::string(bytes.begin(), bytes.end()));
    std::string           line;
    while(std::getline(text, line))
    {
        if(line.rfind("FDE ", 0) == 0)
        {
            Expected e{};
            sscanf(line.c_str(), "FDE %lx %lx", (unsigned long *)&e.begin, (unsigned long *)&e.end);
            fdes.push_back(e);
        }
        else if(line[0] == ' ')
        {
            // A register's rule, one to a line.
            std::string &row = fdes.back().rows.back().second;
            row += (row.find(": ") == std::string::npos ? ": " : ", ") + line.substr(1);
        }
        else if(!line.empty())
        {
            size_t space = line.find(' ');
            fdes.back().rows.emplace_back(std::stoull(line.substr(0, space), nullptr, 16), line.substr(space + 1));
        }
    }
    return fdes;
}

// Every FDE found at its start and its end's last byte, every row as llvm-dwarfdump has it, and their extents.
void check_section(cfi_table *table, const std::string &expected_name, uint64_t bias = 0)
{
    std::vector<Expected> fdes = load_expected(expected_name);
    ASSERT_FALSE(fdes.empty());
    ASSERT_EQ(cfi_table_index(table), CFI_OK);
    EXPECT_EQ(table->index_count, fdes.size());
    for(const Expected &e : fdes)
    {
        cfi_fde fde;
        ASSERT_EQ(cfi_find_fde(table, e.begin + bias, &fde), CFI_OK) << std::hex << e.begin;
        EXPECT_EQ(fde.pc_begin, e.begin + bias);
        EXPECT_EQ(fde.pc_end, e.end + bias);
        cfi_fde last;
        ASSERT_EQ(cfi_find_fde(table, e.end + bias - 1, &last), CFI_OK);
        EXPECT_EQ(last.offset, fde.offset);
        for(size_t i = 0; i < e.rows.size(); i++)
        {
            cfi_row row;
            ASSERT_EQ(cfi_row_at(table, &fde, e.rows[i].first + bias, &row), CFI_OK);
            EXPECT_EQ(render(row), e.rows[i].second) << std::hex << e.rows[i].first;
            EXPECT_EQ(row.begin, e.rows[i].first + bias);
            EXPECT_EQ(row.end, (i + 1 < e.rows.size() ? e.rows[i + 1].first : e.end) + bias);
        }
    }
    // The same without the index, by reading every entry.
    cfi_index_entry *index = table->index;
    size_t           count = table->index_count;
    table->index           = nullptr;
    cfi_fde fde;
    ASSERT_EQ(cfi_find_fde(table, fdes.back().begin + bias, &fde), CFI_OK);
    EXPECT_EQ(fde.pc_begin, fdes.back().begin + bias);
    table->index       = index;
    table->index_count = count;
    EXPECT_EQ(cfi_find_fde(table, fdes.back().end + bias + 0x100000, &fde), CFI_NOT_FOUND);
    cfi_table_free(table);
}

TEST(CfiImages, ClibtestEhFrame)
{
    std::vector<uint8_t> data = load("clibtest.eh_frame");
    ASSERT_EQ(data.size(), 12488u);
    cfi_table table{};
    table.data    = data.data();
    table.size    = data.size();
    table.eh      = true;
    table.address = 0x1400D3000;
    check_section(&table, "clibtest.eh_frame.txt");
    // Moved: the absolute pointers DOS64's images use follow.
    table.bias = 0x7000000;
    table.address += table.bias;
    check_section(&table, "clibtest.eh_frame.txt", 0x7000000);
}

TEST(CfiImages, CpptestEhFrameWithPersonalityAndLsda)
{
    std::vector<uint8_t> data = load("cpptest.eh_frame");
    cfi_table            table{};
    table.data    = data.data();
    table.size    = data.size();
    table.eh      = true;
    table.address = 0x140220000;
    check_section(&table, "cpptest.eh_frame.txt");

    bool     is_cie;
    cfi_cie  cie;
    cfi_fde  fde;
    uint64_t next;
    ASSERT_EQ(cfi_read_entry(&table, 0x17C0, &is_cie, &cie, &fde, &next), CFI_OK);
    ASSERT_TRUE(is_cie);
    EXPECT_STREQ(cie.augmentation, "zPLR");
    EXPECT_TRUE(cie.has_personality);
    EXPECT_EQ(cie.personality, 0x14009B840u);
    EXPECT_EQ(cie.code_align, 1u);
    EXPECT_EQ(cie.data_align, -4);
    EXPECT_EQ(cie.ra_reg, 16u);
    EXPECT_EQ(next, 0x17E4u);
    ASSERT_EQ(cfi_read_entry(&table, 0x17E4, &is_cie, &cie, &fde, &next), CFI_OK);
    ASSERT_FALSE(is_cie);
    EXPECT_TRUE(fde.has_lsda);
    EXPECT_EQ(fde.lsda, 0x140008FA8u);
    EXPECT_EQ(fde.pc_begin, 0x140001640u);
    EXPECT_EQ(fde.pc_end, 0x140008FA7u);
}

TEST(CfiImages, DebugFrames)
{
    std::vector<uint8_t> exe = load("dlltest.debug_frame"), dll = load("testdll.debug_frame");
    cfi_table            table{};
    table.data = exe.data();
    table.size = exe.size();
    check_section(&table, "dlltest.debug_frame.txt");
    table.bias = 0x10000;
    check_section(&table, "dlltest.debug_frame.txt", 0x10000);
    table      = {};
    table.data = dll.data();
    table.size = dll.size();
    check_section(&table, "testdll.debug_frame.txt");

    bool     is_cie;
    cfi_cie  cie;
    cfi_fde  fde;
    uint64_t next;
    ASSERT_EQ(cfi_read_entry(&table, 0, &is_cie, &cie, &fde, &next), CFI_OK);
    EXPECT_TRUE(is_cie);
    EXPECT_EQ(cie.version, 4);
    EXPECT_EQ(cie.address_size, 8);
}

// A memory of 64-bit words for stacks.
struct Stack
{
    std::map<uint64_t, uint8_t> bytes;

    void put(uint64_t address, uint64_t value)
    {
        for(int i = 0; i < 8; i++) bytes[address + i] = (uint8_t)(value >> (8 * i));
    }
};

bool stack_read(void *user, uint64_t address, void *buffer, size_t size)
{
    auto *s = static_cast<Stack *>(user);
    for(size_t i = 0; i < size; i++)
    {
        auto it = s->bytes.find(address + i);
        if(it == s->bytes.end()) return false;
        static_cast<uint8_t *>(buffer)[i] = it->second;
    }
    return true;
}

// Modules, each with its table, found by address.
struct Modules
{
    Stack                 *stack = nullptr;
    std::vector<cfi_table> tables;
};

bool modules_find(void *user, uint64_t pc, const cfi_table **table, cfi_fde *fde)
{
    auto *m = static_cast<Modules *>(user);
    for(const cfi_table &t : m->tables)
        if(cfi_find_fde(&t, pc, fde) == CFI_OK)
        {
            *table = &t;
            return true;
        }
    return false;
}

bool modules_read(void *user, uint64_t address, void *buffer, size_t size)
{ return stack_read(static_cast<Modules *>(user)->stack, address, buffer, size); }

TEST(CfiUnwind, ThroughADllIntoTheProgramToTheEnd)
{
    std::vector<uint8_t> exe = load("dlltest.debug_frame"), dll = load("testdll.debug_frame");
    Stack                stack;
    Modules              modules;
    modules.stack = &stack;
    modules.tables.resize(2);
    modules.tables[0].data = dll.data();
    modules.tables[0].size = dll.size();
    modules.tables[1].data = exe.data();
    modules.tables[1].size = exe.size();
    for(cfi_table &t : modules.tables) ASSERT_EQ(cfi_table_index(&t), CFI_OK);
    cfi_unwinder u{};
    u.user        = &modules;
    u.read_memory = modules_read;
    u.find_fde    = modules_find;
    u.preserved   = CFI_PRESERVED_DOS64;

    // In the DLL at 180001100 (CFA=RSP+128), called from the program's 140001300 (CFA=RBP+16, RBP saved),
    // called from 1400011A0 (CFA=RSP+88, RSI and RDI saved), called from 140001010 (CFA=RSP+40), called from nothing.
    stack.put(0x10078, 0x140001300);
    stack.put(0x10200, 0x10400);  // the caller's RBP
    stack.put(0x10208, 0x1400011A0);
    stack.put(0x10250, 0xD1);  // RDI
    stack.put(0x10258, 0x51);  // RSI
    stack.put(0x10260, 0x140001010);
    stack.put(0x10288, 0);

    cfi_regs regs{};
    cfi_regs_set(&regs, DW_X86_RA, 0x180001100);
    cfi_regs_set(&regs, DW_X86_RSP, 0x10000);
    cfi_regs_set(&regs, DW_X86_RBP, 0x10200);
    cfi_regs_set(&regs, DW_X86_RBX, 0xBB);
    cfi_regs_set(&regs, DW_X86_RAX, 0xAA);
    cfi_frame frames[5];
    cfi_frame_start(&frames[0], &regs);
    EXPECT_EQ(frames[0].pc, 0x180001100u);

    ASSERT_EQ(cfi_step(&u, &frames[0], &frames[1]), CFI_OK);
    EXPECT_EQ(frames[0].cfa, 0x10080u);
    EXPECT_EQ(frames[1].kind, CFI_FRAME_CFI);
    EXPECT_FALSE(frames[1].exact);
    EXPECT_EQ(frames[1].pc, 0x140001300u);
    uint64_t v;
    ASSERT_TRUE(cfi_regs_get(&frames[1].regs, DW_X86_RSP, &v));
    EXPECT_EQ(v, 0x10080u);
    ASSERT_TRUE(cfi_regs_get(&frames[1].regs, DW_X86_RBX, &v));  // preserved, not saved: the same
    EXPECT_EQ(v, 0xBBu);
    EXPECT_FALSE(cfi_regs_get(&frames[1].regs, DW_X86_RAX, &v));  // volatile: not known

    ASSERT_EQ(cfi_step(&u, &frames[1], &frames[2]), CFI_OK);
    EXPECT_EQ(frames[1].cfa, 0x10210u);
    EXPECT_EQ(frames[2].pc, 0x1400011A0u);
    ASSERT_TRUE(cfi_regs_get(&frames[2].regs, DW_X86_RBP, &v));
    EXPECT_EQ(v, 0x10400u);

    ASSERT_EQ(cfi_step(&u, &frames[2], &frames[3]), CFI_OK);
    EXPECT_EQ(frames[3].pc, 0x140001010u);
    ASSERT_TRUE(cfi_regs_get(&frames[3].regs, DW_X86_RSI, &v));
    EXPECT_EQ(v, 0x51u);
    ASSERT_TRUE(cfi_regs_get(&frames[3].regs, DW_X86_RDI, &v));
    EXPECT_EQ(v, 0xD1u);

    EXPECT_EQ(cfi_step(&u, &frames[3], &frames[4]), CFI_END);
    EXPECT_EQ(frames[3].cfa, 0x10290u);

    // DW_OP_call_frame_cfa's value for a frame not stepped from.
    cfi_frame again;
    cfi_frame_start(&again, &regs);
    ASSERT_EQ(cfi_frame_cfa(&u, &again, &v), CFI_OK);
    EXPECT_EQ(v, 0x10080u);

    // Bounds of the stack end the walk where a frame leaves them.
    u.stack_low  = 0x10000;
    u.stack_high = 0x10100;
    EXPECT_EQ(cfi_step(&u, &frames[1], &frames[2]), CFI_END);

    for(cfi_table &t : modules.tables) cfi_table_free(&t);
}

TEST(CfiUnwind, FramePointerWhereNoCfi)
{
    Stack        stack;
    cfi_unwinder u{};
    u.user        = &stack;
    u.read_memory = stack_read;
    u.preserved   = CFI_PRESERVED_DOS64;
    stack.put(0x20100, 0x20200);  // saved RBP
    stack.put(0x20108, 0x401000);
    stack.put(0x20200, 0);
    stack.put(0x20208, 0x402000);

    cfi_regs regs{};
    cfi_regs_set(&regs, DW_X86_RA, 0x400100);
    cfi_regs_set(&regs, DW_X86_RSP, 0x20000);
    cfi_regs_set(&regs, DW_X86_RBP, 0x20100);
    cfi_frame a, b, c, d;
    cfi_frame_start(&a, &regs);
    ASSERT_EQ(cfi_step(&u, &a, &b), CFI_OK);
    EXPECT_EQ(b.kind, CFI_FRAME_FRAME_POINTER);
    EXPECT_EQ(b.pc, 0x401000u);
    EXPECT_EQ(a.cfa, 0x20110u);
    ASSERT_EQ(cfi_step(&u, &b, &c), CFI_OK);
    EXPECT_EQ(c.pc, 0x402000u);
    EXPECT_EQ(cfi_step(&u, &c, &d), CFI_END);  // RBP 0

    // A frame pointer below the stack pointer is no chain.
    cfi_regs_set(&regs, DW_X86_RBP, 0x10000);
    cfi_frame_start(&a, &regs);
    EXPECT_EQ(cfi_step(&u, &a, &b), CFI_NOT_FOUND);
    uint64_t cfa;
    EXPECT_EQ(cfi_frame_cfa(&u, &a, &cfa), CFI_NOT_FOUND);
}

// Sections made here, one entry at a time.
struct Section
{
    std::vector<uint8_t> b;
    bool                 eh = true;

    void u8(uint8_t v) { b.push_back(v); }

    void put(uint64_t v, int n)
    {
        for(int i = 0; i < n; i++) b.push_back((uint8_t)(v >> (8 * i)));
    }

    void uleb(uint64_t v)
    {
        do
        {
            uint8_t byte = v & 0x7F;
            v >>= 7;
            b.push_back(byte | (v ? 0x80 : 0));
        } while(v);
    }

    void sleb(int64_t v)
    {
        bool more = true;
        while(more)
        {
            uint8_t byte = v & 0x7F;
            v >>= 7;
            more = !((v == 0 && !(byte & 0x40)) || (v == -1 && (byte & 0x40)));
            b.push_back(byte | (more ? 0x80 : 0));
        }
    }

    void bytes(const std::vector<uint8_t> &v) { b.insert(b.end(), v.begin(), v.end()); }

    // Opens an entry: its length is filled by close().
    size_t open(bool dwarf64 = false)
    {
        size_t at = b.size();
        if(dwarf64)
        {
            put(0xFFFFFFFF, 4);
            put(0, 8);
        }
        else
            put(0, 4);
        return at;
    }

    void close(size_t at, bool dwarf64 = false)
    {
        while((b.size() - at) % 8) b.push_back(0);  // DW_CFA_nop
        if(dwarf64)
        {
            uint64_t size = b.size() - at - 12;
            for(int i = 0; i < 8; i++) b[at + 4 + i] = (uint8_t)(size >> (8 * i));
        }
        else
        {
            uint32_t size = (uint32_t)(b.size() - at - 4);
            for(int i = 0; i < 4; i++) b[at + i] = (uint8_t)(size >> (8 * i));
        }
    }

    // A CIE: augmentation, alignment factors 1 and -8, RA 16, its augmentation data and program.
    size_t cie(const std::string &augmentation, const std::vector<uint8_t> &data, const std::vector<uint8_t> &program,
               int version = 1, bool dwarf64 = false)
    {
        size_t at = open(dwarf64);
        if(eh)
            put(0, dwarf64 ? 8 : 4);
        else
            put(~0ull, dwarf64 ? 8 : 4);
        u8((uint8_t)version);
        for(char c : augmentation) u8((uint8_t)c);
        u8(0);
        if(version == 4)
        {
            u8(8);
            u8(0);
        }
        uleb(1);
        sleb(-8);
        if(version == 1)
            u8(16);
        else
            uleb(16);
        if(!augmentation.empty() && augmentation[0] == 'z')
        {
            uleb(data.size());
            bytes(data);
        }
        bytes(program);
        close(at, dwarf64);
        return at;
    }

    // An FDE of the CIE at cie_at; fields are its addresses and augmentation data, written by the caller.
    size_t fde(size_t cie_at, const std::vector<uint8_t> &fields, const std::vector<uint8_t> &program,
               bool dwarf64 = false)
    {
        size_t at = open(dwarf64);
        size_t id = b.size();
        if(eh)
            put(id - cie_at, dwarf64 ? 8 : 4);
        else
            put(cie_at, dwarf64 ? 8 : 4);
        bytes(fields);
        bytes(program);
        close(at, dwarf64);
        return at;
    }
};

std::vector<uint8_t> le(uint64_t v, int n)
{
    std::vector<uint8_t> out;
    for(int i = 0; i < n; i++) out.push_back((uint8_t)(v >> (8 * i)));
    return out;
}

std::vector<uint8_t> cat(std::vector<std::vector<uint8_t>> parts)
{
    std::vector<uint8_t> out;
    for(auto &p : parts) out.insert(out.end(), p.begin(), p.end());
    return out;
}

// The CIE every hand-made FDE starts from: CFA=RSP+8, RIP=[CFA-8], absolute 8-byte pointers.
const std::vector<uint8_t> initial_program = {0x0C, 0x07, 0x08, 0x90, 0x01};

class CfiProgram : public ::testing::Test
{
protected:
    Section   s;
    cfi_table table{};
    cfi_fde   fde{};

    // An FDE for [0x1000, 0x1100) with this program, after the usual CIE.
    void make(const std::vector<uint8_t> &program)
    {
        size_t cie = s.cie("zR", {0x00}, initial_program);
        s.fde(cie, cat({le(0x1000, 8), le(0x100, 8), {0x00}}), program);
        attach();
        ASSERT_EQ(cfi_find_fde(&table, 0x1000, &fde), CFI_OK);
    }

    void attach()
    {
        table.data    = s.b.data();
        table.size    = s.b.size();
        table.eh      = s.eh;
        table.address = 0x9000;
    }

    std::string row_at(uint64_t pc)
    {
        cfi_row    row;
        cfi_status status = cfi_row_at(&table, &fde, pc, &row);
        if(status != CFI_OK) return "error " + std::to_string(status);
        return render(row);
    }
};

TEST_F(CfiProgram, Advances)
{
    // advance_loc 1, advance_loc1 2, advance_loc2 3, advance_loc4 4, MIPS advance_loc8 5: each with a new CFA offset.
    make({0x41, 0x0E, 0x10, 0x02, 0x02, 0x0E, 0x18, 0x03, 0x03, 0x00, 0x0E, 0x20, 0x04, 0x04, 0x00,
          0x00, 0x00, 0x0E, 0x28, 0x1D, 0x05, 0,    0,    0,    0,    0,    0,    0,    0x0E, 0x30});
    EXPECT_EQ(row_at(0x1000), "CFA=RSP+8: RIP=[CFA-8]");
    EXPECT_EQ(row_at(0x1001), "CFA=RSP+16: RIP=[CFA-8]");
    EXPECT_EQ(row_at(0x1002), "CFA=RSP+16: RIP=[CFA-8]");
    EXPECT_EQ(row_at(0x1003), "CFA=RSP+24: RIP=[CFA-8]");
    EXPECT_EQ(row_at(0x1006), "CFA=RSP+32: RIP=[CFA-8]");
    EXPECT_EQ(row_at(0x100A), "CFA=RSP+40: RIP=[CFA-8]");
    EXPECT_EQ(row_at(0x100F), "CFA=RSP+48: RIP=[CFA-8]");
    EXPECT_EQ(row_at(0x10FF), "CFA=RSP+48: RIP=[CFA-8]");
    EXPECT_EQ(row_at(0x1100), "error " + std::to_string(CFI_NOT_FOUND));
    cfi_row row;
    ASSERT_EQ(cfi_row_at(&table, &fde, 0x1004, &row), CFI_OK);
    EXPECT_EQ(row.begin, 0x1003u);
    EXPECT_EQ(row.end, 0x1006u);
}

TEST_F(CfiProgram, SetLocInEhFrameIsEncoded)
{
    // R: pcrel sdata4. The FDE's start and DW_CFA_set_loc are relative to where they are.
    size_t  cie   = s.cie("zR", {0x1B}, initial_program);
    size_t  at    = s.b.size();
    // The FDE's pc_begin field is at at+8: 0x9000 + at + 8 + value = 0x2000.
    int32_t begin = (int32_t)(0x2000 - (0x9000 + at + 8));
    // set_loc's operand is at at+8+4+4+1+1: to 0x2010.
    int32_t loc   = (int32_t)(0x2010 - (0x9000 + at + 18));
    s.fde(cie,
          cat({
              le((uint32_t)begin, 4), le(0x40, 4), {0x00}
    }),
          cat({{0x01}, le((uint32_t)loc, 4), {0x0E, 0x20}}));
    attach();
    ASSERT_EQ(cfi_find_fde(&table, 0x2000, &fde), CFI_OK);
    EXPECT_EQ(fde.pc_begin, 0x2000u);
    EXPECT_EQ(fde.pc_end, 0x2040u);
    EXPECT_EQ(row_at(0x200F), "CFA=RSP+8: RIP=[CFA-8]");
    EXPECT_EQ(row_at(0x2010), "CFA=RSP+32: RIP=[CFA-8]");
}

TEST_F(CfiProgram, SetLocInDebugFrameIsAnAddress)
{
    s.eh       = false;
    size_t cie = s.cie("", {}, initial_program, 4);
    s.fde(cie,
          cat({
              le(0x3000, 8), le(0x80, 8)
    }),
          cat({{0x01}, le(0x3040, 8), {0x0E, 0x20}}));
    attach();
    table.bias = 0x100;
    ASSERT_EQ(cfi_find_fde(&table, 0x3100, &fde), CFI_OK);
    EXPECT_EQ(row_at(0x313F), "CFA=RSP+8: RIP=[CFA-8]");
    EXPECT_EQ(row_at(0x3140), "CFA=RSP+32: RIP=[CFA-8]");
}

TEST_F(CfiProgram, RegisterRules)
{
    make({0x83, 0x02,        // offset RBX, 2*-8
          0x05, 0x0C, 0x03,  // offset_extended R12, 3*-8
          0x11, 0x0D, 0x7C,  // offset_extended_sf R13, -4*-8 = +32
          0x2F, 0x0E, 0x05,  // GNU_negative_offset_extended R14, -(5*-8) = +40
          0x14, 0x0F, 0x01,  // val_offset R15, -8
          0x15, 0x06, 0x7F,  // val_offset_sf RBP, -1*-8 = +8
          0x07, 0x00,        // undefined RAX
          0x08, 0x01,        // same_value RDX
          0x09, 0x02, 0x08,  // register RCX in R8
          0x41,              //
          0xC3,              // restore RBX
          0x06, 0x0C,        // restore_extended R12
          0x2E, 0x20});      // GNU_args_size 32
    EXPECT_EQ(row_at(0x1000), "CFA=RSP+8: RAX=undefined, RDX=same, RCX=R8, RBX=[CFA-16], RBP=CFA+8, R12=[CFA-24], "
                              "R13=[CFA+32], R14=[CFA+40], R15=CFA-8, RIP=[CFA-8]");
    EXPECT_EQ(row_at(0x1001), "CFA=RSP+8: RAX=undefined, RDX=same, RCX=R8, RBP=CFA+8, R13=[CFA+32], R14=[CFA+40], "
                              "R15=CFA-8, RIP=[CFA-8]");
    cfi_row row;
    ASSERT_EQ(cfi_row_at(&table, &fde, 0x1001, &row), CFI_OK);
    EXPECT_EQ(row.args_size, 32u);
}

TEST_F(CfiProgram, CfaRules)
{
    make({0x0C, 0x06, 0x10,                // def_cfa RBP+16
          0x41, 0x0D, 0x03,                // def_cfa_register RBX
          0x41, 0x0E, 0x20,                // def_cfa_offset 32
          0x41, 0x13, 0x7E,                // def_cfa_offset_sf -2*-8 = 16
          0x41, 0x12, 0x07, 0x7D,          // def_cfa_sf RSP, -3*-8 = 24
          0x41, 0x30, 0x06, 0x08, 0x00,    // LLVM_def_aspace_cfa RBP+8, space 0
          0x41, 0x0F, 0x02, 0x77, 0x10});  // def_cfa_expression breg7 +16
    EXPECT_EQ(row_at(0x1000), "CFA=RBP+16: RIP=[CFA-8]");
    EXPECT_EQ(row_at(0x1001), "CFA=RBX+16: RIP=[CFA-8]");
    EXPECT_EQ(row_at(0x1002), "CFA=RBX+32: RIP=[CFA-8]");
    EXPECT_EQ(row_at(0x1003), "CFA=RBX+16: RIP=[CFA-8]");
    EXPECT_EQ(row_at(0x1004), "CFA=RSP+24: RIP=[CFA-8]");
    EXPECT_EQ(row_at(0x1005), "CFA=RBP+8: RIP=[CFA-8]");
    EXPECT_EQ(row_at(0x1006), "CFA=<expr>: RIP=[CFA-8]");
    cfi_row row;
    ASSERT_EQ(cfi_row_at(&table, &fde, 0x1006, &row), CFI_OK);
    EXPECT_EQ(row.cfa.kind, CFI_RULE_VAL_EXPRESSION);
    EXPECT_EQ(row.cfa.size, 2u);
}

TEST_F(CfiProgram, RememberAndRestoreState)
{
    // push rbp; mov rbp, rsp; ...; remember; pop rbp (CFA=RSP+8); ret; restore: RBP's frame again.
    make({0x41, 0x0E, 0x10, 0x86, 0x02, 0x41, 0x0D, 0x06, 0x44, 0x0A, 0x0C, 0x07, 0x08, 0xC6, 0x41, 0x0B, 0x41});
    EXPECT_EQ(row_at(0x1002), "CFA=RBP+16: RBP=[CFA-16], RIP=[CFA-8]");
    EXPECT_EQ(row_at(0x1006), "CFA=RSP+8: RIP=[CFA-8]");
    EXPECT_EQ(row_at(0x1007), "CFA=RBP+16: RBP=[CFA-16], RIP=[CFA-8]");
}

TEST_F(CfiProgram, ExpressionRules)
{
    // expression RBX: breg6 -8 (the address of its save); val_expression R12: breg6 +0 (its value).
    make({0x10, 0x03, 0x02, 0x76, 0x78, 0x16, 0x0C, 0x02, 0x76, 0x00});
    EXPECT_EQ(row_at(0x1000), "CFA=RSP+8: RBX=<expr>, R12=<expr>, RIP=[CFA-8]");
}

TEST_F(CfiProgram, MalformedPrograms)
{
    make({0x0B});  // restore_state with nothing remembered
    EXPECT_EQ(row_at(0x1000), "error " + std::to_string(CFI_MALFORMED));
}

TEST_F(CfiProgram, UnknownOperation)
{
    make({0x2D});  // GNU_window_save: SPARC's
    EXPECT_EQ(row_at(0x1000), "error " + std::to_string(CFI_UNSUPPORTED));
}

TEST(CfiEncodings, Pointers)
{
    // One CIE per encoding of its FDEs; each FDE for [base, base+0x10).
    struct Case
    {
        uint8_t              encoding;
        std::vector<uint8_t> begin;  // as encoded
        std::vector<uint8_t> range;
        uint64_t             expected;
    };

    std::vector<Case> cases = {
        {0x02, le(0x1234, 2), le(0x10, 2), 0x1234}, // udata2
        {0x03, le(0x12345678, 4), le(0x10, 4), 0x12345678}, // udata4
        {0x04, le(0x123456789A, 8), le(0x10, 8), 0x123456789A}, // udata8
        {0x0A, le(0x8000, 2), le(0x10, 2), (uint64_t)-32768}, // sdata2
        {0x0C, le(0x5555, 8), le(0x10, 8), 0x5555}, // sdata8
        {0x01, {0xE5, 0x8E, 0x26}, {0x10}, 624485}, // uleb128
        {0x09, {0xC0, 0xBB, 0x78}, {0x10}, (uint64_t)-123456}, // sleb128
        {0x33, le(0x100, 4), le(0x10, 4), 0x50100}, // datarel udata4
        {0x23, le(0x200, 4), le(0x10, 4), 0x60200}, // textrel udata4
    };
    for(const Case &c : cases)
    {
        Section   s;
        size_t    cie = s.cie("zR", {c.encoding}, initial_program);
        size_t    at  = s.fde(cie, cat({c.begin, c.range, {0x00}}), {});
        cfi_table table{};
        table.data      = s.b.data();
        table.size      = s.b.size();
        table.eh        = true;
        table.data_base = 0x50000;
        table.text_base = 0x60000;
        bool     is_cie;
        cfi_cie  ci;
        cfi_fde  fde;
        uint64_t next;
        ASSERT_EQ(cfi_read_entry(&table, at, &is_cie, &ci, &fde, &next), CFI_OK) << (int)c.encoding;
        ASSERT_FALSE(is_cie);
        EXPECT_EQ(fde.pc_begin, c.expected) << (int)c.encoding;
        EXPECT_EQ(fde.pc_end, c.expected + 0x10) << (int)c.encoding;
    }
}

bool indirect_read(void *, uint64_t address, void *buffer, size_t size)
{
    if(address != 0x9000 + 32 || size != 8) return false;
    uint64_t value = 0x7777000;
    memcpy(buffer, &value, 8);
    return true;
}

TEST(CfiEncodings, PersonalityLsdaAndSignalFrames)
{
    // zPLRS: personality indirect pcrel sdata4, LSDA pcrel sdata4, FDEs pcrel sdata4, a signal frame.
    Section s;
    // The CIE: length 4, id 4, version 1, "zPLRS\0" 6, code 1, data 1, RA 1, aug length 1 = 19: P's encoding at 19,
    // its pointer at 20 to 24, L's encoding at 24, R's at 25.
    size_t  cie = s.cie("zPLRS", cat({{0x9B}, le(32 - 20, 4), {0x1B}, {0x1B}}), initial_program);
    ASSERT_EQ(cie, 0u);
    size_t  at    = s.b.size();
    // pc_begin at at+8, range at at+12, aug length at at+16, LSDA at at+17.
    int32_t begin = (int32_t)(0x4000 - (0x9000 + at + 8));
    int32_t lsda  = (int32_t)(0x6000 - (0x9000 + at + 17));
    s.fde(cie, cat({le((uint32_t)begin, 4), le(0x20, 4), {0x04}, le((uint32_t)lsda, 4)}), {});
    cfi_table table{};
    table.data        = s.b.data();
    table.size        = s.b.size();
    table.eh          = true;
    table.address     = 0x9000;
    table.read_memory = indirect_read;
    cfi_fde fde;
    ASSERT_EQ(cfi_find_fde(&table, 0x4010, &fde), CFI_OK);
    EXPECT_TRUE(fde.cie.has_personality);
    EXPECT_EQ(fde.cie.personality, 0x7777000u);
    EXPECT_TRUE(fde.cie.signal_frame);
    EXPECT_TRUE(fde.has_lsda);
    EXPECT_EQ(fde.lsda, 0x6000u);
    EXPECT_FALSE(fde.cie.personality_indirect);
    // Without a memory reader the indirect pointer cannot be followed: its address is given, and the FDE is read.
    table.read_memory = nullptr;
    ASSERT_EQ(cfi_find_fde(&table, 0x4010, &fde), CFI_OK);
    EXPECT_TRUE(fde.cie.personality_indirect);
    EXPECT_EQ(fde.cie.personality, 0x9000u + 32);
}

TEST(CfiEncodings, AugmentationsAndVersions)
{
    // An unknown augmentation without z cannot be read past; its FDEs are skipped, the others found.
    Section s;
    size_t  odd = s.cie("xyz", {}, initial_program);
    s.fde(odd, cat({le(0x1000, 8), le(0x10, 8)}), {});
    size_t good = s.cie("zR", {0x00}, initial_program, 3);
    s.fde(good, cat({le(0x2000, 8), le(0x10, 8), {0x00}}), {});
    // With z, unknown letters are skipped by the data's length.
    size_t skipped = s.cie("zRQ", {0x00, 0x55, 0x66}, initial_program);
    s.fde(skipped, cat({le(0x3000, 8), le(0x10, 8), {0x00}}), {});
    // DWARF 64.
    size_t wide = s.cie("zR", {0x00}, initial_program, 1, true);
    s.fde(wide, cat({le(0x4000, 8), le(0x10, 8), {0x00}}), {}, true);
    s.put(0, 4);  // the terminator
    cfi_table table{};
    table.data = s.b.data();
    table.size = s.b.size();
    table.eh   = true;
    cfi_fde fde;
    EXPECT_EQ(cfi_find_fde(&table, 0x1000, &fde), CFI_NOT_FOUND);
    EXPECT_EQ(cfi_find_fde(&table, 0x2008, &fde), CFI_OK);
    EXPECT_EQ(fde.cie.version, 3);
    EXPECT_EQ(cfi_find_fde(&table, 0x3008, &fde), CFI_OK);
    EXPECT_EQ(cfi_find_fde(&table, 0x4008, &fde), CFI_OK);
    ASSERT_EQ(cfi_table_index(&table), CFI_OK);
    EXPECT_EQ(table.index_count, 3u);
    EXPECT_EQ(cfi_find_fde(&table, 0x4008, &fde), CFI_OK);
    cfi_row row;
    ASSERT_EQ(cfi_row_at(&table, &fde, 0x4008, &row), CFI_OK);
    EXPECT_EQ(render(row), "CFA=RSP+8: RIP=[CFA-8]");
    cfi_table_free(&table);

    // A length past the end.
    std::vector<uint8_t> bad = {0x40, 0, 0, 0, 0, 0, 0, 0};
    table.data               = bad.data();
    table.size               = bad.size();
    bool     is_cie;
    cfi_cie  cie;
    uint64_t next;
    EXPECT_EQ(cfi_read_entry(&table, 0, &is_cie, &cie, &fde, &next), CFI_MALFORMED);
    EXPECT_EQ(cfi_table_index(&table), CFI_MALFORMED);
}

TEST(CfiEncodings, EhFrameHdr)
{
    // Three FDEs, out of order in the section, and a .eh_frame_hdr whose table sorts them.
    Section              s;
    size_t               cie = s.cie("zR", {0x00}, initial_program);
    size_t               f2  = s.fde(cie, cat({le(0x3000, 8), le(0x100, 8), {0x00}}), {0x41, 0x0E, 0x30});
    size_t               f0  = s.fde(cie, cat({le(0x1000, 8), le(0x100, 8), {0x00}}), {0x41, 0x0E, 0x10});
    size_t               f1  = s.fde(cie, cat({le(0x2000, 8), le(0x80, 8), {0x00}}), {0x41, 0x0E, 0x20});
    const uint64_t       eh = 0x9000, hdr_address = 0x8000;
    std::vector<uint8_t> hdr   = {1, 0x1B, 0x03, 0x3B};
    auto                 pcrel = le((uint32_t)(int32_t)(eh - (hdr_address + 4)), 4);
    hdr.insert(hdr.end(), pcrel.begin(), pcrel.end());
    auto count = le(3, 4);
    hdr.insert(hdr.end(), count.begin(), count.end());
    for(auto [start, offset] : std::vector<std::pair<uint64_t, size_t>>{
            {0x1000, f0},
            {0x2000, f1},
            {0x3000, f2}
    })
    {
        auto a = le((uint32_t)(start - hdr_address), 4), b = le((uint32_t)(eh + offset - hdr_address), 4);
        hdr.insert(hdr.end(), a.begin(), a.end());
        hdr.insert(hdr.end(), b.begin(), b.end());
    }
    cfi_table table{};
    table.data        = s.b.data();
    table.size        = s.b.size();
    table.eh          = true;
    table.address     = eh;
    table.hdr         = hdr.data();
    table.hdr_size    = hdr.size();
    table.hdr_address = hdr_address;
    cfi_fde fde;
    ASSERT_EQ(cfi_find_fde(&table, 0x2010, &fde), CFI_OK);
    EXPECT_EQ(fde.offset, f1);
    ASSERT_EQ(cfi_find_fde(&table, 0x30FF, &fde), CFI_OK);
    EXPECT_EQ(fde.offset, f2);
    ASSERT_EQ(cfi_find_fde(&table, 0x1000, &fde), CFI_OK);
    EXPECT_EQ(fde.offset, f0);
    EXPECT_EQ(cfi_find_fde(&table, 0x2090, &fde), CFI_NOT_FOUND);  // between FDEs
    EXPECT_EQ(cfi_find_fde(&table, 0x0FFF, &fde), CFI_NOT_FOUND);
    ASSERT_EQ(cfi_find_fde(&table, 0x1000, &fde), CFI_OK);
    cfi_row row;
    ASSERT_EQ(cfi_row_at(&table, &fde, 0x1001, &row), CFI_OK);
    EXPECT_EQ(render(row), "CFA=RSP+16: RIP=[CFA-8]");
}

TEST(CfiUnwind, RulesOfEveryKind)
{
    // A frame whose CFA is an expression, with registers saved by expression, given by val_expression, in another
    // register, at val_offset, and an XMM register saved whole.
    Section s;
    size_t  cie = s.cie("zR", {0x00}, initial_program);
    s.fde(cie, cat({le(0x1000, 8), le(0x100, 8), {0x00}}),
          {0x0F, 0x03, 0x76, 0x10, 0x06,        // def_cfa_expression: breg6 +16 deref... (the CFA at [RBP+16])
           0x10, 0x03, 0x02, 0x76, 0x08,        // expression RBX: breg6 +8
           0x16, 0x0C, 0x03, 0x76, 0x00, 0x1F,  // val_expression R12: -(RBP)  (DW_OP_neg)
           0x09, 0x0D, 0x00,                    // R13 in RAX
           0x14, 0x0E, 0x02,                    // val_offset R14, 2*-8
           0x05, 0x17, 0x04,                    // offset_extended XMM6, 4*-8
           0x08, 0x0F});                        // same_value R15
    Stack stack;
    stack.put(0x5010, 0x6000);  // [RBP+16]: the CFA
    stack.put(0x5008, 0xB0B0);  // RBX's save
    stack.put(0x6000 - 8, 0x123456);
    stack.put(0x6000 - 32, 0x1111111111111111);
    stack.put(0x6000 - 24, 0x2222222222222222);
    cfi_table table{};
    table.data = s.b.data();
    table.size = s.b.size();
    table.eh   = true;
    Modules modules;
    modules.stack = &stack;
    modules.tables.push_back(table);
    cfi_unwinder u{};
    u.user        = &modules;
    u.read_memory = modules_read;
    u.find_fde    = modules_find;
    u.preserved   = CFI_PRESERVED_DOS64;
    cfi_regs regs{};
    cfi_regs_set(&regs, DW_X86_RA, 0x1010);
    cfi_regs_set(&regs, DW_X86_RSP, 0x4000);
    cfi_regs_set(&regs, DW_X86_RBP, 0x5000);
    cfi_regs_set(&regs, DW_X86_RAX, 0xA0A0);
    cfi_regs_set(&regs, DW_X86_R15, 0xF0F0);
    cfi_frame frame, caller;
    cfi_frame_start(&frame, &regs);
    ASSERT_EQ(cfi_step(&u, &frame, &caller), CFI_OK);
    EXPECT_EQ(frame.cfa, 0x6000u);
    uint64_t v;
    EXPECT_EQ(caller.pc, 0x123456u);
    ASSERT_TRUE(cfi_regs_get(&caller.regs, DW_X86_RSP, &v));
    EXPECT_EQ(v, 0x6000u);
    ASSERT_TRUE(cfi_regs_get(&caller.regs, DW_X86_RBX, &v));
    EXPECT_EQ(v, 0xB0B0u);
    ASSERT_TRUE(cfi_regs_get(&caller.regs, 12, &v));
    EXPECT_EQ(v, (uint64_t)-0x5000);
    ASSERT_TRUE(cfi_regs_get(&caller.regs, 13, &v));
    EXPECT_EQ(v, 0xA0A0u);
    ASSERT_TRUE(cfi_regs_get(&caller.regs, 14, &v));
    EXPECT_EQ(v, 0x6000u - 16);
    ASSERT_TRUE(cfi_regs_get(&caller.regs, 15, &v));
    EXPECT_EQ(v, 0xF0F0u);
    ASSERT_TRUE(caller.regs.known & (1ull << 23));
    uint64_t halves[2];
    memcpy(halves, caller.regs.value[23], 16);
    EXPECT_EQ(halves[0], 0x1111111111111111u);
    EXPECT_EQ(halves[1], 0x2222222222222222u);
    ASSERT_TRUE(cfi_regs_get(&caller.regs, DW_X86_RBP, &v));  // preserved and not saved: the same
    EXPECT_EQ(v, 0x5000u);
}

TEST(CfiUnwind, UndefinedReturnAddressEndsTheStack)
{
    // crt1's entry: DW_CFA_undefined RIP.
    Section s;
    size_t  cie = s.cie("zR", {0x00}, initial_program);
    s.fde(cie, cat({le(0x1000, 8), le(0x100, 8), {0x00}}), {0x07, 0x10});
    Stack     stack;
    cfi_table table{};
    table.data = s.b.data();
    table.size = s.b.size();
    table.eh   = true;
    Modules modules;
    modules.stack = &stack;
    modules.tables.push_back(table);
    cfi_unwinder u{};
    u.user        = &modules;
    u.read_memory = modules_read;
    u.find_fde    = modules_find;
    cfi_regs regs{};
    cfi_regs_set(&regs, DW_X86_RA, 0x1010);
    cfi_regs_set(&regs, DW_X86_RSP, 0x4000);
    cfi_frame frame, caller;
    cfi_frame_start(&frame, &regs);
    EXPECT_EQ(cfi_step(&u, &frame, &caller), CFI_END);
    EXPECT_TRUE(frame.cfa_known);
    EXPECT_EQ(frame.cfa, 0x4008u);

    // A return address that cannot be read is no end: the walk is lost.
    Section plain;
    size_t  c2 = plain.cie("zR", {0x00}, initial_program);
    plain.fde(c2, cat({le(0x1000, 8), le(0x100, 8), {0x00}}), {});
    modules.tables[0].data = plain.b.data();
    modules.tables[0].size = plain.b.size();
    EXPECT_EQ(cfi_step(&u, &frame, &caller), CFI_MEMORY);
    // A return address of 0 is the end.
    stack.put(0x4000, 0);
    EXPECT_EQ(cfi_step(&u, &frame, &caller), CFI_END);
}

TEST(CfiUnwind, ReturnAddressesAreLookedUpOneByteBefore)
{
    // f calls a function that does not return as its last instruction: the return address is f's end, and the
    // FDE that holds is f's, not the next function's.
    Section s;
    size_t  cie = s.cie("zR", {0x00}, initial_program);
    s.fde(cie, cat({le(0x1000, 8), le(0x20, 8), {0x00}}), {0x41, 0x0E, 0x20});
    s.fde(cie, cat({le(0x1020, 8), le(0x20, 8), {0x00}}), {});
    Stack stack;
    stack.put(0x4000, 0x1020);  // the inner frame's return address: f's end
    stack.put(0x4008 + 24, 0x7000);
    cfi_table table{};
    table.data = s.b.data();
    table.size = s.b.size();
    table.eh   = true;
    Modules modules;
    modules.stack = &stack;
    modules.tables.push_back(table);
    cfi_unwinder u{};
    u.user        = &modules;
    u.read_memory = modules_read;
    u.find_fde    = modules_find;
    cfi_regs regs{};
    cfi_regs_set(&regs, DW_X86_RA, 0x1030);
    cfi_regs_set(&regs, DW_X86_RSP, 0x4000);
    cfi_frame inner, f, outer;
    cfi_frame_start(&inner, &regs);
    ASSERT_EQ(cfi_step(&u, &inner, &f), CFI_OK);
    EXPECT_EQ(f.pc, 0x1020u);
    ASSERT_EQ(cfi_step(&u, &f, &outer), CFI_OK);  // with f's CFA=RSP+32
    EXPECT_EQ(f.cfa, 0x4008u + 32);
    EXPECT_EQ(outer.pc, 0x7000u);
}

#if defined(__linux__) && defined(__x86_64__) && !defined(__OPTIMIZE__)

// The test program's own stack, unwound with the .eh_frame_hdr and .eh_frame the host's compiler made for it.
struct Captured
{ uint64_t rip, rsp, rbp, rbx, r12, r13, r14, r15; };

Captured          captured;
uint64_t          returns[3];
uint64_t          frame_pointers[3];
volatile uint64_t sink;
void (*leaf_action)();  // Walks the stack while the frames are still there.

extern "C" __attribute__((noinline)) void unwind_leaf()
{
    returns[0]        = (uint64_t)__builtin_return_address(0);
    frame_pointers[0] = (uint64_t)__builtin_frame_address(0);
    asm volatile("lea 0(%%rip), %%rax\n\t"
                 "mov %%rax, %0\n\t"
                 "mov %%rsp, %1\n\t"
                 "mov %%rbp, %2\n\t"
                 "mov %%rbx, %3\n\t"
                 "mov %%r12, %4\n\t"
                 "mov %%r13, %5\n\t"
                 "mov %%r14, %6\n\t"
                 "mov %%r15, %7"
                 : "=m"(captured.rip), "=m"(captured.rsp), "=m"(captured.rbp), "=m"(captured.rbx), "=m"(captured.r12),
                   "=m"(captured.r13), "=m"(captured.r14), "=m"(captured.r15)
                 :
                 : "rax", "memory");
    leaf_action();
}

extern "C" __attribute__((noinline)) void unwind_middle()
{
    returns[1]        = (uint64_t)__builtin_return_address(0);
    frame_pointers[1] = (uint64_t)__builtin_frame_address(0);
    unwind_leaf();
    sink = sink + 1;
}

extern "C" __attribute__((noinline)) void unwind_outer()
{
    returns[2]        = (uint64_t)__builtin_return_address(0);
    frame_pointers[2] = (uint64_t)__builtin_frame_address(0);
    unwind_middle();
    sink = sink + 1;
}

struct Self
{ cfi_table table{}; };

int find_self(struct dl_phdr_info *info, size_t, void *data)
{
    auto *self            = static_cast<Self *>(data);
    // The first object is the program.
    const ElfW(Phdr) *hdr = nullptr;
    for(int i = 0; i < info->dlpi_phnum; i++)
        if(info->dlpi_phdr[i].p_type == PT_GNU_EH_FRAME) hdr = &info->dlpi_phdr[i];
    if(!hdr) return 1;
    uint64_t hdr_address = info->dlpi_addr + hdr->p_vaddr;
    auto    *bytes       = reinterpret_cast<const uint8_t *>(hdr_address);
    if(bytes[0] != 1 || bytes[1] != 0x1B) return 1;
    int32_t rel;
    memcpy(&rel, bytes + 4, 4);
    uint64_t eh  = hdr_address + 4 + (int64_t)rel;
    // The .eh_frame runs at most to the end of the segment that holds it.
    uint64_t end = 0;
    for(int i = 0; i < info->dlpi_phnum; i++)
    {
        const ElfW(Phdr) &p = info->dlpi_phdr[i];
        uint64_t start      = info->dlpi_addr + p.p_vaddr;
        if(p.p_type == PT_LOAD && eh >= start && eh < start + p.p_memsz) end = start + p.p_memsz;
    }
    self->table.data        = reinterpret_cast<const uint8_t *>(eh);
    self->table.size        = end - eh;
    self->table.eh          = true;
    self->table.address     = eh;
    self->table.hdr         = bytes;
    self->table.hdr_size    = hdr->p_memsz;
    self->table.hdr_address = hdr_address;
    self->table.data_base   = hdr_address;
    return 1;
}

bool self_read(void *, uint64_t address, void *buffer, size_t size)
{
    memcpy(buffer, reinterpret_cast<const void *>(address), size);
    return true;
}

bool self_find(void *user, uint64_t pc, const cfi_table **table, cfi_fde *fde)
{
    auto *self = static_cast<Self *>(user);
    *table     = &self->table;
    return cfi_find_fde(&self->table, pc, fde) == CFI_OK;
}

bool no_find(void *, uint64_t, const cfi_table **, cfi_fde *) { return false; }

Self *walked;
bool  walk_with_cfi;

void walk_from_leaf()
{
    Self        &self = *walked;
    bool         cfi  = walk_with_cfi;
    cfi_unwinder u{};
    u.user        = &self;
    u.read_memory = self_read;
    u.find_fde    = cfi ? self_find : no_find;
    u.preserved   = CFI_PRESERVED_SYSV;
    cfi_regs regs{};
    cfi_regs_set(&regs, DW_X86_RA, captured.rip);
    cfi_regs_set(&regs, DW_X86_RSP, captured.rsp);
    cfi_regs_set(&regs, DW_X86_RBP, captured.rbp);
    cfi_regs_set(&regs, DW_X86_RBX, captured.rbx);
    cfi_regs_set(&regs, 12, captured.r12);
    cfi_regs_set(&regs, 13, captured.r13);
    cfi_regs_set(&regs, 14, captured.r14);
    cfi_regs_set(&regs, 15, captured.r15);
    cfi_frame frames[4];
    cfi_frame_start(&frames[0], &regs);
    for(int i = 0; i < 3; i++)
    {
        ASSERT_EQ(cfi_step(&u, &frames[i], &frames[i + 1]), CFI_OK) << i;
        EXPECT_EQ(frames[i + 1].kind, cfi ? CFI_FRAME_CFI : CFI_FRAME_FRAME_POINTER);
        EXPECT_EQ(frames[i + 1].pc, returns[i]) << i;
        EXPECT_EQ(frames[i].cfa, frame_pointers[i] + 16) << i;
        uint64_t rbp;
        if(i < 2)
        {
            ASSERT_TRUE(cfi_regs_get(&frames[i + 1].regs, DW_X86_RBP, &rbp));
            EXPECT_EQ(rbp, frame_pointers[i + 1]) << i;
        }
    }
}

void walk_self(Self &self, bool cfi)
{
    walked        = &self;
    walk_with_cfi = cfi;
    leaf_action   = walk_from_leaf;
    unwind_outer();
}

TEST(CfiUnwind, TheTestsOwnStack)
{
    Self self;
    dl_iterate_phdr(find_self, &self);
    ASSERT_NE(self.table.data, nullptr);
    walk_self(self, true);  // through .eh_frame_hdr
    ASSERT_EQ(cfi_table_index(&self.table), CFI_OK);
    EXPECT_GT(self.table.index_count, 10u);
    walk_self(self, true);  // through the index
    cfi_table_free(&self.table);
    self.table.hdr = nullptr;
    walk_self(self, true);   // by reading every entry
    walk_self(self, false);  // by the frame pointers alone
}

#endif

}  // namespace