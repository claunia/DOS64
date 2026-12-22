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
 * @file hw_cpu_tests.cpp
 * @brief CALL ABSOLUTE: QBasic's calling convention, the 8086's instructions, the BIOS, DOS and mouse services, and
 *        what the model refuses, with the routines qbasic/HW2.BAS and HW4.BAS ran on QBasic 1.1.
 */

#include <gtest/gtest.h>

#include "hw_helpers.h"

namespace
{
/** HwMachine code in an array of its own, as programs keep it, run with CALL ABSOLUTE. */
struct Code
{
    std::vector<uint8_t> bytes = std::vector<uint8_t>(512, 0x90);
    rbhw_block           block{};
    uint16_t             seg = 0, ptr = 0;

    Code(HwMachine &m, std::initializer_list<int> code)
    {
        size_t i = 0;
        for(int b : code) bytes[i++] = (uint8_t)b;
        block = {bytes.data(), bytes.size(), RBHW_BYTES, true};
        EXPECT_EQ(rbhw_varptr(m.hw, &block, 0, &seg, &ptr), RB_OK);
    }

    int call(HwMachine &m, std::vector<rbhw_arg> args = {})
    {
        rbhw_def_seg(m.hw, true, seg);
        int err = rbhw_call_absolute(m.hw, ptr, args.size(), args.data());
        rbhw_def_seg(m.hw, false, 0);
        return err;
    }
};

/** A variable in DGROUP, passed by its near address. */
struct Var
{
    rbhw_block block;

    explicit Var(void *p, size_t size) : block{p, size, RBHW_BYTES, false} {}

    rbhw_arg arg() const { return {&block, 0, block.size}; }
};

/* HW4.BAS's routine that passes INT 33h's AX, BX, CX and DX from and to four variables. */
const std::initializer_list<int> mouse_code = {85, 137, 229, 139, 94,  12,  139, 7,   80, 139, 94,  10, 139, 15,
                                               81, 139, 94,  8,   139, 15,  139, 94,  6,  139, 23,  91, 88,  205,
                                               51, 83,  139, 94,  12,  137, 7,   139, 94, 8,   137, 15, 139, 94,
                                               6,  137, 23,  88,  139, 94,  10,  137, 7,  93,  202, 8,  0};
}  // namespace

TEST(HwCpu, QBasicsCallingConvention)
{
    HwMachine             m;
    /* HW4.BAS: eight variables, the first pushed first; DS, SS, SP, BP, CS, ES, the return's IP and CS. */
    Code                  c(m, {85,  137, 229, 139, 94, 20,  140, 31, 139, 94, 18,  140, 23, 139, 94,  16,  137, 39,
                                139, 94,  14,  137, 47, 139, 94,  12, 140, 15, 139, 94,  10, 140, 7,   139, 70,  2,
                                139, 94,  8,   137, 7,  139, 70,  4,  139, 94, 6,   137, 7,  93,  202, 16,  0});
    rb_integer            r[8] = {};
    std::vector<Var>      vars;
    std::vector<rbhw_arg> args;
    vars.reserve(8);
    for(auto &x : r) vars.emplace_back(&x, 2);
    for(auto &v : vars) args.push_back(v.arg());
    ASSERT_EQ(c.call(m, args), RB_OK);
    EXPECT_EQ((uint16_t)r[0], RBHW_DGROUP);  // DS
    EXPECT_EQ((uint16_t)r[1], RBHW_DGROUP);  // SS
    EXPECT_EQ(r[2], r[3]);                   // SP and BP after PUSH BP: MOV BP, SP
    EXPECT_EQ((uint16_t)r[2], RBHW_STACK_TOP - 16 - 4 - 2);
    EXPECT_EQ((uint16_t)r[4], c.seg);  // CS: DEF SEG's
    /* HW2.BAS: X - Y into X, the first argument the deeper one. */
    Code       sub(m, {85, 137, 229, 139, 94, 8, 139, 7, 139, 94, 6, 43, 7, 139, 94, 8, 137, 7, 93, 202, 4, 0});
    rb_integer x = 100, y = 30;
    Var        vx(&x, 2), vy(&y, 2);
    ASSERT_EQ(sub.call(m, {vx.arg(), vy.arg()}), RB_OK);
    EXPECT_EQ(x, 70);
    EXPECT_EQ(y, 30);
    /* HW4.BAS: a string passes its descriptor, whose second word is SADD. */
    Code     str(m, {85, 137, 229, 139, 94, 8, 139, 71, 2, 139, 94, 6, 137, 7, 93, 202, 4, 0});
    rbrt_str t{};
    ASSERT_EQ(rbrt_str_set(&m.heap, &t, "QWERTY", 6), RB_OK);
    rbhw_block bt = {&t, 4, RBHW_STRINGS, false};
    rb_integer r0 = 0;
    Var        v0(&r0, 2);
    ASSERT_EQ(str.call(m,
                       {
                           {&bt, 0, 4},
                           v0.arg()
    }),
              RB_OK);
    EXPECT_EQ((uint16_t)r0, rbrt_sadd(&m.heap, &t));
    rbrt_str_free(&m.heap, &t);
}

