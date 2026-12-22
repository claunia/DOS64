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
 * @file io_text.cpp
 * @brief Tests of PRINT #, WRITE #, INPUT #, LINE INPUT # and INPUT$ against the files QBasic 1.1 wrote and the items
 *        it read from files holding each case.
 */

#include "io_helpers.h"

#include <vector>

namespace
{
TEST_F(RbasicIo, WriteFormsNumbersAndStrings)
{
    ASSERT_EQ(open("W.TXT", RBIO_OUTPUT, 1), RB_OK);
    rbrt_num nums[] = {I(1), I(-1), S(1.5), S(1e20f), D(1e20), D(.1), S1(1.0 / 3)};
    for(auto n : nums) EXPECT_EQ(rbio_write_number(&h.io, 1, n, false), RB_OK);
    EXPECT_EQ(rbio_write_string(&h.io, 1, (const uint8_t *)"a", 1, false), RB_OK);
    EXPECT_EQ(rbio_write_string(&h.io, 1, nullptr, 0, false), RB_OK);
    rbrt_num more[] = {I(32767), I(-32768), L(2147483647), S(1e-5f), I(0), S(-.5f)};
    for(size_t i = 0; i < 6; i++) EXPECT_EQ(rbio_write_number(&h.io, 1, more[i], i == 5), RB_OK);
    EXPECT_EQ(rbio_write_string(&h.io, 1, (const uint8_t *)"x", 1, false), RB_OK);
    EXPECT_EQ(rbio_write_string(&h.io, 1, (const uint8_t *)"y", 1, true), RB_OK);
    rbrt_num last[] = {D(1.0 / 3), S(100000), D(12345678), D(1e16)};
    for(size_t i = 0; i < 4; i++) EXPECT_EQ(rbio_write_number(&h.io, 1, last[i], i == 3), RB_OK);
    EXPECT_EQ(rbio_write_string(&h.io, 1, (const uint8_t *)"a", 1, true), RB_OK);
    EXPECT_EQ(rbio_write_newline(&h.io, 1), RB_OK);
    EXPECT_EQ(rbio_write_string(&h.io, 1, (const uint8_t *)"a\"b", 3, false), RB_OK);
    EXPECT_EQ(rbio_write_string(&h.io, 1, (const uint8_t *)"\r", 1, false), RB_OK);
    EXPECT_EQ(rbio_write_string(&h.io, 1, (const uint8_t *)"c,d", 3, false), RB_OK);
    rbrt_num w3[] = {S(-0.0f), S(1e38f), S(2.5e-8f)};
    for(size_t i = 0; i < 3; i++) EXPECT_EQ(rbio_write_number(&h.io, 1, w3[i], i == 2), RB_OK);
    EXPECT_EQ(rbio_close(&h.io, 1), RB_OK);
    EXPECT_EQ(h.read_file("W.TXT"),
              "1,-1,1.5,1E+20,1D+20,.1,.3333333,\"a\",\"\",32767,-32768,2147483647,.00001,0,-.5\r\n"
              "\"x\",\"y\"\r\n"
              ".3333333333333333,100000,12345678,1D+16\r\n"
              "\"a\"\r\n\r\n"
              "\"a\"b\",\"\r\",\"c,d\",0,1E+38,2.5E-08\r\n");
}

TEST_F(RbasicIo, PrintFormsZonesTabAndSpc)
{
    ASSERT_EQ(open("P.TXT", RBIO_OUTPUT, 1), RB_OK);
    auto *io = &h.io;
    rbio_print_number(io, 1, I(1));
    rbio_print_number(io, 1, I(2));
    rbio_print_comma(io, 1);
    print(1, "x");
    rbio_print_tab(io, 1, 20);
    print(1, "y");
    rbio_print_spc(io, 1, 3);
    println(1, "z");
    print(1, "abcdefghijklmnopqrstuvwxyz");
    rbio_print_tab(io, 1, 5);
    println(1, "q");
    for(int k = 1; k <= 8; k++)
    {
        rbio_print_number(io, 1, I(k));
        if(k < 8) rbio_print_comma(io, 1);
    }
    rbio_print_newline(io, 1);
    for(int k = 0; k < 40; k++) print(1, "abc");
    rbio_print_newline(io, 1);
    rbio_print_number(io, 1, S(-1.5f));
    rbio_print_number(io, 1, D(1e20));
    print(1, "s");
    rbio_print_tab(io, 1, 3);
    println(1, "t");
    print(1, "a");
    rbio_print_comma(io, 1);
    print(1, "bcdefghijklmnopq");
    rbio_print_comma(io, 1);
    println(1, "r");
    rbio_print_spc(io, 1, 100);
    println(1, "e");
    rbio_print_tab(io, 1, 300);
    println(1, "u");
    EXPECT_EQ(rbio_close(io, 1), RB_OK);
    EXPECT_EQ(
        h.read_file("P.TXT"),
        " 1  2         x    y   z\r\n"
        "abcdefghijklmnopqrstuvwxyz\r\n    q\r\n"
        " 1             2             3             4             5             6             7             8 \r\n" +
            std::string(120, ' ').replace(0, 120,
                                          []
                                          {
                                              std::string s;
                                              for(int k = 0; k < 40; k++) s += "abc";
                                              return s;
                                          }()) +
            "\r\n-1.5  1D+20 s\r\n  t\r\na             bcdefghijklmnopq            r\r\n" + std::string(100, ' ') +
            "e\r\n" + std::string(44, ' ') + "u\r\n");
}

TEST_F(RbasicIo, PrintWrapsItemsAtTheFilesWidth)
{
    ASSERT_EQ(open("P2.TXT", RBIO_OUTPUT, 1), RB_OK);
    EXPECT_EQ(rbio_width(&h.io, 1, 10), RB_OK);
    print(1, "abcdefgh");
    print(1, "ijklm");
    rbio_print_number(&h.io, 1, I(12));
    rbio_print_number(&h.io, 1, I(345));
    rbio_print_number(&h.io, 1, I(6789));
    rbio_print_newline(&h.io, 1);
    print(1, "x");
    rbio_print_comma(&h.io, 1);
    println(1, "y");
    println(1, "abcdefghijklmnop");
    rbio_close(&h.io, 1);
    EXPECT_EQ(h.read_file("P2.TXT"), "abcdefgh\r\nijklm 12 \r\n 345 \r\n 6789 \r\nx\r\ny\r\nabcdefghijklmnop\r\n");
}

/* The file of INPUT #'s cases, and what QBasic read from it: each item and SEEK after it. */
const char is_txt[] =
    "abc\r\n  abc  \r\n\"quoted\", next\r\n\"q\"x, y\r\na,b\r\na b\r\n\tt1\t\r\nx\"y\"z\r\n\"un,closed\r\n\r\n"
    "lf1\nlf2\n\"a\"\"b\"\r\n\"\",x\r\n  \"sp\"  ,w\r\n\" lead\"\r\n1e3\r\nlast";

TEST_F(RbasicIo, InputStringItems)
{
    h.write_file("IS.TXT", is_txt);
    ASSERT_EQ(open("IS.TXT", RBIO_INPUT, 1), RB_OK);

    struct
    {
        const char *item;
        long        seek;
    } expect[] = {
        {                        "abc",   6},
        {                        "abc",  15},
        {                     "quoted",  24},
        {                       "next",  31},
        {                          "q",  34},
        {                          "x",  36},
        {                          "y",  40},
        {                          "a",  42},
        {                          "b",  45},
        {                        "a b",  50},
        {                       "t1\t",  56},
        {                    "x\"y\"z",  63},
        {"un,closed\r\n\r\nlf1\nlf2\n",  86},
        {                   "a\"\"b\"",  93},
        {                           "",  96},
        {                          "x",  99},
        {                         "sp", 108},
        {                          "w", 111},
        {                      " lead", 120},
        {                        "1e3", 125},
        {                       "last", 129},
        {                        "E62", 129},
    };

    for(auto &e : expect)
    {
        SCOPED_TRACE(e.item);
        EXPECT_EQ(input(1), e.item);
        rb_long s;
        rbio_seek_pos(&h.io, 1, &s);
        EXPECT_EQ(s, e.seek);
    }
}

TEST_F(RbasicIo, LineInputKeepsWhatInputSplits)
{
    h.write_file("IS.TXT", is_txt);
    ASSERT_EQ(open("IS.TXT", RBIO_INPUT, 1), RB_OK);
    const char *expect[] = {
        "abc",         "  abc  ", "\"quoted\", next",     "\"q\"x, y", "a,b",          "a b",       "\tt1\t", "x\"y\"z",
        "\"un,closed", "",        "lf1\nlf2\n\"a\"\"b\"", "\"\",x",    "  \"sp\"  ,w", "\" lead\"", "1e3",    "last",
        "E62"};
    for(auto e : expect) EXPECT_EQ(line_input(1), e);
}

TEST_F(RbasicIo, LineEndsNulsAndEndOfFile)
{
    h.write_file("IL.TXT", std::string("cr\rlf\ncrlf\r\nlfcr\n\rz\0nul\r\n\x1a"
                                       "after",
                                       31));
    ASSERT_EQ(open("IL.TXT", RBIO_INPUT, 1), RB_OK);
    EXPECT_EQ(line_input(1), "cr");
    EXPECT_EQ(where(1), "1 4 31 0");
    EXPECT_EQ(line_input(1), "lf\ncrlf");
    EXPECT_EQ(line_input(1), "lfcr\n\rznul");
    EXPECT_EQ(where(1), "1 26 31 -1");
    EXPECT_EQ(line_input(1), "E62");
    rbio_close(&h.io, 1);
    ASSERT_EQ(open("IL.TXT", RBIO_INPUT, 1), RB_OK);
    EXPECT_EQ(input(1), "cr");
    EXPECT_EQ(input(1), "lfcrlf");
    EXPECT_EQ(input(1), "lfcrznul");
    EXPECT_EQ(input(1), "E62");
}

TEST_F(RbasicIo, ControlZEndsATextFile)
{
    h.write_file("IZ.TXT", "one\r\ntwo\x1athree\r\n");
    ASSERT_EQ(open("IZ.TXT", RBIO_INPUT, 1), RB_OK);
    EXPECT_EQ(where(1), "1 1 16 0");
    EXPECT_EQ(line_input(1), "one");
    EXPECT_EQ(where(1), "1 6 16 0");
    EXPECT_EQ(line_input(1), "two");
    EXPECT_EQ(where(1), "1 9 16 -1");
    EXPECT_EQ(line_input(1), "E62");
    EXPECT_EQ(rbio_seek(&h.io, 1, 1), RB_OK);
    EXPECT_EQ(input_chars(1, 6), "one\r\nt");
    rbio_close(&h.io, 1);
    ASSERT_EQ(open("IZ.TXT", RBIO_BINARY, 1), RB_OK);
    EXPECT_EQ(where(1), "0 1 16 0");
}

TEST_F(RbasicIo, InputNumberItems)
{
    h.write_file("IN.TXT", "12, 13\r\n  14  ,  15  \r\n\"16\"\r\n17 18\r\n,\r\n\r\n,,19\r\n20\x1a"
                           "21\r\n");
    ASSERT_EQ(open("IN.TXT", RBIO_INPUT, 1), RB_OK);

    struct
    {
        const char *value;
        long        seek;
    } expect[] = {
        {" 12",  4},
        {" 13",  9},
        {" 14", 16},
        {" 15", 24},
        { " 0", 30},
        {" 17", 33},
        {" 18", 37},
        { " 0", 38},
        { " 0", 40},
        { " 0", 42},
        { " 0", 43},
        { " 0", 44},
        {" 19", 48},
        {" 20", 50},
        {"E62", 50}
    };

    for(auto &e : expect)
    {
        SCOPED_TRACE(e.value);
        EXPECT_EQ(input_number(1), e.value);
        rb_long s;
        rbio_seek_pos(&h.io, 1, &s);
        EXPECT_EQ(s, e.seek);
    }
}

TEST_F(RbasicIo, InputNumbersAsQBasicReadsThem)
{
    /* Agent rbrun's file of numbers, read into a DOUBLE, an INTEGER and a SINGLE, with QBasic's answers. */
    const char *in[] = {"12",
                        " 12 ",
                        "1.5",
                        "-3",
                        "&H10",
                        "&O17",
                        "1D2",
                        "1E2",
                        "12abc",
                        "1 2",
                        "+5",
                        ".5",
                        "1e400",
                        "&HFFFF",
                        "\"5\"",
                        "1,2",
                        "",
                        "   ",
                        "abc",
                        "&H",
                        "1.5E",
                        "-",
                        "1E-400",
                        "2147483648",
                        "&HFFFFFFFF",
                        "1.23456789",
                        "1%",
                        "1#",
                        "1&",
                        "1!",
                        "\t7",
                        "- 5",
                        "5 -",
                        "1.2.3",
                        "0.1",
                        "1e+05",
                        "99999999999999999999",
                        "3 4",
                        "&h1f",
                        "&"};
    std::string file;
    for(auto s : in) file += std::string(s) + "\r\n";
    h.write_file("IN.TXT", file);
    ASSERT_EQ(open("IN.TXT", RBIO_INPUT, 1), RB_OK);
    const char *expect[] = {" 12", " 12", " 1.5", "-3", " 16", " 15",         " 100", " 100",        " 12", " 1",
                            " 2",  " 5",  " .5",  "E6", "-1",  " 0",          " 1",   " 2",          " 0",  " 0",
                            " 0",  " 0",  " 0",   " 0", " 0",  " 2147483648", "-1",   " 1.23456789", " 1",  " 1",
                            " 1",  " 1",  " 7",   " 0", " 5",  " 5",          " 0",   " 1.2",        " .1", " 100000"};
    for(auto e : expect) EXPECT_EQ(input_number(1), e);
    rbio_close(&h.io, 1);

    h.write_file("IN2.TXT", "32767\r\n32768\r\n-32768\r\n-32769\r\n2.5\r\n3.5\r\n&HFFFF\r\n&H10000\r\n1E10\r\nabc\r\n"
                            "40000\r\n-.5\r\n");
    ASSERT_EQ(open("IN2.TXT", RBIO_INPUT, 1), RB_OK);
    const char *ints[] = {" 32767", "E6", "-32768", "E6", " 2", " 4", "-1", "E6", "E6", " 0", "E6", " 0"};
    for(auto e : ints) EXPECT_EQ(input_number(1, RB_INTEGER), e);
    rbio_close(&h.io, 1);

    h.write_file("IN3.TXT", "1E38\r\n1E39\r\n1D39\r\n1.23456789\r\n16777217\r\n1E-50\r\n3.4028236E38\r\n0.1\r\n");
    ASSERT_EQ(open("IN3.TXT", RBIO_INPUT, 1), RB_OK);
    const char *singles[] = {" 1E+38", "E6", "E6", " 1.234568", " 1.677722E+07", " 0", "E6", " .1"};
    for(auto e : singles)
    {
        rbrt_num  v;
        int       err = rbio_input_number(&h.io, 1, RB_SINGLE, &v);
        rb_single s;
        if(!err) err = rbrt_to_single(v.d, &s);
        EXPECT_EQ(err ? "E" + std::to_string(err) : str(S(s)), e);
    }
}

TEST_F(RbasicIo, InputMixesStringsAndNumbers)
{
    h.write_file("IM.TXT", "a,1\r\n\"b,c\",2\r\nd e 3\r\nf\r\n4\r\ng,h\r\n");
    ASSERT_EQ(open("IM.TXT", RBIO_INPUT, 1), RB_OK);
    const char *expect[][2] = {
        {    "a",  " 1"},
        {  "b,c",  " 2"},
        {"d e 3",  " 0"},
        {    "4",  " 0"},
        {    "h", "E62"}
    };
    for(auto &e : expect)
    {
        EXPECT_EQ(input(1), e[0]);
        EXPECT_EQ(input_number(1), e[1]);
    }
}

TEST_F(RbasicIo, LongItemsLineFeedsAndBlanks)
{
    ASSERT_EQ(open("W3.TXT", RBIO_OUTPUT, 1), RB_OK);
    println(1, "\"a\"b\",\"\r\",\"c,d\",0,1E+38,2.5E-08");
    println(1, std::string(300, 'x'));
    println(1, "12\n13");
    println(1, "\nabc");
    println(1, std::string(300, 'y'));
    println(1, std::string("\"q\0z\"", 5));
    println(1, std::string("a\0b", 3));
    println(1, "  \tx\t  ");
    println(1, "\"q\"  , r");
    println(1, "\"q\"  \ns");
    println(1, "1E400,  -  ,  &HFFFF  ");
    rbio_close(&h.io, 1);
    ASSERT_EQ(open("W3.TXT", RBIO_INPUT, 1), RB_OK);
    EXPECT_EQ(line_input(1), "\"a\"b\",\"");
    EXPECT_EQ(line_input(1).size(), 23u);
    EXPECT_EQ(input_number(1), " 0");
    EXPECT_EQ(input_number(1), " 1213");
    EXPECT_EQ(input(1), "abc");
    EXPECT_EQ(input(1).size(), 300u);
    EXPECT_EQ(input(1), "qz");
    EXPECT_EQ(line_input(1), "ab");
    EXPECT_EQ(input(1), "x\t");
    EXPECT_EQ(input(1), "q");
    rb_long s;
    EXPECT_EQ(input(1), "r");
    rbio_seek_pos(&h.io, 1, &s);
    EXPECT_EQ(s, 682);
    EXPECT_EQ(input(1), "q");
    rbio_seek_pos(&h.io, 1, &s);
    EXPECT_EQ(s, 687);
    EXPECT_EQ(input(1), "s");
    rbio_seek_pos(&h.io, 1, &s);
    EXPECT_EQ(s, 691);
    EXPECT_EQ(input(1), "1E400");
    EXPECT_EQ(input_number(1), " 0");
    EXPECT_EQ(input_number(1), "-1");
    rbio_seek_pos(&h.io, 1, &s);
    EXPECT_EQ(s, 715);
    EXPECT_EQ(input_number(1), "E62");
}

TEST_F(RbasicIo, SequentialPositions)
{
    ASSERT_EQ(open("S.TXT", RBIO_OUTPUT, 1), RB_OK);
    EXPECT_EQ(where(1), "0 1 0 E54");
    println(1, std::string(100, 'a'));
    EXPECT_EQ(where(1), "0 103 102 E54");
    print(1, std::string(100, 'b'));
    EXPECT_EQ(where(1), "1 203 202 E54");
    print(1, std::string(100, 'c'));
    EXPECT_EQ(where(1), "2 303 302 E54");
    rbio_close(&h.io, 1);

    ASSERT_EQ(open("S.TXT", RBIO_INPUT, 1), RB_OK);
    EXPECT_EQ(where(1), "1 1 302 0");
    EXPECT_EQ(line_input(1), std::string(100, 'a'));
    EXPECT_EQ(where(1), "1 103 302 0");
    EXPECT_EQ(input_chars(1, 10), "bbbbbbbbbb");
    EXPECT_EQ(where(1), "1 113 302 0");
    EXPECT_EQ(input_chars(1, 200), "E62");
    EXPECT_EQ(where(1), "3 303 302 -1");
    EXPECT_EQ(rbio_seek(&h.io, 1, 3), RB_OK);
    EXPECT_EQ(input_chars(1, 2), "aa");
    EXPECT_EQ(where(1), "1 5 302 0");
    EXPECT_EQ(rbio_seek(&h.io, 1, 302), RB_OK);
    EXPECT_EQ(where(1), "3 302 302 0");
    EXPECT_EQ(input_chars(1, 1), "c");
    EXPECT_EQ(rbio_seek(&h.io, 1, 400), RB_OK);
    EXPECT_EQ(where(1), "4 400 302 -1");
    EXPECT_EQ(rbio_seek(&h.io, 1, 0), RB_ERR_BAD_RECORD_NUMBER);
    EXPECT_EQ(rbio_seek(&h.io, 1, -1), RB_ERR_BAD_RECORD_NUMBER);
    EXPECT_EQ(line_input(1), "E62");
    EXPECT_EQ(print(1, "x"), RB_ERR_BAD_FILE_MODE);
    EXPECT_EQ(rbio_get_record(&h.io, 1, 1), RB_ERR_BAD_FILE_MODE);
    EXPECT_EQ(rbio_field(&h.io, 1, 0, 2, &var), RB_ERR_BAD_FILE_MODE);
    rbio_close(&h.io, 1);

    ASSERT_EQ(open("S.TXT", RBIO_APPEND, 1), RB_OK);
    EXPECT_EQ(where(1), "2 303 302 E54");
    print(1, "z");
    EXPECT_EQ(where(1), "2 304 303 E54");
    EXPECT_EQ(input(1), "E62");
    EXPECT_EQ(input_chars(1, 1), "E62");
    rbio_close(&h.io, 1);
    ASSERT_EQ(open("S.TXT", RBIO_OUTPUT, 1), RB_OK);
    EXPECT_EQ(input(1), "E62");
    print(1, "abcdef");
    EXPECT_EQ(rbio_seek(&h.io, 1, 3), RB_OK);
    print(1, "X");
    EXPECT_EQ(where(1), "0 4 6 E54");
    rbio_close(&h.io, 1);
    EXPECT_EQ(h.read_file("S.TXT"), "abXdef");
}

TEST_F(RbasicIo, LocCountsBlocksOf128Bytes)
{
    ASSERT_EQ(open("L.TXT", RBIO_OUTPUT, 1), RB_OK);
    rb_long           v;
    std::vector<long> out;
    for(int n : {127, 1, 1, 127})
    {
        print(1, std::string((size_t)n, 'a'));
        rbio_loc(&h.io, 1, &v);
        out.push_back(v);
    }
    EXPECT_EQ(out, (std::vector<long>{0, 1, 1, 2}));
    rbio_close(&h.io, 1);
    ASSERT_EQ(open("L.TXT", RBIO_INPUT, 1), RB_OK);
    out.clear();
    for(int n : {127, 1, 1, 127})
    {
        input_chars(1, n);
        rbio_loc(&h.io, 1, &v);
        out.push_back(v);
    }
    for(int s : {129, 128, 257})
    {
        rbio_seek(&h.io, 1, s);
        rbio_loc(&h.io, 1, &v);
        out.push_back(v);
    }
    EXPECT_EQ(out, (std::vector<long>{1, 1, 2, 2, 1, 1, 2}));
}

TEST_F(RbasicIo, PrintUsingThroughASink)
{
    ASSERT_EQ(open("U.TXT", RBIO_OUTPUT, 1), RB_OK);
    rbrt_sink  sink;
    rbrt_using u;
    ASSERT_EQ(rbio_sink_begin(&h.io, 1, &sink), RB_OK);
    ASSERT_EQ(rbrt_using_begin(&u, (const uint8_t *)"##.##", 5), RB_OK);
    EXPECT_EQ(rbrt_using_number(&u, S(1.5f), &sink), RB_OK);
    rbrt_using_end(&u, &sink);
    EXPECT_EQ(rbio_sink_end(&h.io, 1), RB_OK);
    rbio_print_newline(&h.io, 1);
    rbio_close(&h.io, 1);
    EXPECT_EQ(h.read_file("U.TXT"), " 1.50\r\n");
}
}  // namespace