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
 * @file hw_memory_tests.cpp
 * @brief The hardware model's memory: the BIOS's data in each mode, PEEK, POKE and DEF SEG, the text memory, the
 *        program's variables and strings, BSAVE and BLOAD, against what QBasic 1.1 gave (qbasic/HW1.BAS, HW2.BAS).
 */

#include <gtest/gtest.h>

#include "hw_helpers.h"

namespace
{
#include "hw_bda_expected.inc"

/** Compares the BIOS's data with QBasic's, but the timer's ticks and the bytes QEMU's VGA BIOS keeps for itself. */
void expect_bda(HwMachine &m, const uint8_t *expected, const char *scene)
{
    for(int i = 0; i < 256; i++)
    {
        if((i >= 0x6C && i <= 0x6F) || i == 0xBC || i == 0xBD) continue;
        EXPECT_EQ(m.peek(0x40, (uint16_t)i), expected[i]) << scene << " at 0040:" << std::hex << i;
    }
}

/** LOCATE row, col: PRINT text; as the measuring program did. */
void print_at(HwMachine &m, int row, int col, const char *text)
{
    ASSERT_EQ(rbs_locate(&m.c, true, row, true, col, false, 0, false, 0, false, 0), RB_OK);
    rbs_write(&m.c, (const uint8_t *)text, strlen(text));
}
}  // namespace

TEST(HwMemory, BiosDataInEachMode)
{
    struct
    {
        int            mode;
        const uint8_t *bda;
    } scenes[] = {
        { 0,  bda_mode0},
        { 1,  bda_mode1},
        { 2,  bda_mode2},
        { 7,  bda_mode7},
        { 8,  bda_mode8},
        { 9,  bda_mode9},
        {10, bda_mode10},
        {11, bda_mode11},
        {12, bda_mode12},
        {13, bda_mode13}
    };

    HwMachine m;
    for(auto &s : scenes)
    {
        m.screen(s.mode);
        print_at(m, 3, 5, "X");
        expect_bda(m, s.bda, ("SCREEN " + std::to_string(s.mode)).c_str());
    }
    /* SCREEN 0 after 13 keeps its 40 columns; WIDTH 40 then. */
    m.screen(0);
    ASSERT_EQ(rbs_width(&m.c, 40, -1), RB_OK);
    print_at(m, 2, 3, "Y");
    expect_bda(m, bda_w40, "WIDTH 40");
    ASSERT_EQ(rbs_width(&m.c, 80, 43), RB_OK);
    print_at(m, 4, 6, "Y");
    expect_bda(m, bda_w80x43, "WIDTH 80, 43");
    ASSERT_EQ(rbs_width(&m.c, 80, 50), RB_OK);
    expect_bda(m, bda_w80x50, "WIDTH 80, 50");
    ASSERT_EQ(rbs_width(&m.c, 80, 25), RB_OK);
    m.screen(0, 2, 1);
    print_at(m, 5, 7, "Z");
    expect_bda(m, bda_pages21, "SCREEN 0, , 2, 1");
    m.screen(0, 0, 0);
    ASSERT_EQ(rbs_locate(&m.c, false, 0, false, 0, true, 1, true, 2, true, 5), RB_OK);
    EXPECT_EQ(m.peek(0x40, 0x60), 5);
    EXPECT_EQ(m.peek(0x40, 0x61), 2);
    m.screen(7, 3, 2);
    expect_bda(m, bda_mode7pages32, "SCREEN 7, , 3, 2");
}

TEST(HwMemory, TimerTicksFollowTheClock)
{
    HwMachine m;
    /* 05:03:07.09 is 18187.09 seconds, tick 050D72h: QBasic read 050D73h at 0040:006C when its TIMER said that. */
    m.time     = {2026, 12, 22, 5, 3, 7, 9};
    long ticks = m.peek(0x40, 0x6C) | m.peek(0x40, 0x6D) << 8 | m.peek(0x40, 0x6E) << 16;
    EXPECT_EQ(ticks, 0x050D72L);
    EXPECT_EQ(m.peek(0x40, 0x6F), 0);
}