TEST(HwCpu, AnArraysElementGoesThroughATemporary)
{
    HwMachine  m;
    Code       c(m, {85, 137, 229, 139, 94, 6, 0xC7, 0x07, 0xD2, 0x04, 93, 202, 2, 0});
    rb_integer a[3] = {1, 2, 3};
    rbhw_block b    = {a, sizeof(a), RBHW_BYTES, true};
    ASSERT_EQ(c.call(m,
                     {
                         {&b, 2, 2}
    }),
              RB_OK);
    EXPECT_EQ(a[0], 1);
    EXPECT_EQ(a[1], 1234);
    EXPECT_EQ(a[2], 3);
}

TEST(HwCpu, Instructions)
{
    HwMachine m;
    /* MUL, DIV, ADD's flags, SAR, ROL by CL, into a 12-byte record. */
    Code      c(m, {0x55, 0x89, 0xE5, 0x8B, 0x5E, 0x06, 0xB8, 0xE8, 0x03, 0xB9, 0x07, 0x00, 0xF7, 0xE1, 0x89, 0x07,
                    0xB8, 0x0F, 0x27, 0x31, 0xD2, 0xB9, 0x64, 0x00, 0xF7, 0xF1, 0x89, 0x47, 0x02, 0x89, 0x57, 0x04,
                    0xB0, 0xFF, 0x04, 0x01, 0x9C, 0x58, 0x89, 0x47, 0x06, 0xB8, 0xFE, 0xFF, 0xD1, 0xF8, 0x89, 0x47,
                    0x08, 0xB1, 0x04, 0xB8, 0x34, 0x12, 0xD3, 0xC0, 0x89, 0x47, 0x0A, 0x5D, 0xCA, 0x02, 0x00});
    uint16_t  rec[6] = {};
    Var       v(rec, sizeof(rec));
    ASSERT_EQ(c.call(m, {v.arg()}), RB_OK);
    EXPECT_EQ(rec[0], 7000);
    EXPECT_EQ(rec[1], 99);
    EXPECT_EQ(rec[2], 99);
    EXPECT_EQ(rec[3], 0x0257);  // CF, PF, AF, ZF, and IF
    EXPECT_EQ(rec[4], 0xFFFF);
    EXPECT_EQ(rec[5], 0x2341);
    /* A fill of the text memory with REP STOSW. */
    Code fill(m,
              {0xB8, 0x00, 0xB8, 0x8E, 0xC0, 0x31, 0xFF, 0xB9, 0x0A, 0x00, 0xB8, 0x41, 0x1E, 0xFC, 0xF3, 0xAB, 0xCB});
    ASSERT_EQ(fill.call(m), RB_OK);
    for(int i = 0; i < 10; i++)
    {
        EXPECT_EQ(m.c.vram[i * 2], 'A');
        EXPECT_EQ(m.c.vram[i * 2 + 1], 0x1E);
    }
    EXPECT_EQ(m.c.vram[20], ' ');
}

