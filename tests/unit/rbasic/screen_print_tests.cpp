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
 * @file screen_print_tests.cpp
 * @brief The console's scenes, each played as the measuring program played it on QBasic, against what QBasic showed.
 *
 * Each scene of qbasic/SCREEN1.BAS, SCREEN2.BAS and SCREEN4.BAS is here as the statements it ran, from a console as a
 * program starts with it, with the state the scenes before it had left that it depends on.
 */

#include <functional>
#include <map>

#include <gtest/gtest.h>

#include "screen_helpers.h"

namespace
{

struct Expected
{
    const char *name;
    int         row, col;
    const char *screen;
};

const Expected expected[] = {
#include "screen_expected.inc"
};

using Scene = std::function<void(Console &)>;

std::string rep(int n, char ch) { return std::string((size_t)n, ch); }

std::string num(long v) { return (v < 0 ? "" : " ") + std::to_string(v) + " "; }

/** PRINT "A"; CHR$(n); "B";, the scenes of every control character. */
void control(Console &t, int n) { t.item("A").item(std::string(1, (char)n)).item("B"); }

void lines(Console &t, const char *prefix, int count)
{
    for(int i = 1; i <= count; i++) t.item(prefix).item(num(i)).end();
}

/** The scenes of SCREEN1.BAS after its VIEW PRINT alone: every row is the view, and keys may have texts. */
void after_view_print(Console &t) { rbs_view_print(&t.c, false, 0, 0); }

void key_texts(Console &t)
{
    t.key(1, "HELLO\r");
    t.key(2, "");
    t.key(3, "ABCDEFGHIJKLMNOPQRS");
    t.key(4, std::string("\x07x\x01", 3));
}

std::map<std::string, Scene> scenes()
{
    std::map<std::string, Scene> s;
    /* SCREEN1.BAS */
    s["T1_EXACT80NL"]   = [](Console &t) { t.line(rep(80, 'A')).line("B"); };
    s["T1_EXACT80SEMI"] = [](Console &t) { t.item(rep(80, 'A')).line("B"); };
    s["T1_STR79BC"]     = [](Console &t) { t.item(rep(79, 'A')).line("BC"); };
    s["T1_STR75LONG"]   = [](Console &t) { t.item(rep(75, 'A')).line("BCDEFGHIJ"); };
    s["T1_NUM75"]       = [](Console &t) { t.item(rep(75, 'A')).line(num(12345678)); };
    s["T1_NUM72"]       = [](Console &t) { t.item(rep(72, 'A')).line(num(1234567)); };
    s["T1_NUM71"]       = [](Console &t) { t.item(rep(71, 'A')).line(num(1234567)); };
    s["T1_NUM71SEMI"]   = [](Console &t) { t.item(rep(71, 'A')).item(num(1234567)); };
    s["T1_STR100"]      = [](Console &t) { t.line(rep(100, 'A')); };
    s["T1_STR5_160"]    = [](Console &t) { t.item(rep(5, 'A')).line(rep(160, 'B')); };
    s["T1_ZONES"]       = [](Console &t)
    {
        for(char ch = 'A'; ch < 'H'; ch++) t.item(std::string(1, ch)).comma();
        t.line("H");
    };
    s["T1_ZONEW"] = [](Console &t)
    {
        for(int n = 13; n <= 15; n++) t.item(rep(n, 'x')).comma().line("B");
    };
    s["T1_ZONEEND"] = [](Console &t)
    {
        for(int n = 55; n <= 57; n++) t.item(rep(n, 'x')).comma().line("B");
    };
    s["T1_ZONEEND2"] = [](Console &t)
    {
        for(int n = 69; n <= 71; n++) t.item(rep(n, 'x')).comma().line("B");
    };
    s["T1_ZONEEND3"] = [](Console &t)
    {
        t.item(rep(79, 'x')).comma().line("B");
        t.item(rep(80, 'x'));
        t.comma().line("B");
    };
    s["T1_ZONESEMI"] = [](Console &t)
    {
        t.item("A").comma();
        t.line("B");
    };
    s["T1_TABBACK"] = [](Console &t) { t.tab(10).item("A").tab(5).line("B"); };
    s["T1_TABSAME"] = [](Console &t) { t.tab(10).item("A").tab(11).item("B").tab(12).line("C"); };
    s["T1_TAB100"]  = [](Console &t) { t.item("x").tab(100).line("A"); };
    s["T1_TAB80"]   = [](Console &t)
    {
        t.item("x").tab(80).line("A");
        t.item("y").tab(81).line("B");
    };
    s["T1_TAB0"] = [](Console &t)
    {
        t.item("x").tab(0).line("A");
        t.item("y").tab(-5).line("B");
    };
    s["T1_TABBIG"] = [](Console &t)
    {
        t.item("x").tab(255).line("A");
        t.item("y").tab(256).line("B");
    };
    s["T1_TABHUGE"] = [](Console &t) { t.item("y").tab(32767).line("B"); };
    s["T1_TAB79"]   = [](Console &t) { t.item(rep(79, 'x')).tab(3).line("A"); };
    s["T1_TAB80X"]  = [](Console &t) { t.item(rep(80, 'x')).tab(3).line("A"); };
    s["T1_SPC"]     = [](Console &t) { t.item("x").spc(5).item("A").spc(0).line("B"); };
    s["T1_SPC78"]   = [](Console &t) { t.item(rep(78, 'x')).spc(5).line("A"); };
    s["T1_SPCBIG"]  = [](Console &t)
    {
        t.item("x").spc(85).line("A");
        t.item("y").spc(80).line("B");
        t.item("z").spc(160).line("C");
    };
    s["T1_SPCNEG"] = [](Console &t)
    {
        t.item("x").spc(-1).line("A");
        t.item("y").spc(32767).line("B");
    };
    s["T1_SPCEND"] = [](Console &t)
    {
        /* A PRINT that ends with SPC or TAB keeps its line. */
        t.item("x").spc(5);
        t.item("y").tab(5);
        t.item("z").tab(5);
        t.line("w");
    };
    s["T1_SCROLL30"] = [](Console &t) { lines(t, "L", 30); };
    s["T1_ROW24"]    = [](Console &t)
    {
        t.locate(24, 1);
        t.line("X").line("Y").line("Z");
    };
    s["T1_ROW25"] = [](Console &t)
    {
        t.locate(25, 1);
        t.line("X").line("Y");
    };
    s["T1_ROW25SEMI"] = [](Console &t)
    {
        t.locate(25, 1);
        t.item("X").item("Y");
    };
    s["T1_R25C80"] = [](Console &t)
    {
        t.locate(25, 80);
        t.item("X");
    };
    s["T1_R24C80"] = [](Console &t)
    {
        t.locate(24, 80);
        t.item("X").line("Y");
    };
    s["T1_R24FULL"] = [](Console &t)
    {
        t.locate(24, 1);
        t.line(rep(80, 'x'));
    };
    s["T1_R24OVER"] = [](Console &t)
    {
        t.locate(24, 1);
        t.line(rep(81, 'x'));
    };
    s["T1_R25OVER"] = [](Console &t)
    {
        t.locate(25, 1);
        t.line(rep(81, 'x'));
    };
    for(int n = 0; n < 32; n++) s["T1_CTL" + std::to_string(n)] = [n](Console &t) { control(t, n); };
    s["T1_TABCHR"] = [](Console &t)
    {
        t.item("ABCDEFGHIJKLMNOPQRSTUVWXYZ");
        t.locate(1, 5);
        t.item("\t").line("X");
    };
    s["T1_TABCHR78"] = [](Console &t) { t.item(rep(78, 'x')).item("\t").line("X"); };
    s["T1_CTL11B"]   = [](Console &t)
    {
        t.locate(5, 5);
        t.item("AB").item("\x0b").line("C");
    };
    s["T1_CTL10B"] = [](Console &t)
    {
        t.locate(5, 5);
        t.item("AB").item("\n").line("C");
    };
    s["T1_CTL29B"] = [](Console &t)
    {
        t.locate(5, 5);
        t.item("AB").item("\x1d").item("\x1d").item("\x1d").line("C");
    };
    s["T1_CTL29L"] = [](Console &t)
    {
        t.locate(5, 1);
        t.item("AB").item("\x1d").item("\x1d").item("\x1d").line("C");
    };
    s["T1_CTL28B"] = [](Console &t)
    {
        t.locate(5, 79);
        t.item("AB").item("\x1c").line("C");
    };
    s["T1_CTL30B"] = [](Console &t)
    {
        t.locate(1, 5);
        t.item("AB").item("\x1e").line("C");
    };
    s["T1_CTL31B"] = [](Console &t)
    {
        t.locate(25, 5);
        t.item("AB").item("\x1f").line("C");
    };
    s["T1_CTL12B"] = [](Console &t)
    {
        t.locate(5, 5);
        t.item("AB").item("\x0c").line("C");
    };
    s["T1_CLSCOLOR"] = [](Console &t)
    {
        t.color(14, 1);
        rbs_cls(&t.c, -1);
        t.item("C");
    };
    s["T1_SCROLLCOLOR"] = [](Console &t)
    {
        t.color(14, 1);
        rbs_cls(&t.c, -1);
        t.locate(25, 1);
        t.line("X").item("Y");
    };
    s["T1_SCROLLCOLOR2"] = [](Console &t)
    {
        t.color(14, 1);
        rbs_cls(&t.c, -1);
        t.color(2, 4);
        t.locate(25, 1);
        t.line("X").item("Y");
    };
    s["T1_TABCOLOR"] = [](Console &t)
    {
        t.color(14, 1);
        rbs_cls(&t.c, -1);
        t.color(2, 4);
        t.tab(5).item("X").spc(3).item("Y").comma().line("Z");
    };
    s["T1_VP"] = [](Console &t)
    {
        t.fill(false);
        rbs_view_print(&t.c, true, 5, 10);
        t.line("V");
    };
    s["T1_VPSCROLL"] = [](Console &t)
    {
        t.fill(false);
        rbs_view_print(&t.c, true, 5, 10);
        t.line("V");
        lines(t, "W", 8);
    };
    s["T1_VPCLS"] = [](Console &t)
    {
        t.fill(false);
        rbs_view_print(&t.c, true, 5, 10);
        t.line("V");
        lines(t, "W", 8);
        rbs_cls(&t.c, -1);
    };
    s["T1_VPCLS0"] = [](Console &t)
    {
        t.fill(false);
        rbs_view_print(&t.c, true, 5, 10);
        rbs_cls(&t.c, 0);
    };
    s["T1_VPCLS1"] = [](Console &t)
    {
        t.fill();
        rbs_view_print(&t.c, true, 5, 10);
        rbs_cls(&t.c, 1);
    };
    s["T1_VPCLS2"] = [](Console &t)
    {
        t.fill();
        rbs_view_print(&t.c, true, 5, 10);
        rbs_cls(&t.c, 2);
    };
    s["T1_CLS2"] = [](Console &t)
    {
        t.fill();
        rbs_cls(&t.c, 2);
    };
    s["T1_CLS1"] = [](Console &t)
    {
        t.fill();
        rbs_cls(&t.c, 1);
    };
    s["T1_VP37"] = [](Console &t)
    {
        t.fill();
        rbs_view_print(&t.c, true, 3, 7);
        t.locate(7, 1);
        t.line("a").item("b");
    };
    s["T1_KEYON"] = [](Console &t)
    {
        after_view_print(t);
        rbs_key_line(&t.c, true);
    };
    s["T1_KEYLIST"] = [](Console &t)
    {
        after_view_print(t);
        rbs_key_line(&t.c, true);
        rbs_key_list(&t.c);
    };
    s["T1_KEYSET"] = [](Console &t)
    {
        after_view_print(t);
        rbs_key_line(&t.c, true);
        rbs_cls(&t.c, -1);
        key_texts(t);
    };
    s["T1_KEYLIST2"] = [](Console &t)
    {
        after_view_print(t);
        rbs_key_line(&t.c, true);
        rbs_cls(&t.c, -1);
        key_texts(t);
        rbs_key_list(&t.c);
    };
    s["T1_KEYSCROLL"] = [](Console &t)
    {
        after_view_print(t);
        key_texts(t);
        rbs_key_line(&t.c, true);
        rbs_cls(&t.c, -1);
        t.locate(24, 1);
        t.line("X").item("Y");
    };
    s["T1_KEYCOLOR"] = [](Console &t)
    {
        after_view_print(t);
        key_texts(t);
        t.locate(24, 1);
        t.line("X").item("Y");
        t.color(14, 1);
        rbs_key_line(&t.c, false);
        rbs_key_line(&t.c, true);
    };
    s["T1_KEYOFF"] = [](Console &t)
    {
        after_view_print(t);
        key_texts(t);
        rbs_key_line(&t.c, true);
        t.locate(24, 1);
        t.line("X").item("Y");
        t.color(7, 0);
        rbs_key_line(&t.c, false);
    };
    s["T1_KEYVP"] = [](Console &t)
    {
        after_view_print(t);
        key_texts(t);
        t.locate(24, 1);
        t.line("X");
        rbs_view_print(&t.c, true, 3, 8);
        rbs_key_line(&t.c, true);
    };
    s["T1_WIDTH40"] = [](Console &t)
    {
        t.item("W80");
        EXPECT_EQ(rbs_width(&t.c, 40, -1), 0);
        t.item("AFTER");
    };
    s["T1_W40EXACT"] = [](Console &t)
    {
        rbs_width(&t.c, 40, -1);
        t.item("AFTER");
        t.line(rep(40, 'A')).line("B");
    };
    s["T1_W40KEY"] = [](Console &t)
    {
        key_texts(t);
        rbs_width(&t.c, 40, -1);
        t.item("AFTER");
        t.line(rep(40, 'A')).line("B");
        rbs_key_line(&t.c, true);
    };
    s["T1_W40ZONE"] = [](Console &t)
    {
        rbs_width(&t.c, 40, -1);
        t.item("x").comma().item("y").comma().item("z").comma().line("w");
    };
    s["T1_W4043"] = [](Console &t)
    {
        rbs_width(&t.c, 40, -1);
        EXPECT_EQ(rbs_width(&t.c, 40, 43), 0);
        t.item("x");
    };
    s["T1_W8050"] = [](Console &t)
    {
        EXPECT_EQ(rbs_width(&t.c, 80, 50), 0);
        t.item("x");
    };
    s["T1_WSAME"] = [](Console &t)
    {
        t.color(14, 1);
        rbs_view_print(&t.c, true, 3, 8);
        t.locate(5, 5);
        t.item("B");
        EXPECT_EQ(rbs_width(&t.c, 80, 25), 0);
        t.item("AFTER");
    };
    s["T1_WCHG"] = [](Console &t)
    {
        t.color(14, 1);
        t.item("B");
        EXPECT_EQ(rbs_width(&t.c, 40, -1), 0);
        t.item("AFTER");
    };

    /* SCREEN2.BAS */
    s["T2_FLAGNL"]  = [](Console &t) { t.item(rep(80, 'A')).end().line("B"); };
    s["T2_FLAGNL2"] = [](Console &t) { t.item(rep(80, 'A')).end().end().line("B"); };
    s["T2_FLAGLOC"] = [](Console &t)
    {
        t.item(rep(80, 'A'));
        t.locate(2, 1);
        t.end().line("B");
    };
    s["T2_FLAGSPC"]   = [](Console &t) { t.item(rep(80, 'A')).spc(3).line("B"); };
    s["T2_FLAGEMPTY"] = [](Console &t) { t.item(rep(80, 'A')).item("").end().line("B"); };
    s["T2_FLAGCR"]    = [](Console &t) { t.item(rep(80, 'A')).item("\r").line("B"); };
    s["T2_FLAGTABC"]  = [](Console &t) { t.item(rep(80, 'A')).item("\t").line("B"); };
    s["T2_FLAGTAB1"]  = [](Console &t) { t.item(rep(80, 'A')).tab(1).line("B"); };
    s["T2_FLAGLEFT"]  = [](Console &t) { t.item(rep(80, 'A')).item("\x1d").line("B"); };
    s["T2_TAB160"]    = [](Console &t)
    {
        t.item("x").tab(160).line("A");
        t.item("y").tab(161).line("B");
        t.item(rep(79, 'z')).tab(80).line("C");
    };
    s["T2_TAB80F"] = [](Console &t) { t.item(rep(80, 'z')).tab(80).line("C"); };
    s["T2_SPC79"]  = [](Console &t)
    {
        t.item(rep(79, 'z')).spc(1).line("C");
        t.item(rep(79, 'z')).spc(2).line("C");
    };
    s["T2_R25CR"] = [](Console &t)
    {
        t.fill();
        t.locate(25, 1);
        t.line("X");
    };
    s["T2_R25WRAP"] = [](Console &t)
    {
        t.fill();
        t.locate(25, 75);
        t.line("1234567890");
    };
    s["T2_R25DOWN"] = [](Console &t)
    {
        t.fill();
        t.locate(25, 1);
        t.item("\x1f").item("X");
    };
    s["T2_R24DOWN"] = [](Console &t)
    {
        t.fill();
        t.locate(24, 1);
        t.item("\x1f").item("X");
    };
    s["T2_R23DOWN3"] = [](Console &t)
    {
        t.fill();
        t.locate(23, 1);
        t.item("\x1f\x1f\x1f").item("X");
    };
    auto vp = [](Console &t)
    {
        t.fill();
        rbs_view_print(&t.c, true, 5, 10);
        t.locate(10, 3);
        t.item("\x1f").item("X");
        t.locate(5, 3);
        t.item("\x1e").item("Y");
    };
    s["T2_VPUPDOWN"] = vp;
    s["T2_VPLEFT"]   = [vp](Console &t)
    {
        vp(t);
        t.locate(5, 1);
        t.item("\x1d").item("Z");
    };
    auto vpright = [vp](Console &t)
    {
        vp(t);
        t.locate(5, 1);
        t.item("\x1d").item("Z");
        t.locate(10, 80);
        t.item("\x1c").item("W");
    };
    s["T2_VPRIGHT"] = vpright;
    auto vphome     = [vpright](Console &t)
    {
        vpright(t);
        t.locate(10, 1);
        t.item("\x0b").item("H");
    };
    s["T2_VPHOME"] = vphome;
    s["T2_VPFF"]   = [vphome](Console &t)
    {
        vphome(t);
        t.item("\x0c").item("F");
    };
    s["T2_VPROW25"] = [](Console &t)
    {
        t.fill();
        rbs_view_print(&t.c, true, 5, 10);
        EXPECT_EQ(t.locate(25, 1), 0);
        t.line("Q");
        EXPECT_EQ(t.locate(24, 1), RB_ERR_ILLEGAL_FUNCTION_CALL);
    };
    s["T2_VP125"] = [](Console &t)
    {
        rbs_view_print(&t.c, true, 1, 25);
        rbs_cls(&t.c, -1);
        lines(t, "L", 30);
    };
    s["T2_VPRESET"] = [](Console &t)
    {
        rbs_view_print(&t.c, true, 1, 25);
        rbs_cls(&t.c, -1);
        lines(t, "L", 30);
        rbs_view_print(&t.c, false, 0, 0);
        lines(t, "M", 30);
    };
    s["T2_VP124CLS2"] = [](Console &t)
    {
        t.fill();
        rbs_view_print(&t.c, true, 1, 24);
        rbs_cls(&t.c, 2);
    };
    s["T2_VPNONECLS2"] = [](Console &t)
    {
        t.fill();
        rbs_view_print(&t.c, false, 0, 0);
        rbs_cls(&t.c, 2);
    };
    s["T2_VP124CLS"] = [](Console &t)
    {
        t.fill();
        rbs_view_print(&t.c, true, 1, 24);
        rbs_cls(&t.c, -1);
    };
    s["T2_VP125CLS2"] = [](Console &t)
    {
        t.fill();
        rbs_view_print(&t.c, true, 1, 25);
        rbs_cls(&t.c, 2);
    };
    s["T2_CLSM1"] = [](Console &t)
    {
        t.fill();
        EXPECT_EQ(rbs_cls(&t.c, -1), 0);
    };
    s["T2_CLS1"] = [](Console &t)
    {
        t.fill();
        EXPECT_EQ(rbs_cls(&t.c, 1), 0);
    };
    s["T2_KEYON30"] = [](Console &t)
    {
        after_view_print(t);
        rbs_cls(&t.c, -1);
        rbs_key_line(&t.c, true);
        lines(t, "K", 30);
    };
    s["T2_KEYON23"] = [](Console &t)
    {
        after_view_print(t);
        rbs_key_line(&t.c, true);
        rbs_cls(&t.c, -1);
        t.locate(23, 1);
        t.line("X").line("Y").line("Z").line("W");
    };
    s["T2_KEYON25"] = [](Console &t)
    {
        after_view_print(t);
        rbs_key_line(&t.c, true);
        rbs_cls(&t.c, -1);
        t.locate(25, 1);
        t.line("X");
    };
    s["T2_KEYCLS2"] = [](Console &t)
    {
        t.fill();
        rbs_key_line(&t.c, true);
        rbs_cls(&t.c, 2);
    };
    s["T2_KEYCLS"] = [](Console &t)
    {
        t.fill();
        rbs_key_line(&t.c, true);
        rbs_cls(&t.c, -1);
    };
    s["T2_KEYVPCLS"] = [](Console &t)
    {
        t.fill();
        rbs_key_line(&t.c, true);
        rbs_view_print(&t.c, true, 5, 10);
        rbs_cls(&t.c, -1);
    };
    s["T2_KEYLIST12"] = [](Console &t)
    {
        t.key(30, "eleven");
        t.key(31, "twelve");
        rbs_key_list(&t.c);
    };
    s["T2_KEYON10"] = [](Console &t)
    {
        after_view_print(t);
        t.key(10, "1234567");
        rbs_key_line(&t.c, true);
    };
    auto key43 = [](Console &t)
    {
        t.key(10, "1234567");
        rbs_width(&t.c, 80, 43);
        rbs_key_line(&t.c, true);
    };
    s["T2_KEY43"] = key43;
    s["T2_SCR43"] = [key43](Console &t)
    {
        key43(t);
        lines(t, "Q", 50);
        EXPECT_EQ(t.locate(43, 1), RB_ERR_ILLEGAL_FUNCTION_CALL);
        EXPECT_EQ(t.locate(44, 1), RB_ERR_ILLEGAL_FUNCTION_CALL);
    };
    s["T2_SCR43OFF"] = [](Console &t)
    {
        rbs_width(&t.c, 80, 43);
        lines(t, "Q", 50);
    };
    s["T2_WIDTHVP"] = [](Console &t)
    {
        rbs_width(&t.c, 80, 43);
        rbs_view_print(&t.c, true, 3, 5);
        rbs_width(&t.c, 80, 25);
        EXPECT_EQ(rbs_csrlin(&t.c), 1);
        lines(t, "V", 30);
    };
    s["T2_W40C"] = [](Console &t)
    {
        t.color(14, 1);
        rbs_width(&t.c, 40, -1);
        t.color(7, 0);
    };
    s["T2_W8050B"] = [](Console &t)
    {
        rbs_width(&t.c, 40, -1);
        EXPECT_EQ(rbs_width(&t.c, -1, 50), 0);
        EXPECT_EQ(rbs_width(&t.c, 80, -1), 0);
        t.item("x");
    };
    s["T2_NUMS"] = [](Console &t)
    {
        t.item(num(1)).item(num(-2)).item(" 3.5 ").item("A").line(" 1E+20 ");
        t.item(num(1)).comma().item(num(-2)).comma().line("x");
    };

    /* SCREEN4.BAS */
    s["T4_RIGHT80"] = [](Console &t)
    {
        t.locate(5, 80);
        t.item("\x1c").item("A");
        t.locate(24, 80);
        t.item("\x1c").item("B");
    };
    s["T4_RIGHT2580"] = [](Console &t)
    {
        t.locate(5, 80);
        t.item("\x1c").item("A");
        t.locate(24, 80);
        t.item("\x1c").item("B");
        rbs_view_print(&t.c, false, 0, 0);
        t.locate(25, 80);
        t.item("\x1c").item("C");
    };
    s["T4_LEFT11"] = [](Console &t)
    {
        t.locate(1, 1);
        t.item("\x1d").item("D");
    };
    auto again = [](Console &t)
    {
        t.color(14, 1);
        rbs_cls(&t.c, -1);
        t.locate(5, 5);
        t.item("X");
        rbs_view_print(&t.c, true, 3, 8);
        rbs_key_line(&t.c, true);
        EXPECT_EQ(rbs_screen(&t.c, 0, -1, -1), 0);
    };
    s["T4_S0AGAIN"]  = again;
    s["T4_S0AGAINY"] = [again](Console &t)
    {
        again(t);
        t.item("Y");
    };
    s["T4_FROMGFX"] = [](Console &t)
    {
        t.color(14, 1);
        t.locate(5, 5);
        t.item("X");
        EXPECT_EQ(rbs_screen(&t.c, 12, -1, -1), 0);
        EXPECT_EQ(rbs_csrlin(&t.c), 1);
        EXPECT_EQ(rbs_screen(&t.c, 0, -1, -1), 0);
        EXPECT_EQ(rbs_csrlin(&t.c), 1);
        t.item("Y");
    };
    return s;
}

}  // namespace

TEST(RbasicScreen, ScenesAsQBasicShowedThem)
{
    auto all = scenes();
    for(const Expected &e : expected)
    {
        SCOPED_TRACE(e.name);
        auto it = all.find(e.name);
        ASSERT_NE(it, all.end()) << "no scene for " << e.name;
        Console t;
        it->second(t);
        EXPECT_EQ(t.dump(), e.screen);
        EXPECT_EQ(rbs_csrlin(&t.c), e.row);
        EXPECT_EQ(rbs_pos(&t.c), e.col);
    }
    EXPECT_EQ(all.size(), sizeof(expected) / sizeof(expected[0]));
}