TEST(HwMemory, KeyboardFlagsAndBuffer)
{
    HwMachine m;
    m.flags = 0x0240;
    EXPECT_EQ(m.peek(0, 0x417), 0x40);
    EXPECT_EQ(m.peek(0, 0x418), 0x02);
    /* Caps Lock on, as programs set it. */
    m.poke(0, 0x417, m.peek(0, 0x417) | 0x20);
    EXPECT_EQ(m.flags, 0x0260u);
    /* Head and tail: equal when no key waits. */
    EXPECT_EQ(m.peek(0, 0x41A), m.peek(0, 0x41C));
    m.keys = {'a', 'b'};
    EXPECT_NE(m.peek(0, 0x41A), m.peek(0, 0x41C));
    EXPECT_EQ(m.peek(0, 0x41E), 'a');
    /* DEF SEG = 0: POKE &H41A, PEEK(&H41C) empties the buffer. */
    m.poke(0, 0x41A, m.peek(0, 0x41C));
    EXPECT_TRUE(m.keys.empty());
    EXPECT_EQ(m.flushes, 1);
}

TEST(HwMemory, PeekPokeAndDefSeg)
{
    HwMachine  m;
    rb_integer v;
    /* DEF SEG takes -32768 to 65535; PEEK and POKE too, and POKE keeps the value's low byte. */
    EXPECT_EQ(rbhw_def_seg(m.hw, true, -1), RB_OK);
    EXPECT_EQ(rbhw_segment(m.hw), 0xFFFF);
    EXPECT_EQ(rbhw_def_seg(m.hw, true, 65536), RB_ERR_OVERFLOW);
    EXPECT_EQ(rbhw_def_seg(m.hw, false, 0), RB_OK);
    EXPECT_EQ(rbhw_segment(m.hw), RBHW_DGROUP);
    rbhw_def_seg(m.hw, true, 0);
    EXPECT_EQ(rbhw_peek(m.hw, 65536, &v), RB_ERR_OVERFLOW);
    EXPECT_EQ(rbhw_poke(m.hw, 0x500, 256), RB_OK);
    EXPECT_EQ(m.peek(0, 0x500), 0);
    EXPECT_EQ(rbhw_poke(m.hw, 0x500, -1), RB_OK);
    EXPECT_EQ(m.peek(0, 0x500), 255);
    /* PEEK(-1) is offset FFFFh. */
    m.poke(0, 0xFFFF, 4);
    rbhw_def_seg(m.hw, true, 0);
    EXPECT_EQ(rbhw_peek(m.hw, -1, &v), RB_OK);
    EXPECT_EQ(v, 4);
    /* FFFF:0010 is the HMA, not 0000:0000. */
    m.poke(0xFFFF, 0x20, 77);
    EXPECT_EQ(m.peek(0, 0x10), 0);
    EXPECT_EQ(m.peek(0xFFFF, 0x20), 77);
    /* The ROM's model byte, and no memory where a VGA in text has none. */
    EXPECT_EQ(m.peek(0xF000, 0xFFFE), 252);
    m.poke(0xF000, 0x1234, 1);
    EXPECT_EQ(m.peek(0xF000, 0x1234), 255);
    EXPECT_EQ(m.peek(0xA000, 0), 255);
    EXPECT_EQ(m.peek(0xA000, 100), 255);
    EXPECT_EQ(m.peek(0xB000, 0), 255);
    EXPECT_EQ(m.peek(0xC000, 0), 255);
    /* Interrupt vectors the model serves point into its ROM; others are empty. */
    EXPECT_EQ(m.peek(0, 0x33 * 4 + 3), 0xF0);
    EXPECT_EQ(m.peek(0, 0x60 * 4 + 3), 0x00);
}

