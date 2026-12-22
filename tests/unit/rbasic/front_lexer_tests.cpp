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
 * @file front_lexer_tests.cpp
 * @brief The front end's keywords, names, tokens and numbers.
 *
 * Numbers' types and listings are QBasic 1.1's, measured by loading files of constants and saving them.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <string>

extern "C"
{
#include "front/internal.h"
}

namespace
{
/** The tokens of a line, written `kind:text` with the number's listing for numbers. */
struct Lexed
{
    rbf_names *names = rbf_names_new();
    rbf_lexed  out{};

    explicit Lexed(const char *text) { EXPECT_TRUE(rbf_lex(names, text, strlen(text), &out)); }

    ~Lexed()
    {
        free(out.tokens);
        free(out.pool);
        rbf_names_free(names);
    }

    std::string number(uint32_t i) const
    {
        char buf[48];
        rbf_format_number(&out.tokens[i], buf);
        return buf;
    }
};

std::string real(double v, bool is_double)
{
    char buf[48];
    rbf_format_real(v, is_double, buf);
    return buf;
}
}  // namespace

TEST(FrontKeywords, InOrderAndFound)
{
    for(int kw = 2; kw < RBF_KW_COUNT; kw++)
        EXPECT_LT(strcmp(rbf_keyword_text((rbf_keyword)(kw - 1)), rbf_keyword_text((rbf_keyword)kw)), 0)
            << rbf_keyword_text((rbf_keyword)kw);
    for(int kw = 1; kw < RBF_KW_COUNT; kw++)
    {
        const char *text = rbf_keyword_text((rbf_keyword)kw);
        EXPECT_EQ(rbf_keyword_find(text, strlen(text)), kw) << text;
    }
    EXPECT_EQ(rbf_keyword_find("print", 5), RBF_KW_PRINT);
    EXPECT_EQ(rbf_keyword_find("Chr$", 4), RBF_KW_CHR_S);
    EXPECT_EQ(rbf_keyword_find("printer", 7), RBF_KW_NONE);
    EXPECT_EQ(rbf_keyword_find("endif", 5), RBF_KW_NONE);
    EXPECT_EQ(rbf_keyword_find("event", 5), RBF_KW_NONE);
    EXPECT_EQ(rbf_keyword_find("interrupt", 9), RBF_KW_NONE);
}

TEST(FrontKeywords, ReservedWithoutUse)
{
    // QBasic 1.1 refuses these as names though it has no statement for them.
    for(const char *word : {"ALIAS", "ANY", "BYVAL", "CALLS", "CDECL", "LIST", "LOCAL", "SIGNAL", "SEG", "UEVENT"})
        EXPECT_NE(rbf_keyword_find(word, strlen(word)), RBF_KW_NONE) << word;
}

TEST(FrontNames, OneEntryWhateverTheCase)
{
    rbf_names *names = rbf_names_new();
    uint32_t   a     = rbf_names_intern(names, "Abc", 3);
    EXPECT_EQ(rbf_names_intern(names, "ABC", 3), a);
    EXPECT_EQ(rbf_names_find(names, "abc", 3), a);
    EXPECT_STREQ(rbf_names_text(names, a), "Abc");
    rbf_names_respell(names, a, "aBC", 3);
    EXPECT_STREQ(rbf_names_text(names, a), "aBC");
    EXPECT_EQ(rbf_names_find(names, "x", 1), RBF_NO_NAME);
    for(int i = 0; i < 1000; i++)
    {
        std::string n = "n" + std::to_string(i);
        rbf_names_intern(names, n.data(), n.size());
    }
    EXPECT_EQ(rbf_names_count(names), 1001u);
    EXPECT_EQ(rbf_names_find(names, "N999", 4), 1000u);
    rbf_names_free(names);
}

TEST(FrontLexer, Tokens)
{
    Lexed            l("x$=CHR$(65)+fn b#:rem $dynamic");
    const rbf_token *t = l.out.tokens;
    ASSERT_EQ(l.out.ntokens, 12u);
    EXPECT_EQ(t[0].kind, RBF_TK_NAME);
    EXPECT_EQ(t[0].type, RB_STRING);
    EXPECT_EQ(t[1].v, RBF_P_EQ);
    EXPECT_EQ(t[2].kind, RBF_TK_KEYWORD);
    EXPECT_EQ(t[2].v, RBF_KW_CHR_S);
    EXPECT_EQ(t[7].kind, RBF_TK_FNNAME);
    EXPECT_STREQ(rbf_names_text(l.names, t[7].name), "fnb");
    EXPECT_EQ(t[7].type, RB_DOUBLE);
    EXPECT_EQ(t[9].v, RBF_KW_REM);
    EXPECT_EQ(t[10].kind, RBF_TK_REM);
    EXPECT_EQ(std::string(l.out.pool + t[10].text), " $DYNAMIC");
    EXPECT_EQ(t[11].kind, RBF_TK_END);
    EXPECT_EQ(t[11].col, 30);
}

TEST(FrontLexer, DataRunsToTheColon)
{
    Lexed l("DATA a, \"b:c\" ,d:x");
    EXPECT_EQ(l.out.tokens[1].kind, RBF_TK_DATA);
    EXPECT_EQ(std::string(l.out.pool + l.out.tokens[1].text), " a, \"b:c\" ,d");
    EXPECT_EQ(l.out.tokens[2].v, RBF_P_COLON);
}

TEST(FrontLexer, EndifIsEndIf)
{
    Lexed l("endif");
    EXPECT_EQ(l.out.tokens[0].v, RBF_KW_END);
    EXPECT_EQ(l.out.tokens[1].v, RBF_KW_IF);
}

