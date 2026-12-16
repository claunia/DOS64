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
 * @file mode_tests.cpp
 * @brief Unit tests for MODE's command line.
 */

#include <string>

#include <gtest/gtest.h>

#include <mode/parse.h>

namespace
{

/** Parses a copy of @p text. */
mode_error parse(const char *text, mode_request &request)
{
    static std::string buffer;

    buffer = text;

    return mode_parse(buffer.data(), &request);
}

}  // namespace

TEST(ModeParse, NothingIsTheStatusOfEverything)
{
    mode_request r;

    ASSERT_EQ(parse("", r), MODE_OK);
    EXPECT_EQ(r.action, MODE_STATUS_ALL);
    EXPECT_FALSE(r.status);
    ASSERT_EQ(parse("  /sta ", r), MODE_OK);
    EXPECT_EQ(r.action, MODE_STATUS_ALL);
    EXPECT_TRUE(r.status);
    EXPECT_EQ(parse("/X", r), MODE_INVALID_PARAMETER);
    EXPECT_STREQ(r.bad, "/X");
}

TEST(ModeParse, DisplayAdapters)
{
    mode_request r;

    ASSERT_EQ(parse("co80,43", r), MODE_OK);
    EXPECT_EQ(r.action, MODE_DISPLAY);
    EXPECT_EQ(r.adapter, MODE_ADAPTER_CO80);
    EXPECT_EQ(r.lines, 43u);
    ASSERT_EQ(parse("40", r), MODE_OK);
    EXPECT_EQ(r.adapter, MODE_ADAPTER_40);
    EXPECT_EQ(r.lines, 0u);
    ASSERT_EQ(parse("MONO", r), MODE_OK);
    EXPECT_EQ(r.adapter, MODE_ADAPTER_MONO);
    ASSERT_EQ(parse("BW80,R,T", r), MODE_OK);
    EXPECT_EQ(r.adapter, MODE_ADAPTER_BW80);
    EXPECT_EQ(r.shift, 'R');
    EXPECT_TRUE(r.test);
    ASSERT_EQ(parse(",50", r), MODE_OK);
    EXPECT_EQ(r.adapter, MODE_ADAPTER_KEEP);
    EXPECT_EQ(r.lines, 50u);
    EXPECT_EQ(parse("80,44", r), MODE_INVALID_PARAMETER);
    EXPECT_STREQ(r.bad, "44");
    EXPECT_EQ(parse("CO90", r), MODE_INVALID_PARAMETER);
    EXPECT_STREQ(r.bad, "CO90");
}

TEST(ModeParse, Console)
{
    mode_request r;

    ASSERT_EQ(parse("con", r), MODE_OK);
    EXPECT_EQ(r.action, MODE_CON_STATUS);
    ASSERT_EQ(parse("CON: /STATUS", r), MODE_OK);
    EXPECT_EQ(r.action, MODE_CON_STATUS);
    EXPECT_TRUE(r.status);
    ASSERT_EQ(parse("CON COLS=80 LINES=50", r), MODE_OK);
    EXPECT_EQ(r.action, MODE_DISPLAY);
    EXPECT_EQ(r.adapter, MODE_ADAPTER_KEEP);
    EXPECT_EQ(r.columns, 80u);
    EXPECT_EQ(r.lines, 50u);
    ASSERT_EQ(parse("con:rate=32 delay=1", r), MODE_OK);
    EXPECT_EQ(r.action, MODE_DISPLAY);
    EXPECT_EQ(r.rate, 32u);
    EXPECT_EQ(r.delay, 1u);
    EXPECT_EQ(parse("CON RATE=33", r), MODE_INVALID_PARAMETER);
    EXPECT_STREQ(r.bad, "RATE=33");
    EXPECT_EQ(parse("CON DELAY=0", r), MODE_INVALID_PARAMETER);
    EXPECT_EQ(parse("CON COLS=132", r), MODE_INVALID_PARAMETER);
    EXPECT_EQ(parse("CON 43", r), MODE_INVALID_PARAMETER);
    EXPECT_EQ(parse("CON BAUD=96", r), MODE_INVALID_PARAMETER);
}