TEST(HwMemory, TextMemoryIsTheConsoles)
{
    HwMachine m;
    rbs_write(&m.c, (const uint8_t *)"AB", 2);
    EXPECT_EQ(m.peek(0xB800, 0), 'A');
    EXPECT_EQ(m.peek(0xB800, 1), 7);
    EXPECT_EQ(m.peek(0xB800, 2), 'B');
    m.poke(0xB800, 160, 'C');
    m.poke(0xB800, 161, 0x1E);
    int ch, attr;
    ASSERT_EQ(rbs_screen_fn(&m.c, 2, 1, false, 0, &ch), RB_OK);
    ASSERT_EQ(rbs_screen_fn(&m.c, 2, 1, true, 1, &attr), RB_OK);
    EXPECT_EQ(ch, 'C');
    EXPECT_EQ(attr, 0x1E);
}

TEST(HwMemory, FortyColumnPagesAre2KApart)
{
    /* SCREEN 0 in 40 columns, page 1: QBasic printed at B800:0800, the BIOS's page size. */
    HwMachine m;
    ASSERT_EQ(rbs_width(&m.c, 40, 25), RB_OK);
    m.screen(0, 1, 0);
    ASSERT_EQ(rbs_cls(&m.c, -1), RB_OK);
    rbs_write(&m.c, (const uint8_t *)"P1", 2);
    EXPECT_EQ(m.peek(0xB800, 0x800), 'P');
    EXPECT_EQ(m.peek(0x40, 0x4C), 0x00);
    EXPECT_EQ(m.peek(0x40, 0x4D), 0x08);
}

TEST(HwMemory, VariablesInQBasicsLayout)
{
    HwMachine  m;
    rb_integer a  = 4660;
    rb_long    l  = 0x12345678;
    rb_single  s  = 1.5f;
    rb_double  d  = -2.25;
    rbhw_block ba = {&a, 2, RBHW_BYTES, false}, bl = {&l, 4, RBHW_BYTES, false};
    rbhw_block bs = {&s, 4, RBHW_BYTES, false}, bd = {&d, 8, RBHW_BYTES, false};
    uint16_t   seg, ptr;

    struct
    {
        rbhw_block *b;
        uint8_t     bytes[8];
    } cases[] = {
        {&ba,                                     {0x34, 0x12}},
        {&bl,                         {0x78, 0x56, 0x34, 0x12}},
        {&bs,                         {0x00, 0x00, 0xC0, 0x3F}},
        {&bd, {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0xC0}}
    };

    for(auto &k : cases)
    {
        ASSERT_EQ(rbhw_varptr(m.hw, k.b, 0, &seg, &ptr), RB_OK);
        EXPECT_EQ(seg, RBHW_DGROUP);
        EXPECT_GE(ptr, RBHW_DATA_START);
        for(size_t i = 0; i < k.b->size; i++) EXPECT_EQ(m.peek(seg, (uint16_t)(ptr + i)), k.bytes[i]);
    }
    /* The same variable is where it was; another is elsewhere. */
    uint16_t seg2, ptr2;
    ASSERT_EQ(rbhw_varptr(m.hw, &ba, 0, &seg2, &ptr2), RB_OK);
    ASSERT_EQ(rbhw_varptr(m.hw, &bl, 0, &seg, &ptr), RB_OK);
    EXPECT_NE(ptr, ptr2);
    /* POKE VARPTR(A), &H21 makes A &H1221. */
    ASSERT_EQ(rbhw_varptr(m.hw, &ba, 0, &seg, &ptr), RB_OK);
    m.poke(seg, ptr, 0x21);
    EXPECT_EQ(a, 0x1221);
    /* Gone, then mapped again. */
    rbhw_release(m.hw, &a);
    ASSERT_EQ(rbhw_varptr(m.hw, &ba, 0, &seg, &ptr), RB_OK);
}