TEST(HwCpu, Services)
{
    HwMachine m;
    /* INT 10h's teletype, then INT 21h's string, from the code's own segment. */
    Code print(m, {0xB4, 0x0E, 0xB0, 0x51, 0xCD, 0x10, 0x0E, 0x1F, 0xB4, 0x09, 0xBA, 0x10, 0x00, 0xCD, 0x21, 0xCB, 'H',
                   'I', '$'});
    ASSERT_EQ(print.call(m), RB_OK);
    EXPECT_EQ(m.c.vram[0], 'Q');
    EXPECT_EQ(m.c.vram[2], 'H');
    EXPECT_EQ(m.c.vram[4], 'I');
    EXPECT_EQ(m.c.cursor_col[0], 4);
    /* INT 16h: a key, and an extended one. */
    Code       key(m, {0x55, 0x89, 0xE5, 0x8B, 0x5E, 0x06, 0xB4, 0x00, 0xCD, 0x16, 0x89, 0x07, 0x5D, 0xCA, 0x02, 0x00});
    rb_integer k = 0;
    Var        vk(&k, 2);
    m.keys = {'k', RBS_KEY_UP};
    ASSERT_EQ(key.call(m, {vk.arg()}), RB_OK);
    EXPECT_EQ(k, 0x006B);
    ASSERT_EQ(key.call(m, {vk.arg()}), RB_OK);
    EXPECT_EQ(k, 0x4800);
    /* INT 1Ah: the ticks since midnight. */
    Code ticks(m, {0x55, 0x89, 0xE5, 0x8B, 0x5E, 0x06, 0xB4, 0x00, 0xCD, 0x1A, 0x89, 0x17, 0x89, 0x4F, 0x02, 0x5D, 0xCA,
                   0x02, 0x00});
    uint16_t t[2] = {};
    Var      vt(t, sizeof(t));
    ASSERT_EQ(ticks.call(m, {vt.arg()}), RB_OK);
    EXPECT_EQ(t[0], 0x0D72);
    EXPECT_EQ(t[1], 0x0005);
    /* INT 10h's palette: a DAC colour, and blinking off. */
    Code pal(m, {0xB8, 0x10, 0x10, 0xBB, 0x05, 0x00, 0xB6, 0x3F, 0xB5, 0x00, 0xB1,
                 0x00, 0xCD, 0x10, 0xB8, 0x03, 0x10, 0xB3, 0x00, 0xCD, 0x10, 0xCB});
    EXPECT_TRUE(rbhw_blink(m.hw));
    ASSERT_EQ(pal.call(m), RB_OK);
    EXPECT_EQ(rbhw_rgb(m.hw, 5, false), 0xFF0000u);
    EXPECT_FALSE(rbhw_blink(m.hw));
}