TEST(ModeParse, CodePages)
{
    mode_request r;

    ASSERT_EQ(parse("CON CP SELECT=850", r), MODE_OK);
    EXPECT_EQ(r.action, MODE_CODEPAGE);
    EXPECT_STREQ(r.codepage, "SELECT=850");
    ASSERT_EQ(parse("con: codepage /status", r), MODE_OK);
    EXPECT_EQ(r.action, MODE_CODEPAGE);
    EXPECT_STREQ(r.codepage, "/STATUS");
    ASSERT_EQ(parse("LPT1 CP REFRESH", r), MODE_OK);
    EXPECT_EQ(r.action, MODE_CODEPAGE);
    EXPECT_EQ(r.port, 1u);
}

TEST(ModeParse, CodePageOperations)
{
    mode_request r;

    ASSERT_EQ(parse("CON CP", r), MODE_OK);
    EXPECT_EQ(r.action, MODE_CODEPAGE);
    EXPECT_EQ(r.cp_operation, MODE_CP_STATUS);
    ASSERT_EQ(parse("con codepage /sta", r), MODE_OK);
    EXPECT_EQ(r.cp_operation, MODE_CP_STATUS);
    EXPECT_TRUE(r.status);

    ASSERT_EQ(parse("CON CP SELECT=850", r), MODE_OK);
    EXPECT_EQ(r.cp_operation, MODE_CP_SELECT);
    ASSERT_EQ(r.codepage_count, 1u);
    EXPECT_EQ(r.codepages[0], 850u);
    ASSERT_EQ(parse("con: cp sel = 852", r), MODE_OK);
    EXPECT_EQ(r.cp_operation, MODE_CP_SELECT);
    EXPECT_EQ(r.codepages[0], 852u);

    ASSERT_EQ(parse("CON CP REF", r), MODE_OK);
    EXPECT_EQ(r.cp_operation, MODE_CP_REFRESH);
    ASSERT_EQ(parse("CON CP REFRESH", r), MODE_OK);
    EXPECT_EQ(r.cp_operation, MODE_CP_REFRESH);
}

TEST(ModeParse, CodePagePrepare)
{
    mode_request r;

    ASSERT_EQ(parse("CON CP PREPARE=((850,437) C:\\DOS64\\EGA.CPI)", r), MODE_OK);
    EXPECT_EQ(r.cp_operation, MODE_CP_PREPARE);
    ASSERT_EQ(r.codepage_count, 2u);
    EXPECT_EQ(r.codepages[0], 850u);
    EXPECT_EQ(r.codepages[1], 437u);
    EXPECT_STREQ(r.cp_file, "C:\\DOS64\\EGA.CPI");

    // Empty places, blanks between the code pages and none before the file.
    ASSERT_EQ(parse("con cp prep = ( ( ,850 852,,866 )ega2.cpi )", r), MODE_OK);
    ASSERT_EQ(r.codepage_count, 3u);
    EXPECT_EQ(r.codepages[2], 866u);
    EXPECT_STREQ(r.cp_file, "EGA2.CPI");

    EXPECT_EQ(parse("CON CP PREP=((850))", r), MODE_INVALID_PARAMETER);
    EXPECT_EQ(parse("CON CP PREP=(850) EGA.CPI", r), MODE_INVALID_PARAMETER);
    EXPECT_EQ(parse("CON CP PREP=(() EGA.CPI)", r), MODE_INVALID_PARAMETER);
    EXPECT_EQ(parse("CON CP PREP=((85X) EGA.CPI)", r), MODE_INVALID_PARAMETER);
    EXPECT_STREQ(r.bad, "85X");
    EXPECT_EQ(parse("CON CP PREP=((1,2,3,4,5,6,7,8,9,10,11,12,13) EGA.CPI)", r), MODE_TOO_MANY);
    EXPECT_STREQ(r.bad, "13");
    EXPECT_EQ(parse("CON CP SELECT=0", r), MODE_INVALID_PARAMETER);
    EXPECT_EQ(parse("CON CP SELECT 850", r), MODE_INVALID_PARAMETER);
    EXPECT_STREQ(r.bad, "SELECT");
    EXPECT_EQ(parse("CON CP SWITCH=850", r), MODE_INVALID_PARAMETER);
    EXPECT_STREQ(r.bad, "SWITCH");
    EXPECT_EQ(parse("CON CP /X", r), MODE_INVALID_PARAMETER);
    EXPECT_EQ(parse("CON CP REFRESH NOW", r), MODE_INVALID_PARAMETER);
}