TEST(HwMemory, ArraysHaveSegmentsOfTheirOwn)
{
    HwMachine  m;
    rb_integer sa[4] = {0, 7, 0, 0};
    rbhw_block b     = {sa, sizeof(sa), RBHW_BYTES, true};
    uint16_t   seg, ptr, seg1, ptr1;
    ASSERT_EQ(rbhw_varptr(m.hw, &b, 0, &seg, &ptr), RB_OK);
    ASSERT_EQ(rbhw_varptr(m.hw, &b, 2, &seg1, &ptr1), RB_OK);
    /* QBasic: SA(0) at 7281:0000, SA(1) at 7281:0002. */
    EXPECT_GE(seg, RBHW_FAR_START);
    EXPECT_EQ(ptr, 0);
    EXPECT_EQ(seg1, seg);
    EXPECT_EQ(ptr1, 2);
    uint8_t expected[8] = {0x00, 0x00, 0x07, 0x00, 0x00, 0x00, 0x00, 0x00};
    for(int i = 0; i < 8; i++) EXPECT_EQ(m.peek(seg, (uint16_t)i), expected[i]);
    /* A second array does not overlap the first. */
    rb_long    other[3] = {};
    rbhw_block b2       = {other, sizeof(other), RBHW_BYTES, true};
    uint16_t   seg2, ptr2;
    ASSERT_EQ(rbhw_varptr(m.hw, &b2, 0, &seg2, &ptr2), RB_OK);
    EXPECT_GE(seg2 * 16, seg * 16 + 8);
    /* A frame's storage goes at once. */
    rbhw_release_range(m.hw, sa, sa + 4);
    m.poke(seg, 2, 9);
    EXPECT_EQ(sa[1], 7);
}

TEST(HwMemory, StringsAndTheirDescriptors)
{
    HwMachine m;
    rbrt_str  t{}, u{};
    ASSERT_EQ(rbrt_str_set(&m.heap, &t, "HELLO", 5), RB_OK);
    rbhw_block bt = {&t, 4, RBHW_STRINGS, false}, bu = {&u, 4, RBHW_STRINGS, false};
    uint16_t   seg, ptr;
    ASSERT_EQ(rbhw_varptr(m.hw, &bt, 0, &seg, &ptr), RB_OK);
    uint32_t sadd = rbrt_sadd(&m.heap, &t);
    ASSERT_GE(sadd, 0x8000u);
    /* T$: 05 00 and SADD; the characters at SADD. */
    EXPECT_EQ(m.peek(seg, ptr), 5);
    EXPECT_EQ(m.peek(seg, ptr + 1), 0);
    EXPECT_EQ(m.peek(seg, ptr + 2), (int)(sadd & 0xFF));
    EXPECT_EQ(m.peek(seg, ptr + 3), (int)(sadd >> 8));
    for(int i = 0; i < 5; i++) EXPECT_EQ(m.peek(RBHW_DGROUP, (uint16_t)(sadd + i)), "HELLO"[i]);
    /* POKE SADD(T$), 74 makes JELLO; POKE VARPTR(T$), 3 makes it JEL. */
    m.poke(RBHW_DGROUP, (uint16_t)sadd, 74);
    EXPECT_EQ(std::string((char *)t.data, t.len), "JELLO");
    m.poke(seg, ptr, 3);
    EXPECT_EQ(std::string((char *)t.data, t.len), "JEL");
    /* A longer length is not taken: the string's block ends where it ends. */
    m.poke(seg, ptr, 200);
    EXPECT_EQ(t.len, 3);
    /* An empty string: length 0 and SADD 0. */
    ASSERT_EQ(rbhw_varptr(m.hw, &bu, 0, &seg, &ptr), RB_OK);
    EXPECT_EQ(m.peek(seg, ptr) | m.peek(seg, ptr + 1) | m.peek(seg, ptr + 2) | m.peek(seg, ptr + 3), 0);
    /* A string array's descriptors, 4 bytes each, in DGROUP. */
    rbrt_str ds[2] = {};
    ASSERT_EQ(rbrt_str_set(&m.heap, &ds[0], "AB", 2), RB_OK);
    ASSERT_EQ(rbrt_str_set(&m.heap, &ds[1], "CDE", 3), RB_OK);
    rbhw_block bds = {ds, 8, RBHW_STRINGS, false};
    uint16_t   seg1, ptr1;
    ASSERT_EQ(rbhw_varptr(m.hw, &bds, 4, &seg1, &ptr1), RB_OK);
    EXPECT_EQ(seg1, RBHW_DGROUP);
    EXPECT_EQ(m.peek(seg1, ptr1), 3);
    uint32_t sadd1 = rbrt_sadd(&m.heap, &ds[1]);
    EXPECT_EQ(m.peek(seg1, ptr1 + 2) | m.peek(seg1, ptr1 + 3) << 8, (int)sadd1);
    EXPECT_EQ(m.peek(seg1, ptr1 - 4), 2);
    rbrt_str_free(&m.heap, &t);
    rbrt_str_free(&m.heap, &ds[0]);
    rbrt_str_free(&m.heap, &ds[1]);
}

