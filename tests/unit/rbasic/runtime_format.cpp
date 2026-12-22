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
 * @file runtime_format.cpp
 * @brief Tests of numbers as text and text as numbers against what QBasic 1.1 printed: STR$, PRINT, VAL, INPUT, HEX$,
 *        OCT$ and PRINT USING.
 *
 * The tables were taken from files QBasic wrote (PRINT #, STR$ and PRINT USING of each case); a few cases where QBasic
 * prints a wrong exponent are left out (see PrintUsingOverflowWithFractions).
 */

#include <gtest/gtest.h>

#include <cmath>
#include <vector>

#include "runtime_helpers.h"

namespace
{
struct TextCase
{
    rbrt_num    n;
    const char *printed;  ///< What PRINT # wrote: the number and a space.
    const char *str;      ///< What STR$ gave.
};

void check_text(const std::vector<TextCase> &cases)
{
    for(const TextCase &c : cases)
    {
        EXPECT_EQ(str(c.n), c.str) << rbrt_value(c.n);
        EXPECT_EQ(str(c.n) + " ", c.printed) << rbrt_value(c.n);
    }
}

struct Arg
{
    bool        is_string;
    rbrt_num    n;
    std::string s;

    Arg(rbrt_num v) : is_string(false), n(v) {}

    Arg(std::string v) : is_string(true), n(I(0)), s(std::move(v)) {}
};

Arg T(std::string s) { return Arg(std::move(s)); }

void collect(void *context, const uint8_t *data, size_t len)
{ ((std::string *)context)->append((const char *)data, len); }

/** PRINT USING format; args; as the test programs did: the text written, and the error that stopped it. */
std::string print_using(const std::string &format, const std::vector<Arg> &args, int *err)
{
    std::string out;
    rbrt_sink   sink = {collect, &out};
    rbrt_using  u;
    *err = rbrt_using_begin(&u, (const uint8_t *)format.data(), format.size());
    for(size_t i = 0; !*err && i < args.size(); i++)
        *err = args[i].is_string ? rbrt_using_string(&u, (const uint8_t *)args[i].s.data(), args[i].s.size(), &sink)
                                 : rbrt_using_number(&u, args[i].n, &sink);
    if(!*err) rbrt_using_end(&u, &sink);
    return out;
}

struct UsingCase
{
    std::string      format;
    std::vector<Arg> args;
    std::string      expected;
    int              err;
};

struct ValCase
{
    std::string text;
    int         err;
    const char *str;  ///< STR$ of the DOUBLE VAL gave.
};
}  // namespace

TEST(RbasicFormat, SingleAsPrintAndStrShowIt)
{
    check_text({
        {           S(0.0f),            " 0 ",            " 0"},
        {           S(1.0f),            " 1 ",            " 1"},
        {          S(-1.0f),            "-1 ",            "-1"},
        {           S(0.5f),           " .5 ",           " .5"},
        {          S(-0.5f),           "-.5 ",           "-.5"},
        {           S(1.5f),          " 1.5 ",          " 1.5"},
        {         S(100.0f),          " 100 ",          " 100"},
        {           S(1e6f),      " 1000000 ",      " 1000000"},
        {           S(1e7f),        " 1E+07 ",        " 1E+07"},
        {     S(9999999.0f),      " 9999999 ",      " 9999999"},
        {    S(12345678.0f), " 1.234568E+07 ", " 1.234568E+07"},
        {     S(1234567.0f),      " 1234567 ",      " 1234567"},
        {      S(123456.7f),     " 123456.7 ",     " 123456.7"},
        {      S(1.0 / 3.0),     " .3333333 ",     " .3333333"},
        {      S(2.0 / 3.0),     " .6666667 ",     " .6666667"},
        {          S(1e38f),        " 1E+38 ",        " 1E+38"},
        {   S(3.402823e38f), " 3.402823E+38 ", " 3.402823E+38"},
        {          S(1e-1f),           " .1 ",           " .1"},
        {          S(1e-2f),          " .01 ",          " .01"},
        {          S(1e-3f),         " .001 ",         " .001"},
        {          S(1e-4f),        " .0001 ",        " .0001"},
        {          S(1e-5f),       " .00001 ",       " .00001"},
        {          S(1e-6f),      " .000001 ",      " .000001"},
        {          S(1e-7f),     " .0000001 ",     " .0000001"},
        {          S(1e-8f),        " 1E-08 ",        " 1E-08"},
        {         S(1e-10f),        " 1E-10 ",        " 1E-10"},
        {       S(1.5e-10f),      " 1.5E-10 ",      " 1.5E-10"},
        {      S(0.000123f),      " .000123 ",      " .000123"},
        {       S(123.456f),      " 123.456 ",      " 123.456"},
        {      S(-123.456f),      "-123.456 ",      "-123.456"},
        {S(1.17549435e-38f), " 1.175494E-38 ", " 1.175494E-38"},
        {       S(1.2e-38f),      " 1.2E-38 ",      " 1.2E-38"},
        {       S(1.1e-38f),      " 1.1E-38 ",      " 1.1E-38"},
        {           S(2e7f),        " 2E+07 ",        " 2E+07"},
        {         S(1.5e7f),      " 1.5E+07 ",      " 1.5E+07"},
        {     S(9999999.5f),        " 1E+07 ",        " 1E+07"},
        {    S(99999995.0f), " 9.999999E+07 ", " 9.999999E+07"},
        {          S(-1e7f),        "-1E+07 ",        "-1E+07"},
        {   S(1.234567e-5f), " 1.234567E-05 ", " 1.234567E-05"},
        {    S(3.14159265f),     " 3.141593 ",     " 3.141593"},
        {          S(1e16f),        " 1E+16 ",        " 1E+16"},
        {          S(1e15f),        " 1E+15 ",        " 1E+15"},
        {           S(0.1f),           " .1 ",           " .1"},
        {          S(0.01f),          " .01 ",          " .01"},
        {           S(1e5f),       " 100000 ",       " 100000"},
        {          S(1e-9f),        " 1E-09 ",        " 1E-09"},
        {      S(12345.67f),     " 12345.67 ",     " 12345.67"},
        {      S(1234.567f),     " 1234.567 ",     " 1234.567"},
        {     S(0.0000001f),     " .0000001 ",     " .0000001"},
        {          S(5e-8f),        " 5E-08 ",        " 5E-08"},
        {       S(1.00001f),      " 1.00001 ",      " 1.00001"},
        {    S(16777216.0f), " 1.677722E+07 ", " 1.677722E+07"},
        {    S(33554432.0f), " 3.355443E+07 ", " 3.355443E+07"},
    });
}

TEST(RbasicFormat, DoubleAsPrintAndStrShowIt)
{
    check_text({
        {                    D(0.0),                      " 0 ",                      " 0"}, // 0
        {                    D(1.0),                      " 1 ",                      " 1"}, // 1
        {                    D(0.5),                     " .5 ",                     " .5"}, // .5#
        {              D(1.0 / 3.0),      " .3333333333333333 ",      " .3333333333333333"}, // 1 / 3#
        {              D(2.0 / 3.0),      " .6666666666666666 ",      " .6666666666666666"}, // 2 / 3#
        {                   D(1e15),       " 1000000000000000 ",       " 1000000000000000"}, // 1D15
        {                   D(1e16),                  " 1D+16 ",                  " 1D+16"}, // 1D16
        {                   D(1e17),                  " 1D+17 ",                  " 1D+17"}, // 1D17
        {      D(999999999999999.0),        " 999999999999999 ",        " 999999999999999"}, // 999999999999999#
        {     D(9999999999999999.0),                  " 1D+16 ",                  " 1D+16"}, // 9999999999999999#
        {    D(99999999999999999.0),                  " 1D+17 ",                  " 1D+17"}, // 99999999999999999#
        {     D(1234567890123456.0),       " 1234567890123456 ",       " 1234567890123456"}, // 1234567890123456#
        {    D(12345678901234567.0),  " 1.234567890123457D+16 ",  " 1.234567890123457D+16"}, // 12345678901234567#
        {           D((double)0.1f),      " .1000000014901161 ",      " .1000000014901161"}, // .1
        {                    D(0.1),                     " .1 ",                     " .1"}, // .1#
        {                   D(1e-1),                     " .1 ",                     " .1"}, // 1D-1
        {                   D(1e-2),                    " .01 ",                    " .01"}, // 1D-2
        {                   D(1e-3),                   " .001 ",                   " .001"}, // 1D-3
        {                   D(1e-5),                 " .00001 ",                 " .00001"}, // 1D-5
        {                  D(1e-10),            " .0000000001 ",            " .0000000001"}, // 1D-10
        {                 D(1e-100),                 " 1D-100 ",                 " 1D-100"}, // 1D-100
        {                  D(1e100),                 " 1D+100 ",                 " 1D+100"}, // 1D100
        {                  D(1e300),                 " 1D+300 ",                 " 1D+300"}, // 1D300
        {                  D(1e308),                 " 1D+308 ",                 " 1D+308"}, // 1D308
        { D(1.7976931348623157e308), " 1.797693134862316D+308 ", " 1.797693134862316D+308"}, // 1.7976931348623157D308
        {                D(-1e-300),                 "-1D-300 ",                 "-1D-300"}, // -1D-300
        {               D(4.9e-300),               " 4.9D-300 ",               " 4.9D-300"}, // 4.9D-300
        {D(2.2250738585072014e-308), " 2.225073858507201D-308 ", " 2.225073858507201D-308"}, // 2.2250738585072014D-308
        {      D(3.141592653589793),      " 3.141592653589793 ",      " 3.141592653589793"}, // 3.141592653589793#
        {                    D(1e7),               " 10000000 ",               " 10000000"}, // 1D7
        {                    D(1e8),              " 100000000 ",              " 100000000"}, // 1D8
        {            D(123456789.0),              " 123456789 ",              " 123456789"}, // 123456789#
        {                D(1.5e-15),      " .0000000000000015 ",      " .0000000000000015"}, // 1.5D-15
        {                D(-2.5e20),                "-2.5D+20 ",                "-2.5D+20"}, // -2.5D20
        {   D(0.000001234567890123),     " 1.234567890123D-06 ",     " 1.234567890123D-06"}, // .000001234567890123#
        {                  D(1e-16),      " .0000000000000001 ",      " .0000000000000001"}, // 1D-16
        {                  D(1e-17),                  " 1D-17 ",                  " 1D-17"}, // 1D-17
        {      D(1.000000000000001),      " 1.000000000000001 ",      " 1.000000000000001"}, // 1.000000000000001#
        {   D(9.999999999999999e22),  " 9.999999999999999D+22 ",  " 9.999999999999999D+22"}, // 9.999999999999999D22
        {     D(9007199254740992.0),       " 9007199254740992 ",       " 9007199254740992"}, // 2^53
        {             D(12345678.9),             " 12345678.9 ",             " 12345678.9"}, // 12345678.9#
        {          D(123456789.123),          " 123456789.123 ",          " 123456789.123"}, // 123456789.123#
        {              D(0.1 + 0.2),                     " .3 ",                     " .3"}, // 0.1# + 0.2#
        {                   D(1e-7),               " .0000001 ",               " .0000001"}, // 1D-7
        {                   D(1e-8),              " .00000001 ",              " .00000001"}, // 1D-8
        {               D(1.234e-6),             " .000001234 ",             " .000001234"}, // 1.234D-6
    });
}

TEST(RbasicFormat, IntegersAsPrintAndStrShowThem)
{
    check_text({
        {              I(0),          " 0 ",          " 0"},
        {              I(1),          " 1 ",          " 1"},
        {             I(-1),          "-1 ",          "-1"},
        {          I(32767),      " 32767 ",      " 32767"},
        {         I(-32768),      "-32768 ",      "-32768"},
        {              L(0),          " 0 ",          " 0"},
        {L(-2147483647 - 1), "-2147483648 ", "-2147483648"},
        {     L(2147483647), " 2147483647 ", " 2147483647"},
        {          L(40000),      " 40000 ",      " 40000"},
        {             L(-7),          "-7 ",          "-7"},
    });
}

TEST(RbasicFormat, InfinitiesAndNaNs)
{
    // CVS and CVD of their bytes, as QBasic shows them.
    uint32_t    sbits[] = {0x7F800000, 0xFF800000, 0xFFC00000, 0x7FC00000, 0x7F800001, 0xFF800001, 0x7FA00000};
    const char *shown[] = {" 1.#INF", "-1.#INF", "-1.#IND", " 1.#NAN", " 1.#NAN", "-1.#NAN", " 1.#NAN"};
    for(size_t i = 0; i < sizeof(sbits) / sizeof(sbits[0]); i++)
    {
        float f;
        memcpy(&f, &sbits[i], sizeof(f));
        EXPECT_EQ(str(S(f)), shown[i]) << std::hex << sbits[i];
    }
    uint64_t    dbits[]  = {0xFFF0000000000000ULL, 0xFFF8000000000000ULL, 0x7FF8000000000000ULL, 0x7FF0000000000000ULL};
    const char *dshown[] = {"-1.#INF", "-1.#IND", " 1.#NAN", " 1.#INF"};
    for(size_t i = 0; i < sizeof(dbits) / sizeof(dbits[0]); i++)
    {
        double d;
        memcpy(&d, &dbits[i], sizeof(d));
        EXPECT_EQ(str(D(d)), dshown[i]) << std::hex << dbits[i];
    }
}

TEST(RbasicFormat, ValAsQBasic)
{
    const std::vector<ValCase> cases = {
        {                    std::string("12",  2),  0,                     " 12"},
        {                std::string(" 1 2 3",  6),  0,                    " 123"},
        {                  std::string("&H10",  4),  0,                     " 16"},
        {                std::string("&HFFFF",  6),  0,                      "-1"},
        {               std::string("&HFFFFF",  7),  0,                " 1048575"},
        {            std::string("&H7FFFFFFF", 10),  0,             " 2147483647"},
        {            std::string("&HFFFFFFFF", 10),  0,                      "-1"},
        {           std::string("&H1FFFFFFFF", 11),  0,              " 536870896"},
        {                  std::string("&O17",  4),  0,                     " 15"},
        {                   std::string("&17",  3),  0,                     " 15"},
        {                  std::string("&o17",  4),  0,                     " 15"},
        {                  std::string("&h1f",  4),  0,                     " 31"},
        {                   std::string("1D2",  3),  0,                    " 100"},
        {                   std::string("1E2",  3),  0,                    " 100"},
        {                   std::string("1d2",  3),  0,                    " 100"},
        {                  std::string("1.5E",  4),  0,                      " 0"},
        {                   std::string("abc",  3),  0,                      " 0"},
        {                   std::string("-.5",  3),  0,                     "-.5"},
        {                    std::string("+3",  2),  0,                      " 3"},
        {                 std::string("12abc",  5),  0,                     " 12"},
        {                 std::string("1,000",  5),  0,                      " 1"},
        {                std::string("  -  5",  6),  0,                      "-5"},
        {                 std::string("1e400",  5),  6,                        ""},
        {                 std::string("1D400",  5),  6,                        ""},
        {            std::string("2147483648", 10),  0,             " 2147483648"},
        {          std::string("123456789012", 12),  0,           " 123456789012"},
        {                    std::string(".1",  2),  0,                     " .1"},
        {            std::string("1.23456789", 10),  0,             " 1.23456789"},
        {                    std::string("&H",  2),  0,                      " 0"},
        {                   std::string("&HG",  3),  0,                      " 0"},
        {                    std::string("1#",  2),  0,                      " 1"},
        {                    std::string("1%",  2),  0,                      " 1"},
        {                    std::string("1!",  2),  0,                      " 1"},
        {                 std::string("\0115",  2),  0,                      " 5"},
        {                 std::string("\0125",  2),  0,                      " 5"},
        {                 std::string("\0155",  2),  0,                      " 5"},
        {                 std::string("1 . 5",  5),  0,                    " 1.5"},
        {                  std::string("1E 2",  4),  0,                    " 100"},
        {                  std::string("1E+2",  4),  0,                    " 100"},
        {                  std::string("1E-2",  4),  0,                    " .01"},
        {                   std::string("- 1",  3),  0,                      "-1"},
        {                   std::string("--1",  3),  0,                      " 0"},
        {                   std::string("+-1",  3),  0,                      " 0"},
        {                    std::string("1e",  2),  0,                      " 0"},
        {                    std::string("e5",  2),  0,                      " 0"},
        {                   std::string(".e5",  3),  0,                      " 0"},
        {                     std::string(".",  1),  0,                      " 0"},
        {                     std::string("-",  1),  0,                      " 0"},
        {                      std::string("",  0),  0,                      " 0"},
        {                 std::string("&B101",  5),  0,                      " 0"},
        {                  std::string("&H-1",  4),  0,                      "-1"},
        {                   std::string("0.1",  3),  0,                     " .1"},
        {                std::string("1.5E3D",  6),  0,                   " 1500"},
        {            std::string("  12  34  ", 10),  0,                   " 1234"},
        {                 std::string("&H 10",  5),  0,                      " 0"},
        {                 std::string("& H10",  5),  0,                      " 0"},
        {                std::string("1E-400",  6),  0,                      " 0"},
        {              std::string("&O777777",  8),  0,                 " 262143"},
        {          std::string("&O7777777777", 12),  0,             " 1073741823"},
        {         std::string("&O77777777777", 13),  0,             " 1073741816"},
        { std::string("999999999999999999999", 21),  0,                  " 1D+21"},
        {   std::string("0.30000000000000004", 19),  0,                     " .3"},
        {              std::string("1.5\0005",  5),  0,                    " 1.5"},
        {                    std::string("ÿ5",  2),  0,                      " 0"},
        {                std::string("&H8000",  6),  0,                  "-32768"},
        {               std::string("&H8000&",  7),  0,                  " 32768"},
        {                 std::string("-&H10",  5), 13,                        ""},
        {                  std::string("1E38",  4),  0,                  " 1D+38"},
        {                  std::string("1D38",  4),  0,                  " 1D+38"},
        {           std::string("3.402823E38", 11),  0,           " 3.402823D+38"},
        {                std::string("5E-324",  6),  0, " 4.940656458412465D-324"},
        {           std::string("&H123456789", 11),  0,              " 305424256"},
        {           std::string("&HFFFFFFFFF", 11),  0,                     "-16"},
        {          std::string("&H1FFFFFFFFF", 12),  0,              " 536870896"},
        {           std::string("&H100000000", 11),  0,              " 268435456"},
        {            std::string("&H10000000", 10),  0,              " 268435456"},
        {            std::string("&HF0000000", 10),  0,              "-268435456"},
        {            std::string("&H80000000", 10),  0,             "-2147483648"},
        {           std::string("&H8FFFFFFFF", 11),  0,             "-1879048208"},
        {          std::string("&H123456789A", 12),  0,              " 305424256"},
        {         std::string("&O40000000000", 13),  0,              " 536870912"},
        {         std::string("&O37777777777", 13),  0,                      "-1"},
        {        std::string("&O377777777777", 14),  0,                      "-8"},
        {                 std::string("&H-10",  5),  0,                     "-16"},
        {                  std::string("&H+5",  4),  0,                      " 5"},
        {                 std::string("&H-FF",  5),  0,                    "-255"},
        {                  std::string("&O-7",  4),  0,                      "-7"},
        {                  std::string("&H 1",  4),  0,                      " 0"},
        {                 std::string("&H1 0",  5),  0,                      " 1"},
        {                 std::string("&O1 0",  5),  0,                      " 1"},
        {                   std::string("&H-",  3),  0,                      " 0"},
        {                  std::string("-&O7",  4), 13,                        ""},
        {                  std::string("+&H7",  4), 13,                        ""},
        {                 std::string(" &H10",  5),  0,                     " 16"},
        {               std::string("&HFFFF&",  7),  0,                  " 65535"},
        {               std::string("&HFFFF%",  7),  0,                      "-1"},
        {                  std::string("&H1&",  4),  0,                      " 1"},
        {              std::string("&HFFFFF%",  8), 13,                        ""},
        {                std::string("1\0112",  3),  0,                     " 12"},
        {                std::string("1\0122",  3),  0,                     " 12"},
        {                std::string("1\0152",  3),  0,                     " 12"},
        {                 std::string("\0141",  2),  0,                      " 0"},
        {                 std::string("\0131",  2),  0,                      " 0"},
        {                   std::string("1E+",  3),  0,                      " 0"},
        {                   std::string("1E-",  3),  0,                      " 0"},
        {                 std::string("1.2.3",  5),  0,                    " 1.2"},
        {                std::string("12E3.5",  6),  0,                  " 12000"},
        {                  std::string("1..2",  4),  0,                      " 1"},
        {                  std::string(".5.5",  4),  0,                     " .5"},
        {                 std::string("1E2E3",  5),  0,                    " 100"},
        {                   std::string("1%2",  3),  0,                      " 1"},
        {                   std::string("1&2",  3),  0,                      " 1"},
        {                   std::string("1!2",  3),  0,                      " 1"},
        {                   std::string("1#2",  3),  0,                      " 1"},
        {                    std::string("1$",  2),  0,                      " 1"},
        {  std::string("12345678901234567890", 20),  0,  " 1.234567890123457D+19"},
        {               std::string("1.5E+01",  7),  0,                     " 15"},
        {                    std::string("-0",  2),  0,                      " 0"},
        { std::string("0.0000000000000000001", 21),  0,                  " 1D-19"},
        {                std::string("1D-320",  6),  0,  " 9.99988867182683D-321"},
        {                std::string("1E-330",  6),  0,                      " 0"},
        {                   std::string("&O8",  3),  0,                      " 0"},
        {                  std::string("&O78",  4),  0,                      " 7"},
        {                  std::string("&HAG",  4),  0,                     " 10"},
        {                     std::string("&",  1),  0,                      " 0"},
        {                   std::string("&Q1",  3),  0,                      " 0"},
        {            std::string("2147483647", 10),  0,             " 2147483647"},
        {                 std::string("32768",  5),  0,                  " 32768"},
        {std::string("1.7976931348623159D308", 22),  6,                        ""},
        {std::string("1.7976931348623158D308", 22),  0, " 1.797693134862316D+308"},
    };
    for(const ValCase &c : cases)
    {
        rb_double v   = -999;
        int       err = rbrt_val((const uint8_t *)c.text.data(), c.text.size(), &v);
        EXPECT_EQ(err, c.err) << c.text;
        if(!err) EXPECT_EQ(str(D(v)), c.str) << c.text;
    }
}

TEST(RbasicFormat, InputAcceptsWhatQBasicAccepts)
{
    // Typed at INPUT "N"; X#: what QBasic took, and what it answered "Redo from start" to.
    struct
    {
        const char *typed;
        int         result;
        const char *value;
    } cases[] = {
        { "12abc",       RBRT_REDO,     ""},
        {   "1 2",           RB_OK,  " 12"},
        {  "&H10",           RB_OK,  " 16"},
        { "1e400", RB_ERR_OVERFLOW,     ""},
        {   "abc",       RBRT_REDO,     ""},
        {   "1,2",       RBRT_REDO,     ""},
        {   "1D2",           RB_OK, " 100"},
        {   " 5 ",           RB_OK,   " 5"},
        {     "-",           RB_OK,   " 0"},
        {     ".",           RB_OK,   " 0"},
        {  "1.5E",           RB_OK,   " 0"},
        {"&HFFFF",           RB_OK,   "-1"},
        {     "+",           RB_OK,   " 0"},
        {   "1-2",       RBRT_REDO,     ""},
        {   "--1",       RBRT_REDO,     ""},
        { "1.2.3",       RBRT_REDO,     ""},
        {    "&H",           RB_OK,   " 0"},
        { "1E2E3",       RBRT_REDO,     ""},
        {   "1E+",           RB_OK,   " 0"},
        { "\"5\"",       RBRT_REDO,     ""},
        {   "5\"",       RBRT_REDO,     ""},
        {  "1E2 ",           RB_OK, " 100"},
        { " 1.5 ",           RB_OK, " 1.5"},
        { "1.5 x",       RBRT_REDO,     ""},
        {      "",           RB_OK,   " 0"},
    };

    for(const auto &c : cases)
    {
        rbrt_num n;
        int      r = rbrt_input_number((const uint8_t *)c.typed, strlen(c.typed), RB_DOUBLE, &n);
        EXPECT_EQ(r, c.result) << c.typed;
        if(r == RB_OK) EXPECT_EQ(str(n), c.value) << c.typed;
    }
    rbrt_num n;
    EXPECT_EQ(rbrt_input_number((const uint8_t *)"40000", 5, RB_INTEGER, &n), RB_ERR_OVERFLOW);
    EXPECT_EQ(rbrt_input_number((const uint8_t *)"2.5", 3, RB_INTEGER, &n), RB_OK);
    EXPECT_EQ(str(n), " 2");
}

TEST(RbasicFormat, HexAndOct)
{
    auto hex = [](rbrt_num n)
    {
        char text[RBRT_NUMBER_TEXT_MAX];
        int  err = rbrt_hex(n, text);
        return err ? "E" + std::to_string(err) : std::string(text);
    };
    auto oct = [](rbrt_num n)
    {
        char text[RBRT_NUMBER_TEXT_MAX];
        int  err = rbrt_oct(n, text);
        return err ? "E" + std::to_string(err) : std::string(text);
    };
    EXPECT_EQ(hex(I(255)), "FF");
    EXPECT_EQ(hex(I(-1)), "FFFF");
    EXPECT_EQ(hex(L(65535)), "FFFF");
    EXPECT_EQ(hex(L(65536)), "10000");
    EXPECT_EQ(hex(L(-1)), "FFFFFFFF");
    EXPECT_EQ(hex(L(-65536)), "FFFF0000");
    EXPECT_EQ(hex(S(2.5f)), "2");
    EXPECT_EQ(hex(S(3.5f)), "4");
    EXPECT_EQ(hex(S(4e9f)), "E6");
    EXPECT_EQ(hex(L(2147483647)), "7FFFFFFF");
    EXPECT_EQ(hex(D(-2147483648.0)), "80000000");
    EXPECT_EQ(hex(I(0)), "0");
    EXPECT_EQ(hex(L(-32768)), "FFFF8000");  // -32768 is a LONG constant: the minus of 32768
    EXPECT_EQ(hex(I(-32768)), "8000");
    EXPECT_EQ(hex(L(32768)), "8000");
    EXPECT_EQ(hex(L(-32769)), "FFFF7FFF");
    EXPECT_EQ(hex(S(-.5f)), "0");
    EXPECT_EQ(hex(S(-1.5f)), "FFFFFFFE");
    EXPECT_EQ(hex(S(INFINITY)), "E6");
    EXPECT_EQ(oct(I(8)), "10");
    EXPECT_EQ(oct(I(-1)), "177777");
    EXPECT_EQ(oct(L(65535)), "177777");
    EXPECT_EQ(oct(L(-1)), "37777777777");
    EXPECT_EQ(oct(L(65536)), "200000");
    EXPECT_EQ(oct(L(-32768)), "37777700000");
    EXPECT_EQ(oct(L(2147483647)), "17777777777");
    EXPECT_EQ(oct(D(-2147483648.0)), "20000000000");
}

TEST(RbasicFormat, PrintUsingAsQBasic)
{
    const std::vector<UsingCase> cases = {
        // From the first round (T6)
        {"##.##", {S(3.14159f)}, std::string(" 3.14", 5), 0},
        {"##.##", {S(123.456f)}, std::string("%123.46", 7), 0},
        {"##.##", {S(-1.5f)}, std::string("-1.50", 5), 0},
        {".##", {S(0.5f)}, std::string(".50", 3), 0},
        {"#.##", {S(-0.5f)}, std::string("-.50", 4), 0},
        {"##.##", {S(-0.5f)}, std::string("-0.50", 5), 0},
        {"+##.##", {I(5)}, std::string(" +5.00", 6), 0},
        {"+##.##", {I(-5)}, std::string(" -5.00", 6), 0},
        {"##.##-", {I(-5)}, std::string(" 5.00-", 6), 0},
        {"##.##-", {I(5)}, std::string(" 5.00 ", 6), 0},
        {"**##.##", {I(5)}, std::string("***5.00", 7), 0},
        {"**##.##", {I(-5)}, std::string("**-5.00", 7), 0},
        {"$$##.##", {I(5)}, std::string("  $5.00", 7), 0},
        {"$$##.##", {I(-5)}, std::string(" -$5.00", 7), 0},
        {"**$##.##", {I(5)}, std::string("***$5.00", 8), 0},
        {"**$##.##", {I(-5)}, std::string("**-$5.00", 8), 0},
        {"#,###.##", {L(1234567)}, std::string("%1,234,567.00", 13), 0},
        {"#,###.##", {I(1234)}, std::string("1,234.00", 8), 0},
        {"##,###", {I(-1234)}, std::string("-1,234", 6), 0},
        {"##.##^^^^", {I(1234)}, std::string(" 1.23E+03", 9), 0},
        {"##.##^^^^^", {I(1234)}, std::string(" 1.23E+003", 10), 0},
        {"##.##^^^^", {I(-1234)}, std::string("-1.23E+03", 9), 0},
        {"#.#^^^^", {I(0)}, std::string("0.0E+00", 7), 0},
        {".##^^^^", {I(1234)}, std::string(".12E+04", 7), 0},
        {"+.##^^^^", {I(1234)}, std::string("+.12E+04", 8), 0},
        {"+.##^^^^", {I(-1234)}, std::string("-.12E+04", 8), 0},
        {"##.##^^^^", {D(1e200)}, std::string(" 1.00D+%0", 9), 0},
        {"##.##^^^^", {S(1e-20f)}, std::string(" 1.00E-20", 9), 0},
        {"###", {I(-123)}, std::string("%-123", 5), 0},
        {"###", {S(123.5f)}, std::string("124", 3), 0},
        {"#", {S(0.5f)}, std::string("1", 1), 0},
        {"#", {S(1.5f)}, std::string("2", 1), 0},
        {"#", {S(2.5f)}, std::string("3", 1), 0},
        {"#", {S(-0.4f)}, std::string("-", 1), 0},
        {"##", {S(-0.4f)}, std::string("-0", 2), 0},
        {"###", {S(-0.4f)}, std::string(" -0", 3), 0},
        {"##.#", {S(0.05f)}, std::string(" 0.1", 4), 0},
        {"#.#", {S(2.25f)}, std::string("2.3", 3), 0},
        {"#.#", {S(2.35f)}, std::string("2.3", 3), 0},
        {"#.#", {S(0.25f)}, std::string("0.3", 3), 0},
        {"#.#", {S(0.35f)}, std::string("0.3", 3), 0},
        {"#.##", {S(9.995f)}, std::string("9.99", 4), 0},
        {"#####.##", {S(1e10f)}, std::string("% 1000.00E+07", 13), 0},
        {"##.##", {D(1.0 / 3)}, std::string(" 0.33", 5), 0},
        {"$$#,###.##", {S(1234.5f)}, std::string(" $1,234.50", 10), 0},
        {"**$#,##.##", {S(1234.5f)}, std::string("*$1,234.50", 10), 0},
        {"#,##", {I(1234)}, std::string("%1,234", 6), 0},
        {"#.#^^^^", {I(-1234)}, std::string("-.1E+04", 7), 0},
        {"##.##", {S(1e-10f)}, std::string(" 0.00", 5), 0},
        {"##.##", {I(0)}, std::string(" 0.00", 5), 0},
        {"Total: ##", {I(5)}, std::string("Total:  5", 9), 0},
        {"##  ##", {I(1), I(2)}, std::string(" 1   2", 6), 0},
        {"##  ##", {I(1), I(2), I(3)}, std::string(" 1   2 3  ", 10), 0},
        {"##", {I(1), I(2), I(3)}, std::string(" 1 2 3", 6), 0},
        {"_###", {I(5)}, std::string("# 5", 3), 0},
        {"_##_#", {I(5)}, std::string("#5#", 3), 0},
        {"#%", {I(5)}, std::string("5%", 2), 0},
        {"#", {I(10)}, std::string("%10", 3), 0},
        {"##", {I(100)}, std::string("%100", 4), 0},
        {"##.##", {S(0)}, std::string(" 0.00", 5), 0},
        {"#.##", {S(-0.001f)}, std::string("-.00", 4), 0},
        {"##.##", {S(99.995f)}, std::string("%100.00", 7), 0},
        {"##.##", {S(99.994f)}, std::string("99.99", 5), 0},
        {"$$###", {I(12345)}, std::string("%$12345", 7), 0},
        {"**###", {I(12345)}, std::string("12345", 5), 0},
        {"**$###", {I(12345)}, std::string("$12345", 6), 0},
        {"+#", {I(0)}, std::string("+0", 2), 0},
        {"#-", {I(0)}, std::string("0 ", 2), 0},
        {"#.#-", {S(-0.01f)}, std::string("0.0-", 4), 0},
        {"##.##", {S(2.675f)}, std::string(" 2.67", 5), 0},
        {"##.##", {D(2.675)}, std::string(" 2.68", 5), 0},
        {"##.##", {D(1.005)}, std::string(" 1.01", 5), 0},
        {"##.##", {S(1.005f)}, std::string(" 1.00", 5), 0},
        {"##########", {L(12345678)}, std::string("  12345678", 10), 0},
        {"##########", {D(123456789.0)}, std::string(" 123456789", 10), 0},
        {"##########.##", {D(1234567.891)}, std::string("   1234567.89", 13), 0},
        {"##########", {D(1234567890123.0)}, std::string("%1234567890123", 14), 0},
        {"###################", {D(12345678901234567890.0)}, std::string("%12345678901234570000", 21), 0},
        {"#.###############", {D(1.0 / 3)}, std::string("0.333333333333333", 17), 0},
        {"#.###############", {S1(1.0 / 3)}, std::string("0.333333343267441", 17), 0},
        {"#.#########", {S(0.1f)}, std::string("0.100000001", 11), 0},
        {"##.##^^^", {I(1234)}, std::string("%1234.00^^^", 11), 0},
        {"##.##^^", {I(1234)}, std::string("%1234.00^^", 10), 0},
        {"##.##^", {I(1234)}, std::string("%1234.00^", 9), 0},
        {"^^^^", {I(1234)}, std::string("^^^^", 4), 5},
        {"#^^^^", {I(1234)}, std::string("1E+03", 5), 0},
        {"#^^^^", {I(-1234)}, std::string("%-1E+03", 7), 0},
        {"##^^^^", {I(-1234)}, std::string("-1E+03", 6), 0},
        {"###^^^^", {I(1234)}, std::string(" 12E+02", 7), 0},
        {"#.^^^^", {I(1234)}, std::string("1.E+03", 6), 0},
        {"$$", {I(5)}, std::string("$5", 2), 0},
        {"**", {I(5)}, std::string("*5", 2), 0},
        {"$", {I(5)}, std::string("$", 1), 5},
        {"*", {I(5)}, std::string("*", 1), 5},
        {"**$", {I(5)}, std::string("*$5", 3), 0},
        {"$$.##", {I(5)}, std::string("$5.00", 5), 0},
        {"**.##", {I(5)}, std::string("*5.00", 5), 0},
        {"$$##.##^^^^", {I(5)}, std::string(" $50.00E-01", 11), 0},
        {"**#.#^^^^", {I(5)}, std::string("*50.0E-01", 9), 0},
        {"+$$##.##", {I(5)}, std::string("  +$5.00", 8), 0},
        {"$$##.##-", {I(-5)}, std::string("  $5.00-", 8), 0},
        {"##,.##", {I(1234)}, std::string("%1,234.00", 9), 0},
        {"#,", {I(1234)}, std::string("%1,234", 6), 0},
        {",##", {I(12)}, std::string(",12", 3), 0},
        {"#.#,#", {I(12)}, std::string("%12.0,", 6), 0},
        {"##.##,", {I(1234)}, std::string("%1234.00,", 9), 0},
        {"###,###,###", {L(1234567)}, std::string("  1,234,567", 11), 0},
        {"##,##.##", {S(-1234.5f)}, std::string("%-1,234.50", 10), 0},
        {"+", {I(5)}, std::string("+", 1), 5},
        {"-", {I(5)}, std::string("-", 1), 5},
        {".", {I(5)}, std::string(".", 1), 5},
        {"#.#.#", {S(1.5f)}, std::string("1.5", 3), 0},
        {"##", {I(32767)}, std::string("%32767", 6), 0},
        {"##", {I(-32768)}, std::string("%-32768", 7), 0},
        {"#####", {I(-32768)}, std::string("%-32768", 7), 0},
        {"#####", {L(40000)}, std::string("40000", 5), 0},
        {"##.##", {S(1e7f)}, std::string("% 1.00E+07", 10), 0},
        {"#########", {S(1e8f)}, std::string("100000000", 9), 0},
        {"##.##^^^^", {S(9.995e9f)}, std::string(" 9.99E+09", 9), 0},
        {"##.##^^^^", {S(0.0f)}, std::string(" 0.00E+00", 9), 0},
        {"##.##^^^^", {D(1e-200)}, std::string(" 1.00D-%0", 9), 0},
        {"##.##^^^^^", {D(1e-200)}, std::string(" 1.00D-200", 10), 0},
        {"+##.##^^^^", {I(0)}, std::string(" +0.00E+00", 10), 0},
        {".##^^^^", {I(0)}, std::string(".00E+00", 7), 0},
        {".##^^^^", {S(-0.5f)}, std::string("%-.50E+00", 9), 0},
        {"#.##^^^^-", {I(-5)}, std::string("5.00E+00-", 9), 0},
        {"#.##-^^^^", {I(-5)}, std::string("5.00-^^^^", 9), 0},
        {"##.##", {S(-99.995f)}, std::string("%-100.00", 8), 0},
        {"-##.##", {I(5)}, std::string("- 5.00", 6), 0},
        {"-##.##", {I(-5)}, std::string("--5.00", 6), 0},
        {"(##.##)", {I(-5)}, std::string("(-5.00)", 7), 0},
        {"#.##", {D(1e300)}, std::string("%0.10D+%1", 9), 0},
        {"#.##", {D(-1e300)}, std::string("%-.10D+%1", 9), 0},
        {"##.##", {S(1e38f)}, std::string("% 1.00E+38", 10), 0},
        {"&", {T(std::string("abc", 3))}, std::string("abc", 3), 0},
        {"!", {T(std::string("abc", 3))}, std::string("a", 1), 0},
        {"\\  \\", {T(std::string("abcdef", 6))}, std::string("abcd", 4), 0},
        {"\\  \\", {T(std::string("ab", 2))}, std::string("ab  ", 4), 0},
        {"\\\\", {T(std::string("abcdef", 6))}, std::string("ab", 2), 0},
        {"!", {T(std::string("", 0))}, std::string(" ", 1), 0},
        {"&!&",
         {T(std::string("ab", 2)), T(std::string("cd", 2)), T(std::string("ef", 2))},
         std::string("abcef", 5),
         0},
        {"[&]", {T(std::string("x", 1)), T(std::string("y", 1))}, std::string("[x][y]", 6), 0},
        {"&", {I(5)}, std::string("", 0), 13},
        {"##", {T(std::string("x", 1))}, std::string("", 0), 13},
        {"abc", {I(5)}, std::string("abc", 3), 5},
        {"", {I(5)}, std::string("", 0), 5},
        {"abc", {T(std::string("x", 1))}, std::string("abc", 3), 5},
        {"[!]", {T(std::string("ab", 2)), T(std::string("cd", 2))}, std::string("[a][c]", 6), 0},
        {"\\ \\", {T(std::string("abcdef", 6))}, std::string("abc", 3), 0},
        {"_&&", {T(std::string("x", 1))}, std::string("&x", 2), 0},
        {"_\\\\", {T(std::string("ab", 2))}, std::string("\\\\", 2), 5},
        {"&_!", {T(std::string("ab", 2))}, std::string("ab!", 3), 0},
        {"\\x\\", {T(std::string("abcdef", 6))}, std::string("\\x\\", 3), 5},
        {"#&", {I(5), T(std::string("a", 1))}, std::string("5a", 2), 0},
        {"!##", {T(std::string("a", 1)), I(5)}, std::string("a 5", 3), 0},
        {"##_", {I(5)}, std::string(" 5_", 3), 0},
        {"_", {T(std::string("x", 1))}, std::string("_", 1), 5},
        {"\\", {T(std::string("abc", 3))}, std::string("\\", 1), 5},
        {"!!", {T(std::string("ab", 2)), T(std::string("cd", 2))}, std::string("ac", 2), 0},
        {"a&b&c", {T(std::string("1", 1))}, std::string("a1b", 3), 0},
        {"a!b!c",
         {T(std::string("1", 1)), T(std::string("2", 1)), T(std::string("3", 1))},
         std::string("a1b2ca3b", 8),
         0},
        {"&", {T(std::string("x", 1)), I(5)}, std::string("x", 1), 13},
        // From the second round (T7)
        {"##", {L(9999999)}, std::string("% 1E+07", 7), 0},
        {"##", {S(1e7f)}, std::string("% 1E+07", 7), 0},
        {"##", {S(9999999.0f)}, std::string("% 1E+07", 7), 0},
        {"##", {S(16777216.0f)}, std::string("% 2E+07", 7), 0},
        {"##", {S(1e6f)}, std::string("% 1E+06", 7), 0},
        {"##", {S(999999.0f)}, std::string("%999999", 7), 0},
        {"##", {S(1234567.0f)}, std::string("% 1E+06", 7), 0},
        {"##", {D(1e15)}, std::string("% 1D+15", 7), 0},
        {"##", {D(1e16)}, std::string("% 1D+16", 7), 0},
        {"##", {D(9999999999999999.0)}, std::string("% 1D+16", 7), 0},
        {"##", {D(1e17)}, std::string("% 1D+17", 7), 0},
        {"##", {D(1e20)}, std::string("% 1D+20", 7), 0},
        {"##", {D(1e21)}, std::string("% 1D+21", 7), 0},
        {"##", {D(1e22)}, std::string("% 1D+22", 7), 0},
        {"##", {D(1e25)}, std::string("% 1D+25", 7), 0},
        {"##", {D(123456789012345678901234.0)}, std::string("% 1D+23", 7), 0},
        {"#.##", {D(1e16)}, std::string("%0.10D+17", 9), 0},
        {"##", {L(2147483647)}, std::string("% 2E+09", 7), 0},
        {"##", {S(-1e7f)}, std::string("%-1E+07", 7), 0},
        {"##", {L(-9999999)}, std::string("%-1E+07", 7), 0},
        {"##", {S1(1e7 - 1)}, std::string("% 1E+07", 7), 0},
        {"##.##", {S(1e7f)}, std::string("% 1.00E+07", 10), 0},
        {"#########", {S(1e7f)}, std::string(" 10000000", 9), 0},
        {"##", {S(1e20f)}, std::string("% 1E+20", 7), 0},
        {"#####", {S(1e30f)}, std::string("% 1000E+27", 10), 0},
        {"##", {S(1.5e7f)}, std::string("% 2E+07", 7), 0},
        {"+##.##^^^^", {I(1234)}, std::string("+12.34E+02", 10), 0},
        {"#.##^^^^", {S(9.999f)}, std::string("0.10E+02", 8), 0},
        {"##.##^^^^", {L(99999)}, std::string(" 1.00E+05", 9), 0},
        {"#.##^^^^", {S(0.0001f)}, std::string("0.10E-03", 8), 0},
        {"#.##^^^^", {S(-9.999f)}, std::string("-.10E+02", 8), 0},
        {".##^^^^", {S(0.9999f)}, std::string(".10E+01", 7), 0},
        {"#^^^^", {S(9.6f)}, std::string("1E+01", 5), 0},
        {"#^^^^^", {I(1234)}, std::string("1E+003", 6), 0},
        {"##.##^^^^^^", {I(1234)}, std::string(" 1.23E+003^", 11), 0},
        {"##.##^^^^^^^", {I(1234)}, std::string(" 1.23E+003^^", 12), 0},
        {"$$#.#^^^^", {I(-5)}, std::string("-$5.0E+00", 9), 0},
        {"**#.#^^^^", {I(-5)}, std::string("-50.0E-01", 9), 0},
        {"#.#^^^^", {I(1234)}, std::string("0.1E+04", 7), 0},
        {"##.##^^^^", {S(1e38f)}, std::string(" 1.00E+38", 9), 0},
        {"##.##^^^^", {S(1e-38f)}, std::string(" 1.00E-38", 9), 0},
        {"##.##^^^^", {D(1e300)}, std::string(" 1.00D+%0", 9), 0},
        {"##.##^^^^^", {D(1e300)}, std::string(" 1.00D+300", 10), 0},
        {"#.##^^^^-", {I(5)}, std::string("5.00E+00 ", 9), 0},
        {"+#.##^^^^", {I(-5)}, std::string("-5.00E+00", 9), 0},
        {"##,###.##^^^^", {I(1234)}, std::string(" 12340.00E-01", 13), 0},
        {"##.##^^^^", {D(-1e-300)}, std::string("-1.00D-%0", 9), 0},
        {"#.###############^^^^", {D(1.0 / 3)}, std::string("0.333333333333333D+00", 21), 0},
        {"#.###################", {D(1.0 / 3)}, std::string("0.3333333333333333000", 21), 0},
        {"##.##", {S(-0.005f)}, std::string("-0.00", 5), 0},
        {"##.##", {S(0.005f)}, std::string(" 0.00", 5), 0},
        {"##.##", {S(0.015f)}, std::string(" 0.01", 5), 0},
        {"##.##", {D(0.015)}, std::string(" 0.02", 5), 0},
        {"##.##", {D(0.025)}, std::string(" 0.03", 5), 0},
        {"##.##", {S(1.125f)}, std::string(" 1.13", 5), 0},
        {"##.##", {D(1.135)}, std::string(" 1.14", 5), 0},
        {"#", {S(-0.5f)}, std::string("%-1", 3), 0},
        {"#", {S(-1.5f)}, std::string("%-2", 3), 0},
        {"##", {S(0)}, std::string(" 0", 2), 0},
        {"#.#", {S(-0.04f)}, std::string("-.0", 3), 0},
        {"##.#", {S(-0.04f)}, std::string("-0.0", 4), 0},
        {"+#.#", {S(-0.04f)}, std::string("-0.0", 4), 0},
        {"#.#-", {S(0.04f)}, std::string("0.0 ", 4), 0},
        {"##", {D(0.5)}, std::string(" 1", 2), 0},
        {"$$,###.##", {S(1234.5f)}, std::string("$1,234.50", 9), 0},
        {"**,###.##", {S(1234.5f)}, std::string("*1,234.50", 9), 0},
        {"**$,###.##", {S(-1234.5f)}, std::string("-$1,234.50", 10), 0},
        {"$$###.##", {S(-1234.5f)}, std::string("%-$1234.50", 10), 0},
        {"**###.##", {S(-1234.5f)}, std::string("-1234.50", 8), 0},
        {"**$###.##", {S(-12345.5f)}, std::string("%-$12345.50", 11), 0},
        {"##", {I(-32768)}, std::string("%-32768", 7), 0},
        {"######", {I(-32768)}, std::string("-32768", 6), 0},
        {"######", {L(-2147483647 - 1)}, std::string("%-21475E+05", 11), 0},
        {"############", {L(-2147483647 - 1)}, std::string(" -2147483648", 12), 0},
        {"##.##", {D(0.0001)}, std::string(" 0.00", 5), 0},
        {"+", {T(std::string("x", 1))}, std::string("+", 1), 5},
        {"**.##", {I(-5)}, std::string("-5.00", 5), 0},
        {"$$.##", {I(-5)}, std::string("%-$5.00", 7), 0},
        {"**$.##", {S(-0.5f)}, std::string("-$0.50", 6), 0},
        {"$$#", {I(0)}, std::string(" $0", 3), 0},
        {"**#", {I(0)}, std::string("**0", 3), 0},
        {"##.##", {I(1)}, std::string(" 1.00", 5), 0},
        {"###.###,", {I(1)}, std::string("  1.000,", 8), 0},
        {"###,.##", {I(1)}, std::string("   1.00", 7), 0},
        {".#,", {I(1)}, std::string("%1.0,", 5), 0},
        {",.#", {I(1)}, std::string(",%1.0", 5), 0},
        {"#,,#", {I(12345)}, std::string("%12,345", 7), 0},
        {"#,#,#", {L(1234567)}, std::string("%1,234,567", 10), 0},
        {"#.##", {S(1.995f)}, std::string("2.00", 4), 0},
        {"#.##", {D(1.995)}, std::string("2.00", 4), 0},
        {"#", {S(9.5f)}, std::string("%10", 3), 0},
        {"#.#", {D(9.95)}, std::string("9.9", 3), 0},
        {"\\   \\", {T(std::string("ab", 2))}, std::string("ab   ", 5), 0},
        {"\\\\\\\\", {T(std::string("abcdef", 6))}, std::string("ab", 2), 0},
        {"&&", {T(std::string("a", 1)), T(std::string("b", 1))}, std::string("ab", 2), 0},
        {"__", {T(std::string("x", 1))}, std::string("_", 1), 5},
        {"_", {I(5)}, std::string("_", 1), 5},
        {"x##", {I(1)}, std::string("x 1", 3), 0},
        {"##y##", {I(1), I(2)}, std::string(" 1y 2", 5), 0},
        {"#$$##", {I(5)}, std::string("5", 1), 0},
        {"#**##", {I(5)}, std::string("5", 1), 0},
        {"$#", {I(5)}, std::string("$5", 2), 0},
        {"*#", {I(5)}, std::string("*5", 2), 0},
        {"##$$", {I(5)}, std::string(" 5", 2), 0},
        {"##**", {I(5)}, std::string(" 5", 2), 0},
        {"#*$", {I(5)}, std::string("5*$", 3), 0},
        {"**$$#", {I(5)}, std::string("*$5$", 4), 0},
        {"$$$#", {I(5)}, std::string("$5$", 3), 0},
        {"***#", {I(5)}, std::string("*5*", 3), 0},
        {"#.$$", {I(5)}, std::string("5.", 2), 0},
        {"#.**", {I(5)}, std::string("5.", 2), 0},
        {"++#", {I(5)}, std::string("++5", 3), 0},
        {"+-#", {I(5)}, std::string("+-5", 3), 0},
        {"#+", {I(5)}, std::string("5+", 2), 0},
        {"#+", {I(-5)}, std::string("5-", 2), 0},
        {"##.##+", {I(-5)}, std::string(" 5.00-", 6), 0},
        {"##.##--", {I(-5)}, std::string(" 5.00--", 7), 0},
        {"+##.##-", {I(-5)}, std::string(" -5.00-", 7), 0},
        {"&", {T(std::string("x\000y", 3))}, std::string("x\000y", 3), 0},
        {"!", {T(std::string("\000", 1))}, std::string("\000", 1), 0},
        // From the third round (T8)
        {"##", {D(99999995.0)}, "% 1D+08", 0},
        {"##", {D(99999.5)}, "%100000", 0},
        {"##", {D(9999995.0)}, "% 1D+07", 0},
        {"##", {D(9999999.0)}, "% 1D+07", 0},
        {"##", {D(99999999.0)}, "% 1D+08", 0},
        {"###", {D(9999999.4)}, "%9999999", 0},
        {"###", {D(99999995.0)}, "% 10D+07", 0},
        {"###", {D(999999.5)}, "%1000000", 0},
        {"###", {D(999999.6)}, "%1000000", 0},
        {"###", {D(99999.5)}, "%100000", 0},
        {"###", {D(1234567.5)}, "%1234568", 0},
        {"###", {D(9999995.0)}, "%9999995", 0},
        {"###", {D(9999999.0)}, "%9999999", 0},
        {"###", {D(99999999.0)}, "% 10D+07", 0},
        {"###", {D(9999990.5)}, "%9999991", 0},
        {"#####", {D(9999999.4)}, "%9999999", 0},
        {"#####", {D(99999995.0)}, "%99999995", 0},
        {"#####", {D(999999.5)}, "%1000000", 0},
        {"#####", {D(9999999.5)}, "%10000000", 0},
        {"#####", {D(9999999.6)}, "%10000000", 0},
        {"#####", {D(999999.6)}, "%1000000", 0},
        {"#####", {D(99999.5)}, "%100000", 0},
        {"#####", {D(1234567.5)}, "%1234568", 0},
        {"#####", {D(9999999.9)}, "%10000000", 0},
        {"#####", {D(99999999.9)}, "%100000000", 0},
        {"#####", {D(99999999.5)}, "%100000000", 0},
        {"#####", {D(9999999.5)}, "%10000000", 0},
        {"#####", {D(9999995.0)}, "%9999995", 0},
        {"#####", {D(9999999.0)}, "%9999999", 0},
        {"#####", {D(99999999.0)}, "%99999999", 0},
        {"#####", {D(9999990.5)}, "%9999991", 0},
        {"##.#", {D(99999995.0)}, "% 1.0D+08", 0},
        {"##.#", {D(999999.5)}, "%999999.5", 0},
        {"##.#", {D(999999.6)}, "%999999.6", 0},
        {"##.#", {D(99999.5)}, "%99999.5", 0},
        {"##.#", {D(9999995.0)}, "% 1.0D+07", 0},
        {"##.#", {D(9999999.0)}, "% 1.0D+07", 0},
        {"##.#", {D(99999999.0)}, "% 1.0D+08", 0},
        {"#.##^^^^", {D(9999999.4)}, "0.10D+08", 0},
        {"#.##^^^^", {D(99999995.0)}, "0.10D+09", 0},
        {"#.##^^^^", {D(999999.5)}, "0.10D+07", 0},
        {"#.##^^^^", {D(9999999.5)}, "0.10D+08", 0},
        {"#.##^^^^", {D(9999999.6)}, "0.10D+08", 0},
        {"#.##^^^^", {D(999999.6)}, "0.10D+07", 0},
        {"#.##^^^^", {D(99999.5)}, "0.10D+06", 0},
        {"#.##^^^^", {D(1234567.5)}, "0.12D+07", 0},
        {"#.##^^^^", {D(9999999.9)}, "0.10D+08", 0},
        {"#.##^^^^", {D(99999999.9)}, "0.10D+09", 0},
        {"#.##^^^^", {D(99999999.5)}, "0.10D+09", 0},
        {"#.##^^^^", {D(9999999999.5)}, "0.10D+11", 0},
        {"#.##^^^^", {D(9.5e15)}, "0.95D+16", 0},
        {"#.##^^^^", {D(9999999.5)}, "0.10D+08", 0},
        {"#.##^^^^", {D(9999995.0)}, "0.10D+08", 0},
        {"#.##^^^^", {D(9999999.0)}, "0.10D+08", 0},
        {"#.##^^^^", {D(99999999.0)}, "0.10D+09", 0},
        {"#.##^^^^", {D(999999999.5)}, "0.10D+10", 0},
        {"#.##^^^^", {D(9999990.5)}, "0.10D+08", 0},
        {"##.##^^^^", {D(9999999.4)}, " 1.00D+07", 0},
        {"##.##^^^^", {D(99999995.0)}, " 1.00D+08", 0},
        {"##.##^^^^", {D(999999.5)}, " 1.00D+06", 0},
        {"##.##^^^^", {D(9999999.5)}, " 1.00D+07", 0},
        {"##.##^^^^", {D(9999999.6)}, " 1.00D+07", 0},
        {"##.##^^^^", {D(999999.6)}, " 1.00D+06", 0},
        {"##.##^^^^", {D(99999.5)}, " 1.00D+05", 0},
        {"##.##^^^^", {D(1234567.5)}, " 1.23D+06", 0},
        {"##.##^^^^", {D(9999999.9)}, " 1.00D+07", 0},
        {"##.##^^^^", {D(99999999.9)}, " 1.00D+08", 0},
        {"##.##^^^^", {D(99999999.5)}, " 1.00D+08", 0},
        {"##.##^^^^", {D(9999999999.5)}, " 1.00D+10", 0},
        {"##.##^^^^", {D(9.5e15)}, " 9.50D+15", 0},
        {"##.##^^^^", {D(9999999.5)}, " 1.00D+07", 0},
        {"##.##^^^^", {D(9999995.0)}, " 1.00D+07", 0},
        {"##.##^^^^", {D(9999999.0)}, " 1.00D+07", 0},
        {"##.##^^^^", {D(99999999.0)}, " 1.00D+08", 0},
        {"##.##^^^^", {D(999999999.5)}, " 1.00D+09", 0},
        {"##.##^^^^", {D(9999990.5)}, " 1.00D+07", 0},
        {"#########", {D(9999999.4)}, "  9999999", 0},
        {"#########", {D(99999995.0)}, " 99999995", 0},
        {"#########", {D(999999.5)}, "  1000000", 0},
        {"#########", {D(9999999.5)}, " 10000000", 0},
        {"#########", {D(9999999.6)}, " 10000000", 0},
        {"#########", {D(999999.6)}, "  1000000", 0},
        {"#########", {D(99999.5)}, "   100000", 0},
        {"#########", {D(1234567.5)}, "  1234568", 0},
        {"#########", {D(9999999.9)}, " 10000000", 0},
        {"#########", {D(99999999.9)}, "100000000", 0},
        {"#########", {D(99999999.5)}, "100000000", 0},
        {"#########", {D(9999999999.5)}, "%10000000000", 0},
        {"#########", {D(9999999.5)}, " 10000000", 0},
        {"#########", {D(9999995.0)}, "  9999995", 0},
        {"#########", {D(9999999.0)}, "  9999999", 0},
        {"#########", {D(99999999.0)}, " 99999999", 0},
        {"#########", {D(999999999.5)}, "%1000000000", 0},
        {"#########", {D(9999990.5)}, "  9999991", 0},
        {"##.##", {D(9.995)}, " 9.99", 0},
        {"#.##", {D(9.995)}, "9.99", 0},
        {"#.##", {D(99.995)}, "%100.00", 0},
        {"#", {D(9.5)}, "%10", 0},
        {"##", {D(99.5)}, "%100", 0},
        {"##", {D(999.5)}, "%1000", 0},
        {"##", {D(9999.5)}, "%10000", 0},
        {"##", {D(99999.5)}, "%100000", 0},
        {"##.#", {D(999.95)}, "%1000.0", 0},
        {"+**##.##", {I(5)}, "***+5.00", 0},
        {"**+##.##", {I(5)}, "*5+", 0},
        {"-**##.##", {I(5)}, "-***5.00", 0},
        {"+$$##", {I(-5)}, "  -$5", 0},
        {"$$+##", {I(5)}, "$5+", 0},
        {"**$##.##-", {I(-5)}, "***$5.00-", 0},
        {"+**$##.##", {I(-5)}, "***-$5.00", 0},
        {"$$##.##^^^^-", {I(-5)}, "$500.00E-02-", 0},
        {"+#,###.##", {I(1234)}, "+1,234.00", 0},
        {"#,###.##-", {I(-1234)}, "1,234.00-", 0},
        {"**#,###", {I(1234)}, "**1,234", 0},
        {"##", {S(1e06f)}, "% 1E+06", 0},
        {"###", {S(1e06f)}, "%1000000", 0},
        {"####", {S(1e07f)}, "%10000000", 0},
        {"##", {D(123456.0)}, "%123456", 0},
        {"##", {D(1234567.0)}, "% 1D+06", 0},
        {"#", {D(12345.0)}, "%12345", 0},
        {"#", {D(123456.0)}, "%1D+05", 0},
        {".", {S(0.5f)}, ".", 5},
        {".#", {I(12345)}, "%.1E+05", 0},
        {".#", {L(123456)}, "%.1E+06", 0},
        {".#", {L(1234567)}, "%.1E+07", 0},
        {"$$", {I(12345)}, "%$12345", 0},
        {"$$", {L(123456)}, "%$1E+05", 0},
        {"**", {L(123456)}, "%123456", 0},
        {"**", {L(1234567)}, "%*1E+06", 0},
        {"+#", {L(123456)}, "%+1E+05", 0},
        {"+#", {L(1234567)}, "%+1E+06", 0},
        {"#-", {L(-123456)}, "%1E+05-", 0},
        {"#-", {L(-1234567)}, "%1E+06-", 0},
        {"#,", {L(123456)}, "% 1E+05", 0},
        {"#,", {L(1234567)}, "% 1E+06", 0},
        {"#.##", {L(-123456)}, "%-.12E+06", 0},
        {"#.##", {L(-1234567)}, "%-.12E+07", 0},
        {"**$#", {L(123456)}, "%$123456", 0},
        {"**$#", {L(1234567)}, "%$1234567", 0},
        {"###", {L(-1234567)}, "%-12E+05", 0},
        {"###", {L(-12345678)}, "%-12E+06", 0},
        {"##", {I(-12345)}, "%-12345", 0},
        {"##", {L(-123456)}, "%-1E+05", 0},
        {"##", {L(-1234567)}, "%-1E+06", 0},
    };
    for(const UsingCase &c : cases)
    {
        int         err;
        std::string out = print_using(c.format, c.args, &err);
        EXPECT_EQ(out, c.expected) << c.format;
        EXPECT_EQ(err, c.err) << c.format;
    }
}

TEST(RbasicFormat, PrintUsingRoundsTheSixteenDigits)
{
    // F$ = "#.#": PRINT USING F$; 1.25; 1.35; ... and the like, as one statement each.
    int err;
    EXPECT_EQ(print_using("#.#", {S(1.25f), S(1.35f), S(1.45f), S(1.55f), S(1.65f)}, &err), "1.31.41.51.51.6");
    EXPECT_EQ(print_using("#", {I(0), I(1), I(9), I(-1), I(10), S(.4999f)}, &err), "019%-1%100");
    EXPECT_EQ(print_using("#.#",
                          {S(.05f), S(.15f), S(.25f), S(.35f), S(.45f), S(.55f), S(.65f), S(.75f), S(.85f), S(.95f)},
                          &err),
              "0.10.20.30.30.40.60.60.80.90.9");
    EXPECT_EQ(
        print_using("#.#", {D(.05), D(.15), D(.25), D(.35), D(.45), D(.55), D(.65), D(.75), D(.85), D(.95)}, &err),
        "0.10.20.30.40.50.60.70.80.91.0");
    EXPECT_EQ(print_using("##", {I(1), I(2)}, &err), " 1 2");
}

TEST(RbasicFormat, PrintUsingEmptyFormat)
{
    rbrt_using u;
    EXPECT_EQ(rbrt_using_begin(&u, (const uint8_t *)"", 0), RB_ERR_ILLEGAL_FUNCTION_CALL);
}

TEST(RbasicFormat, PrintUsingOverflowWithFractions)
{
    // A number with a fraction, far too wide for its field, takes its exponent form with a wrong exponent in QBasic
    // ("##" with 1234567.5# printed "% 1D+05", with 9999999.5# "% 1D-01"). RBASIC prints the right one.
    int err;
    EXPECT_EQ(print_using("##", {D(1234567.5)}, &err), "% 1D+06");
    EXPECT_EQ(print_using("##", {D(9999999.5)}, &err), "% 1D+07");
    EXPECT_EQ(print_using("###", {D(9999999.5)}, &err), "% 10D+06");
    EXPECT_EQ(print_using("##.#", {D(9999999.4)}, &err), "% 1.0D+07");  // as QBasic
}