TEST(ModeParse, SerialShortForm)
{
    mode_request r;

    ASSERT_EQ(parse("COM1:96,N,8,1,P", r), MODE_OK);
    EXPECT_EQ(r.action, MODE_SERIAL);
    EXPECT_EQ(r.port, 1u);
    EXPECT_EQ(r.baud, 9600ul);
    EXPECT_EQ(r.parity, 'N');
    EXPECT_EQ(r.data_bits, 8u);
    EXPECT_EQ(r.stop_halves, 2u);
    EXPECT_EQ(r.retry, 'P');
    ASSERT_EQ(parse("com2 19200, e, 7", r), MODE_OK);
    EXPECT_EQ(r.port, 2u);
    EXPECT_EQ(r.baud, 19200ul);
    EXPECT_EQ(r.parity, 'E');
    EXPECT_EQ(r.data_bits, 7u);
    EXPECT_EQ(r.stop_halves, 0u);
    ASSERT_EQ(parse("COM3:,,5,1.5", r), MODE_OK);
    EXPECT_EQ(r.baud, 0ul);
    EXPECT_EQ(r.parity, '\0');
    EXPECT_EQ(r.data_bits, 5u);
    EXPECT_EQ(r.stop_halves, 3u);
    ASSERT_EQ(parse("COM4 115", r), MODE_OK);
    EXPECT_EQ(r.baud, 115200ul);
    ASSERT_EQ(parse("COM4 11", r), MODE_OK);
    EXPECT_EQ(r.baud, 110ul);
    EXPECT_EQ(parse("COM1 97", r), MODE_INVALID_BAUD);
    EXPECT_STREQ(r.bad, "97");
    EXPECT_EQ(parse("COM1 96,X", r), MODE_INVALID_PARAMETER);
    EXPECT_EQ(parse("COM1 96,N,9", r), MODE_INVALID_PARAMETER);
    EXPECT_EQ(parse("COM1 96,N,8,3", r), MODE_INVALID_PARAMETER);
    EXPECT_EQ(parse("COM1 96,N,8,1,P,X", r), MODE_TOO_MANY);
    EXPECT_STREQ(r.bad, "X");
}

TEST(ModeParse, SerialFlowControl)
{
    mode_request r;

    ASSERT_EQ(parse("COM2 XON=ON OCTS=on ODSR=OFF IDSR=OFF DTR=HS RTS=hs TO=30", r), MODE_OK);
    EXPECT_EQ(r.action, MODE_SERIAL);
    EXPECT_EQ(r.xon, 'Y');
    EXPECT_EQ(r.octs, 'Y');
    EXPECT_EQ(r.odsr, 'N');
    EXPECT_EQ(r.idsr, 'N');
    EXPECT_EQ(r.dtr, 'H');
    EXPECT_EQ(r.rts, 'H');
    EXPECT_TRUE(r.timeout_given);
    EXPECT_EQ(r.timeout, 30u);
    EXPECT_EQ(r.baud, 0ul);
    ASSERT_EQ(parse("COM1 96,N,8,1 RTS=OFF TO=OFF", r), MODE_OK);
    EXPECT_EQ(r.baud, 9600ul);
    EXPECT_EQ(r.rts, 'N');
    EXPECT_EQ(r.xon, '\0');
    EXPECT_TRUE(r.timeout_given);
    EXPECT_EQ(r.timeout, 0u);
    ASSERT_EQ(parse("COM2", r), MODE_OK);
    EXPECT_FALSE(r.timeout_given);
    EXPECT_EQ(parse("COM2 XON=HS", r), MODE_INVALID_PARAMETER);
    EXPECT_STREQ(r.bad, "XON=HS");
    EXPECT_EQ(parse("COM2 RTS=TG", r), MODE_INVALID_PARAMETER);
    EXPECT_EQ(parse("COM2 TO=0", r), MODE_INVALID_PARAMETER);
    EXPECT_EQ(parse("COM2 TO=3601", r), MODE_INVALID_PARAMETER);
    EXPECT_EQ(parse("LPT1 XON=ON", r), MODE_INVALID_PARAMETER);
}