TEST(HwMemory, BsaveAndBload)
{
    HwMachine m;
    HwFiles   f;
    /* DEF SEG = &HB800: POKE 0 to 15 with A to P: BSAVE "B1.BIN", 0, 16. */
    for(int i = 0; i < 16; i++) m.poke(0xB800, (uint16_t)i, 65 + i);
    rbhw_def_seg(m.hw, true, 0xB800);
    ASSERT_EQ(rbhw_bsave(m.hw, &f.host, &f, "B1.BIN", 0, 16), RB_OK);
    EXPECT_EQ(f.files["B1.BIN"], std::string("\xFD\x00\xB8\x00\x00\x10\x00", 7) + "ABCDEFGHIJKLMNOP");
    /* BSAVE of nothing is the header alone; of the segment's last byte, that byte. */
    rbhw_def_seg(m.hw, false, 0);
    ASSERT_EQ(rbhw_bsave(m.hw, &f.host, &f, "B3.BIN", 0, 0), RB_OK);
    EXPECT_EQ(f.files["B3.BIN"], std::string("\xFD\x8A\x42\x00\x00\x00\x00", 7));
    ASSERT_EQ(rbhw_bsave(m.hw, &f.host, &f, "B4.BIN", 65535, 1), RB_OK);
    EXPECT_EQ(f.files["B4.BIN"].substr(0, 7), std::string("\xFD\x8A\x42\xFF\xFF\x01\x00", 7));
    /* An array saved and loaded back, at an offset and where the file says. */
    rb_integer sa[4] = {0, 7, 0, 0};
    rbhw_block b     = {sa, sizeof(sa), RBHW_BYTES, true};
    uint16_t   seg, ptr;
    ASSERT_EQ(rbhw_varptr(m.hw, &b, 0, &seg, &ptr), RB_OK);
    rbhw_def_seg(m.hw, true, seg);
    ASSERT_EQ(rbhw_bsave(m.hw, &f.host, &f, "B2.BIN", ptr, 8), RB_OK);
    EXPECT_EQ(f.files["B2.BIN"].size(), 15u);
    sa[1] = 0;
    ASSERT_EQ(rbhw_bload(m.hw, &f.host, &f, "B2.BIN", true, ptr), RB_OK);
    EXPECT_EQ(sa[1], 7);
    sa[1] = 0;
    rbhw_def_seg(m.hw, true, 0xB800);
    ASSERT_EQ(rbhw_bload(m.hw, &f.host, &f, "B2.BIN", false, 0), RB_OK);
    EXPECT_EQ(sa[1], 7);
    /* Not a BSAVE file; no file. */
    f.files["TEXT.TXT"] = "HELLO, WORLD";
    EXPECT_EQ(rbhw_bload(m.hw, &f.host, &f, "TEXT.TXT", false, 0), RB_ERR_BAD_FILE_MODE);
    EXPECT_EQ(rbhw_bload(m.hw, &f.host, &f, "NONE.BIN", false, 0), RB_ERR_FILE_NOT_FOUND);
}