TEST(FrontLexer, Operators)
{
    Lexed l("a=>b=<c><d<>e<=f>=g");
    EXPECT_EQ(l.out.tokens[1].v, RBF_P_GE);
    EXPECT_EQ(l.out.tokens[3].v, RBF_P_LE);
    EXPECT_EQ(l.out.tokens[5].v, RBF_P_NE);
    EXPECT_EQ(l.out.tokens[7].v, RBF_P_NE);
    EXPECT_EQ(l.out.tokens[9].v, RBF_P_LE);
    EXPECT_EQ(l.out.tokens[11].v, RBF_P_GE);
}

TEST(FrontNumbers, TypesAsQBasic)
{
    struct
    {
        const char *typed;
        rb_type     type;
        const char *listed;
    } cases[] = {
        {                  "1", RB_INTEGER,                     "1"},
        {              "32767", RB_INTEGER,                 "32767"},
        {              "32768",    RB_LONG,                 "32768"},
        {                 "1%", RB_INTEGER,                     "1"},
        {                 "1&",    RB_LONG,                    "1&"},
        {         "2147483647",    RB_LONG,            "2147483647"},
        {         "2147483648",  RB_DOUBLE,           "2147483648#"},
        {                "1.0",  RB_SINGLE,                    "1!"},
        {                 "5.",  RB_SINGLE,                    "5!"},
        {               "1.5!",  RB_SINGLE,                   "1.5"},
        {           "1.234567",  RB_SINGLE,              "1.234567"},
        {          "1.2345678",  RB_DOUBLE,            "1.2345678#"},
        {         "10000000.0",  RB_DOUBLE,             "10000000#"},
        {                "1e3",  RB_SINGLE,                 "1000!"},
        {                "1d3",  RB_DOUBLE,                 "1000#"},
        {             "1.5e-3",  RB_SINGLE,                 ".0015"},
        {                "1e7",  RB_SINGLE,                 "1E+07"},
        {               "1e-8",  RB_SINGLE,                 "1E-08"},
        {              "1e-45",  RB_SINGLE,                    "0!"},
        {              "1e-38",  RB_SINGLE,          "9.999999E-39"},
        {            "1.5e-40",  RB_SINGLE,          "1.500006E-40"},
        {              "1d-16",  RB_DOUBLE,    ".0000000000000001#"},
        {              "1d-17",  RB_DOUBLE,                 "1D-17"},
        {               "1d16",  RB_DOUBLE,                 "1D+16"},
        {"1234567890123456789",  RB_DOUBLE, "1.234567890123457D+18"},
        {              "00012", RB_INTEGER,                    "12"},
        {               "&h1f", RB_INTEGER,                  "&H1F"},
        {             "&h8000", RB_INTEGER,                "&H8000"},
        {            "&hffff&",    RB_LONG,               "&HFFFF&"},
        {            "&h10000",    RB_LONG,               "&H10000"},
        {                "&17", RB_INTEGER,                  "&O17"},
        {              "&o17%", RB_INTEGER,                  "&O17"},
    };

    for(const auto &c : cases)
    {
        Lexed l(c.typed);
        EXPECT_EQ(l.out.error, RBF_MSG_NONE) << c.typed;
        EXPECT_EQ(l.out.tokens[0].type, c.type) << c.typed;
        EXPECT_EQ(l.number(0), c.listed) << c.typed;
    }
}

TEST(FrontNumbers, Errors)
{
    struct
    {
        const char *typed;
        rbf_msg     msg;
    } cases[] = {
        {       "1e99",       RBF_MSG_OVERFLOW},
        {      "1d999",       RBF_MSG_OVERFLOW},
        {         "&h",       RBF_MSG_OVERFLOW},
        {"&h100000000",       RBF_MSG_OVERFLOW},
        {     "40000%", RBF_MSG_ILLEGAL_NUMBER},
        {       "1.5%", RBF_MSG_ILLEGAL_NUMBER},
        {       "1.5&", RBF_MSG_ILLEGAL_NUMBER},
    };

    for(const auto &c : cases)
    {
        Lexed l(c.typed);
        EXPECT_EQ(l.out.error, c.msg) << c.typed;
        EXPECT_EQ(l.out.error_col, 0) << c.typed;
    }
}

TEST(FrontNumbers, ExponentNeedsDigits)
{
    Lexed l("1e");
    EXPECT_EQ(l.out.tokens[0].kind, RBF_TK_NUMBER);
    EXPECT_EQ(l.out.tokens[1].kind, RBF_TK_NAME);
    Lexed m("1e2#");
    EXPECT_EQ(m.out.tokens[0].type, RB_SINGLE);
    EXPECT_EQ(m.out.tokens[1].v, RBF_P_HASH);
}

TEST(FrontNumbers, RealFormat)
{
    EXPECT_EQ(real(0, false), "0");
    EXPECT_EQ(real(0.1f, false), ".1");
    EXPECT_EQ(real(-2.5, true), "-2.5");
    EXPECT_EQ(real(1.0 / 3, true), ".3333333333333333");
    EXPECT_EQ(real((float)(1.0 / 3), false), ".3333333");
    EXPECT_EQ(real(1e300, true), "1D+300");
    EXPECT_EQ(real(9999999, false), "9999999");
    EXPECT_EQ(real(1e-7, false), ".0000001");
    EXPECT_EQ(real(1.5e-7, false), "1.5E-07");
}

TEST(FrontNames, TooLong)
{
    Lexed ok("abcdefghijabcdefghijabcdefghijabcdefghij");
    EXPECT_EQ(ok.out.error, RBF_MSG_NONE);
    Lexed bad("abcdefghijabcdefghijabcdefghijabcdefghijk");
    EXPECT_EQ(bad.out.error, RBF_MSG_IDENT_TOO_LONG);
}