TEST(ModeParse, SerialBreak)
{
    mode_request r;

    ASSERT_EQ(parse("COM2 BREAK", r), MODE_OK);
    EXPECT_EQ(r.action, MODE_SERIAL);
    EXPECT_EQ(r.break_ms, 250u);
    ASSERT_EQ(parse("COM2 BREAK=1000", r), MODE_OK);
    EXPECT_EQ(r.break_ms, 1000u);
    EXPECT_EQ(parse("COM2 BREAK=0", r), MODE_INVALID_PARAMETER);
    EXPECT_EQ(parse("COM2 BREAK=10001", r), MODE_INVALID_PARAMETER);
}

TEST(ModeParse, SerialKeywords)
{
    mode_request r;

    ASSERT_EQ(parse("COM2 BAUD=2400 PARITY=odd DATA=7 STOP=2 RETRY=E", r), MODE_OK);
    EXPECT_EQ(r.action, MODE_SERIAL);
    EXPECT_EQ(r.baud, 2400ul);
    EXPECT_EQ(r.parity, 'O');
    EXPECT_EQ(r.data_bits, 7u);
    EXPECT_EQ(r.stop_halves, 4u);
    EXPECT_EQ(r.retry, 'E');
    ASSERT_EQ(parse("COM2: PARITY=S", r), MODE_OK);
    EXPECT_EQ(r.parity, 'S');
    EXPECT_EQ(r.baud, 0ul);
    ASSERT_EQ(parse("COM2", r), MODE_OK);
    EXPECT_EQ(r.action, MODE_SERIAL);
    EXPECT_EQ(r.baud, 0ul);
    EXPECT_EQ(parse("COM2 BAUD=7", r), MODE_INVALID_BAUD);
    EXPECT_EQ(parse("COM2 COLS=80", r), MODE_INVALID_PARAMETER);
    EXPECT_STREQ(r.bad, "COLS=80");
    EXPECT_EQ(parse("COM5 96", r), MODE_INVALID_DEVICE);
    EXPECT_STREQ(r.bad, "COM5");
    ASSERT_EQ(parse("AUX 96", r), MODE_OK);
    EXPECT_EQ(r.port, 1u);
}

TEST(ModeParse, Parallel)
{
    mode_request r;

    ASSERT_EQ(parse("LPT1:132,8,P", r), MODE_OK);
    EXPECT_EQ(r.action, MODE_PARALLEL);
    EXPECT_EQ(r.printer_columns, 132u);
    EXPECT_EQ(r.printer_lines, 8u);
    EXPECT_EQ(r.retry, 'P');
    ASSERT_EQ(parse("LPT2 ,6", r), MODE_OK);
    EXPECT_EQ(r.port, 2u);
    EXPECT_EQ(r.printer_columns, 0u);
    EXPECT_EQ(r.printer_lines, 6u);
    ASSERT_EQ(parse("LPT3 COLS=80 LINES=6 RETRY=R", r), MODE_OK);
    EXPECT_EQ(r.printer_columns, 80u);
    EXPECT_EQ(r.retry, 'R');
    ASSERT_EQ(parse("LPT1", r), MODE_OK);
    EXPECT_EQ(r.action, MODE_PARALLEL);
    EXPECT_FALSE(r.status);
    ASSERT_EQ(parse("PRN /STATUS", r), MODE_OK);
    EXPECT_TRUE(r.status);
    EXPECT_EQ(parse("LPT1 100", r), MODE_INVALID_PARAMETER);
    EXPECT_EQ(parse("LPT4", r), MODE_INVALID_DEVICE);
    EXPECT_EQ(parse("LPT1 80,6,P,1", r), MODE_TOO_MANY);
}

TEST(ModeParse, Redirection)
{
    mode_request r;

    ASSERT_EQ(parse("LPT1:=COM2:", r), MODE_OK);
    EXPECT_EQ(r.action, MODE_REDIRECT);
    EXPECT_EQ(r.port, 1u);
    EXPECT_EQ(r.redirect, 2u);
    ASSERT_EQ(parse("lpt3 = com1", r), MODE_OK);
    EXPECT_EQ(r.port, 3u);
    EXPECT_EQ(r.redirect, 1u);
    EXPECT_EQ(parse("LPT1=COM5", r), MODE_INVALID_DEVICE);
    EXPECT_STREQ(r.bad, "COM5");
    EXPECT_EQ(parse("LPT1=COM1 X", r), MODE_INVALID_PARAMETER);
}