TEST(HwCpu, MouseThroughInt33)
{
    HwMachine  m;
    Code       c(m, mouse_code);
    rb_integer ax = 0, bx = 0, cx = 0, dx = 0;
    Var        vax(&ax, 2), vbx(&bx, 2), vcx(&cx, 2), vdx(&dx, 2);
    auto       call = [&](int a, int b, int x, int y)
    {
        ax = (rb_integer)a;
        bx = (rb_integer)b;
        cx = (rb_integer)x;
        dx = (rb_integer)y;
        ASSERT_EQ(c.call(m, {vax.arg(), vbx.arg(), vcx.arg(), vdx.arg()}), RB_OK);
    };
    /* No mouse: reset says so. */
    call(0, 0, 0, 0);
    EXPECT_EQ(ax, 0);
    m.mouse_buttons = 2;
    call(0, 0, 0, 0);
    EXPECT_EQ((uint16_t)ax, 0xFFFF);
    EXPECT_EQ(bx, 2);
    call(0x24, 0, 0, 0);
    EXPECT_EQ(bx, 0x0705);
    EXPECT_EQ(cx, 0x0400);

    /* What the driver gave in each mode: its centre, its corner, and 13 in its steps. */
    struct
    {
        int mode, start_x, start_y, max_x, max_y, x13, y13;
    } modes[] = {
        { 0, 320,  96, 632, 192,  8,  8},
        { 1, 320, 100, 638, 199, 12, 13},
        { 2, 320, 100, 639, 199, 13, 13},
        { 7, 320, 100, 638, 199, 12, 13},
        { 8, 320, 100, 639, 199, 13, 13},
        { 9, 320, 175, 639, 349, 13, 13},
        {10, 320, 175, 639, 349, 13, 13},
        {11, 320, 240, 639, 479, 13, 13},
        {12, 320, 240, 639, 479, 13, 13},
        {13, 320, 100, 638, 199, 12, 13}
    };

    for(auto &k : modes)
    {
        m.screen(k.mode);
        call(3, 0, 0, 0);
        EXPECT_EQ(cx, k.start_x) << k.mode;
        EXPECT_EQ(dx, k.start_y) << k.mode;
        call(4, 0, 5000, 5000);
        call(3, 0, 0, 0);
        EXPECT_EQ(cx, k.max_x) << k.mode;
        EXPECT_EQ(dx, k.max_y) << k.mode;
        call(4, 0, 13, 13);
        call(3, 0, 0, 0);
        EXPECT_EQ(cx, k.x13) << k.mode;
        EXPECT_EQ(dx, k.y13) << k.mode;
    }
    /* A range: 100 to 200 across, and the pointer put at 5 goes to 100, in steps of 8. */
    m.screen(0);
    call(7, 0, 100, 200);
    call(4, 0, 5, 5);
    call(3, 0, 0, 0);
    EXPECT_EQ(cx, 96);
    EXPECT_EQ(dx, 0);
    /* The host's pointer in pixels of SCREEN 12; a press counted, its place kept. */
    m.screen(12);
    call(3, 0, 0, 0);
    EXPECT_EQ(m.mx, 320);
    EXPECT_EQ(m.my, 240);
    m.mx = 100;
    m.my = 50;
    m.mb = 1;
    call(3, 0, 0, 0);
    EXPECT_EQ(bx, 1);
    EXPECT_EQ(cx, 100);
    EXPECT_EQ(dx, 50);
    m.mb = 0;
    rbhw_poll(m.hw);
    call(5, 0, 0, 0);
    EXPECT_EQ(ax, 0);
    EXPECT_EQ(bx, 1);
    EXPECT_EQ(cx, 100);
    EXPECT_EQ(dx, 50);
    call(5, 0, 0, 0);
    EXPECT_EQ(bx, 0);
    call(6, 0, 0, 0);
    EXPECT_EQ(bx, 1);
    /* Show and hide reach the host once each way. */
    m.shows.clear();
    call(1, 0, 0, 0);
    call(1, 0, 0, 0);
    call(2, 0, 0, 0);
    ASSERT_EQ(m.shows.size(), 2u);
    EXPECT_TRUE(m.shows[0]);
    EXPECT_FALSE(m.shows[1]);
}

TEST(HwCpu, WhatTheModelRefuses)
{
    HwMachine m;
    /* An 80386's operand size prefix, an 8087's instruction, an interrupt nothing serves, ending the program. */
    Code      i386(m, {0x66, 0xB8, 0x00, 0x00, 0x00, 0x00, 0xCB});
    Code      fpu(m, {0xD9, 0xE8, 0xCB});
    Code      nothing(m, {0xCD, 0x60, 0xCB});
    Code      leave(m, {0xB8, 0x00, 0x4C, 0xCD, 0x21, 0xCB});
    EXPECT_EQ(i386.call(m), RB_ERR_ADVANCED_FEATURE);
    EXPECT_EQ(fpu.call(m), RB_ERR_ADVANCED_FEATURE);
    EXPECT_EQ(nothing.call(m), RB_ERR_ADVANCED_FEATURE);
    EXPECT_EQ(leave.call(m), RB_ERR_ADVANCED_FEATURE);
    /* A division by zero is QBasic's answer to INT 0. */
    Code div(m, {0x31, 0xC9, 0xF7, 0xF1, 0xCB});
    EXPECT_EQ(div.call(m), RB_ERR_DIVISION_BY_ZERO);
    /* A vector the program sets itself is taken. */
    Code hook(m, {0x0E, 0x1F, 0xBA, 0x0E, 0x00, 0xB8, 0x60, 0x25, 0xCD, 0x21,
                  0xCD, 0x60, 0xCB, 0x90, 0xC6, 0x06, 0x00, 0x01, 0x07, 0xCF});
    ASSERT_EQ(hook.call(m), RB_OK);
    EXPECT_EQ(m.peek(hook.seg, 0x100), 7);
    /* A loop that never ends stops at Ctrl+Break. */
    Code loop(m, {0xEB, 0xFE});
    m.break_after = true;
    EXPECT_EQ(loop.call(m), RBHW_BREAK);
}