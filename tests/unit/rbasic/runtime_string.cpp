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
 * @file runtime_string.cpp
 * @brief Tests of RBASIC's strings: the string space and its collector, and the string functions against what QBasic
 *        1.1 returned for each case.
 */

#include <gtest/gtest.h>

#include <vector>

#include "runtime_helpers.h"

extern "C"
{
#include "runtime/string.h"
}

namespace
{
class RbasicString : public ::testing::Test
{
protected:
    void SetUp() override { rbrt_heap_init(&heap, memory, sizeof(memory), 0x1000); }

    /** A string holding text, as a variable or a temporary would. */
    rbrt_str make(const std::string &text)
    {
        rbrt_str s = {nullptr, 0};
        EXPECT_EQ(rbrt_str_set(&heap, &s, text.data(), text.size()), RB_OK);
        return s;
    }

    static std::string text(const rbrt_str &s) { return s.len ? std::string((const char *)s.data, s.len) : ""; }

    /** A function's result as text, or "E" and its error. */
    template <typename F>
    std::string result(F f)
    {
        rbrt_str    out = {nullptr, 0};
        int         err = f(&out);
        std::string t   = err ? "E" + std::to_string(err) : text(out);
        rbrt_str_free(&heap, &out);
        return t;
    }

    std::string hex(const rbrt_str &s) { return hex_bytes(s.data, s.len); }

    template <typename F>
    std::string bytes(F f)
    {
        rbrt_str    out = {nullptr, 0};
        int         err = f(&out);
        std::string t   = err ? "E" + std::to_string(err) : hex(out);
        rbrt_str_free(&heap, &out);
        return t;
    }

    alignas(void *) uint8_t memory[65536];
    rbrt_heap heap;
};

rbrt_str view(const char *text) { return rbrt_str_view(text, strlen(text)); }
}  // namespace

TEST_F(RbasicString, LeftRightMid)
{
    rbrt_str abc = view("abc"), abcdef = view("abcdef"), empty = view("");
    auto     left  = [&](int n) { return result([&](rbrt_str *o) { return rbrt_left(&heap, o, &abc, n); }); };
    auto     right = [&](int n) { return result([&](rbrt_str *o) { return rbrt_right(&heap, o, &abc, n); }); };
    auto     mid   = [&](const rbrt_str &s, int start, int len)
    { return result([&](rbrt_str *o) { return rbrt_mid(&heap, o, &s, start, len); }); };
    EXPECT_EQ(left(2), "ab");
    EXPECT_EQ(left(0), "");
    EXPECT_EQ(left(5), "abc");
    EXPECT_EQ(left(-1), "E5");
    EXPECT_EQ(left(32767), "abc");
    EXPECT_EQ(right(2), "bc");
    EXPECT_EQ(right(5), "abc");
    EXPECT_EQ(right(-1), "E5");
    EXPECT_EQ(right(0), "");
    EXPECT_EQ(mid(abcdef, 2, RBRT_NO_LENGTH), "bcdef");
    EXPECT_EQ(mid(abcdef, 2, 3), "bcd");
    EXPECT_EQ(mid(abcdef, 0, RBRT_NO_LENGTH), "E5");
    EXPECT_EQ(mid(abcdef, 7, RBRT_NO_LENGTH), "");
    EXPECT_EQ(mid(abcdef, 6, RBRT_NO_LENGTH), "f");
    EXPECT_EQ(mid(abcdef, 2, 0), "");
    EXPECT_EQ(mid(abcdef, 2, -1), "E5");
    EXPECT_EQ(mid(abcdef, 5, 10), "ef");
    EXPECT_EQ(mid(abcdef, 32767, RBRT_NO_LENGTH), "");
    EXPECT_EQ(mid(abcdef, -1, RBRT_NO_LENGTH), "E5");
    EXPECT_EQ(mid(empty, 1, RBRT_NO_LENGTH), "");
    EXPECT_EQ(mid(empty, 2, RBRT_NO_LENGTH), "");
    EXPECT_EQ(mid(abcdef, 2, 32767), "bcdef");
    EXPECT_EQ(mid(abc, 1, 0), "");
    // LEFT$("abc", 1.5) and MID$("abcdef", 1.5, 2.5): the arguments are rounded to INTEGERs, ties to even.
    rb_integer n;
    ASSERT_EQ(rbrt_to_integer(1.5, &n), RB_OK);
    EXPECT_EQ(left(n), "ab");
    ASSERT_EQ(rbrt_to_integer(2.5, &n), RB_OK);
    EXPECT_EQ(left(n), "ab");
    EXPECT_EQ(mid(abcdef, 2, 2), "bc");
    EXPECT_EQ(rbrt_to_integer(32768, &n), RB_ERR_OVERFLOW);  // LEFT$("abc", 32768), MID$("abcdef", 32768)
}

TEST_F(RbasicString, CaseTrimAndRepeat)
{
    rbrt_str mixed = rbrt_str_view("AbC\x8EZ@[", 7), lower = rbrt_str_view("aBc\x84z`{", 7);
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_lcase(&heap, o, &mixed); }), "abc\x8Ez@[");
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_ucase(&heap, o, &lower); }), "ABC\x84Z`{");
    rbrt_str spaced = view("  a  "), tabbed = view("\t a"), tabbed2 = view("a \t"), blanks = view("    ");
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_ltrim(&heap, o, &spaced); }), "a  ");
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_rtrim(&heap, o, &spaced); }), "  a");
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_ltrim(&heap, o, &tabbed); }), "\t a");
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_rtrim(&heap, o, &tabbed2); }), "a \t");
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_ltrim(&heap, o, &blanks); }), "");
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_space(&heap, o, 3); }), "   ");
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_space(&heap, o, 0); }), "");
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_space(&heap, o, -1); }), "E5");
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_string_code(&heap, o, 3, 65); }), "AAA");
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_string_code(&heap, o, 0, 65); }), "");
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_string_code(&heap, o, -1, 65); }), "E5");
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_string_code(&heap, o, 3, 256); }), std::string(3, '\0'));
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_string_code(&heap, o, 3, -1); }), "\xFF\xFF\xFF");
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_string_code(&heap, o, 1, -32768); }), std::string(1, '\0'));
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_string_code(&heap, o, 3, 66); }), "BBB");  // STRING$(3, 65.5)
    rbrt_str xyz = view("xyz"), empty = view("");
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_string_char(&heap, o, 3, &xyz); }), "xxx");
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_string_char(&heap, o, 3, &empty); }), "E5");
}

TEST_F(RbasicString, ChrAscStrVal)
{
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_chr(&heap, o, 65); }), "A");
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_chr(&heap, o, 256); }), "E5");
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_chr(&heap, o, -1); }), "E5");
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_chr(&heap, o, 66); }), "B");  // CHR$(65.5), CHR$(66.4)
    rb_integer code;
    rbrt_str   a = view("A"), abc = view("abc"), empty = view(""), ff = rbrt_str_view("\xFF", 1);
    EXPECT_EQ(rbrt_asc(&a, &code), RB_OK);
    EXPECT_EQ(code, 65);
    EXPECT_EQ(rbrt_asc(&abc, &code), RB_OK);
    EXPECT_EQ(code, 97);
    EXPECT_EQ(rbrt_asc(&ff, &code), RB_OK);
    EXPECT_EQ(code, 255);
    EXPECT_EQ(rbrt_asc(&empty, &code), RB_ERR_ILLEGAL_FUNCTION_CALL);
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_str_number(&heap, o, I(5)); }), " 5");
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_str_number(&heap, o, I(-5)); }), "-5");
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_str_number(&heap, o, I(0)); }), " 0");
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_str_number(&heap, o, S(1.5f)); }), " 1.5");
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_str_number(&heap, o, S(-.25f)); }), "-.25");
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_str_number(&heap, o, S1(1e39)); }), "E6");
    rbrt_str  twelve = view(" 12abc");
    rb_double v;
    EXPECT_EQ(rbrt_val_string(&twelve, &v), RB_OK);
    EXPECT_EQ(v, 12);
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_hex_string(&heap, o, I(-1)); }), "FFFF");
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_oct_string(&heap, o, L(-1)); }), "37777777777");
    EXPECT_EQ(result([&](rbrt_str *o) { return rbrt_hex_string(&heap, o, S(4e9f)); }), "E6");
}

TEST_F(RbasicString, Instr)
{
    struct
    {
        const char *s, *find;
        int         start, expected;
    } cases[] = {
        {"abcabc",    "c",     1, 3},
        {"abcabc",    "c",     4, 6},
        {   "abc",     "",     1, 1},
        {   "abc",     "",     3, 3},
        {   "abc",     "",     4, 0},
        {   "abc",     "",     5, 0},
        {      "",     "",     1, 0},
        {      "",     "",     2, 0},
        {   "abc",    "a", 32767, 0},
        {   "abc", "abcd",     1, 0},
        {      "",    "a",     1, 0},
        {"abcabc",    "a",     2, 4},
        {"abcabc",    "c",     2, 3},
        {   "aaa",   "aa",     1, 1},
        {   "aaa",   "aa",     2, 2},
        {   "abc",    "C",     1, 0},
    };

    for(const auto &c : cases)
    {
        rbrt_str   s = view(c.s), find = view(c.find);
        rb_integer found;
        EXPECT_EQ(rbrt_instr(&s, &find, c.start, &found), RB_OK);
        EXPECT_EQ(found, c.expected) << c.s << " " << c.find << " " << c.start;
    }
    rbrt_str   s = view("abc"), find = view("a");
    rb_integer found;
    EXPECT_EQ(rbrt_instr(&s, &find, 0, &found), RB_ERR_ILLEGAL_FUNCTION_CALL);
    EXPECT_EQ(rbrt_instr(&s, &find, -1, &found), RB_ERR_ILLEGAL_FUNCTION_CALL);
}

TEST_F(RbasicString, MkAndCv)
{
    EXPECT_EQ(bytes([&](rbrt_str *o) { return rbrt_mki(&heap, o, 1); }), "0100");
    EXPECT_EQ(bytes([&](rbrt_str *o) { return rbrt_mki(&heap, o, -1); }), "FFFF");
    EXPECT_EQ(bytes([&](rbrt_str *o) { return rbrt_mki(&heap, o, -32768); }), "0080");
    EXPECT_EQ(bytes([&](rbrt_str *o) { return rbrt_mki(&heap, o, 2); }), "0200");  // MKI$(2.5)
    EXPECT_EQ(bytes([&](rbrt_str *o) { return rbrt_mkl(&heap, o, 1); }), "01000000");
    EXPECT_EQ(bytes([&](rbrt_str *o) { return rbrt_mkl(&heap, o, -2); }), "FEFFFFFF");
    EXPECT_EQ(bytes([&](rbrt_str *o) { return rbrt_mks(&heap, o, 1); }), "0000803F");
    EXPECT_EQ(bytes([&](rbrt_str *o) { return rbrt_mks(&heap, o, -1.5f); }), "0000C0BF");
    EXPECT_EQ(bytes([&](rbrt_str *o) { return rbrt_mks(&heap, o, 1.0f / 3); }), "ABAAAA3E");
    EXPECT_EQ(bytes([&](rbrt_str *o) { return rbrt_mks(&heap, o, 0); }), "00000000");
    EXPECT_EQ(bytes([&](rbrt_str *o) { return rbrt_mkd(&heap, o, 1); }), "000000000000F03F");
    EXPECT_EQ(bytes([&](rbrt_str *o) { return rbrt_mkd(&heap, o, 1.0 / 3); }), "555555555555D53F");
    EXPECT_EQ(bytes([&](rbrt_str *o) { return rbrt_mkd(&heap, o, .1f); }), "000000A09999B93F");
    rb_integer i;
    rb_long    l;
    rb_single  s;
    rb_double  d;
    rbrt_str   ab = view("ab"), a = view("a"), abc = view("abc"), ffff = rbrt_str_view("\xFF\xFF", 2);
    rbrt_str   abcd = view("abcd"), abcdefg = view("abcdefg");
    EXPECT_EQ(rbrt_cvi(&ab, &i), RB_OK);
    EXPECT_EQ(i, 25185);
    EXPECT_EQ(rbrt_cvi(&abc, &i), RB_OK);
    EXPECT_EQ(i, 25185);
    EXPECT_EQ(rbrt_cvi(&a, &i), RB_ERR_ILLEGAL_FUNCTION_CALL);
    EXPECT_EQ(rbrt_cvi(&ffff, &i), RB_OK);
    EXPECT_EQ(i, -1);
    EXPECT_EQ(rbrt_cvl(&abcd, &l), RB_OK);
    EXPECT_EQ(l, 1684234849);
    EXPECT_EQ(rbrt_cvl(&abc, &l), RB_ERR_ILLEGAL_FUNCTION_CALL);
    EXPECT_EQ(rbrt_cvs(&abc, &s), RB_ERR_ILLEGAL_FUNCTION_CALL);
    EXPECT_EQ(rbrt_cvd(&abcdefg, &d), RB_ERR_ILLEGAL_FUNCTION_CALL);
    rbrt_str mks = make(std::string("\x00\x00\xC0\x3F", 4));
    EXPECT_EQ(rbrt_cvs(&mks, &s), RB_OK);
    EXPECT_EQ(s, 1.5f);
    rbrt_str_free(&heap, &mks);
}

TEST_F(RbasicString, MicrosoftBinaryFormat)
{
    auto mksmbf = [&](float v) { return bytes([&](rbrt_str *o) { return rbrt_mksmbf(&heap, o, v); }); };
    auto mkdmbf = [&](double v) { return bytes([&](rbrt_str *o) { return rbrt_mkdmbf(&heap, o, v); }); };
    EXPECT_EQ(mksmbf(1), "00000081");
    EXPECT_EQ(mksmbf(-1), "00008081");
    EXPECT_EQ(mksmbf(.5f), "00000080");
    EXPECT_EQ(mksmbf(0), "00000000");
    EXPECT_EQ(mksmbf(1.0f / 3), "ABAA2A7F");
    EXPECT_EQ(mksmbf(3e38f), "E6");
    EXPECT_EQ(mksmbf(1.7e38f), "9EC97FFF");
    EXPECT_EQ(mksmbf(1.70141173e38f), "FFFF7FFF");
    EXPECT_EQ(mksmbf(1.7014117e38f), "FFFF7FFF");
    EXPECT_EQ(mksmbf(1.7014118e38f), "E6");
    EXPECT_EQ(mksmbf(1e-38f), "00000000");
    EXPECT_EQ(mksmbf((float)3e-39), "00000000");
    EXPECT_EQ(mksmbf((float)1.5e-39), "00000000");
    EXPECT_EQ(mksmbf((float)2.9387359e-39), "00000000");
    EXPECT_EQ(mksmbf(1.17549435e-38f), "00000003");
    EXPECT_EQ(mksmbf(-0.f), "00000000");
    EXPECT_EQ(mksmbf(1.0000001f), "01000081");
    EXPECT_EQ(mkdmbf(1), "0000000000000081");
    EXPECT_EQ(mkdmbf(-1), "0000000000008081");
    EXPECT_EQ(mkdmbf(1.0 / 3), "A8AAAAAAAAAA2A7F");
    EXPECT_EQ(mkdmbf(.1), "D0CCCCCCCCCC4C7D");
    EXPECT_EQ(mkdmbf(0), "0000000000000000");
    EXPECT_EQ(mkdmbf(1e38), "880DB550997616FF");
    EXPECT_EQ(mkdmbf(1.7e38), "68FD663C9EC97FFF");
    EXPECT_EQ(mkdmbf(1e39), "E6");
    EXPECT_EQ(mkdmbf(1e-38), "20C753EDDCC75902");
    EXPECT_EQ(mkdmbf(1e-39), "0000000000000000");
    EXPECT_EQ(mkdmbf(2.9387358770557188e-39), "0000000000000001");
    EXPECT_EQ(mkdmbf(1.7014118346046923e38), "E6");
    EXPECT_EQ(mkdmbf(1.7014118346046922e38), "F8FFFFFFFFFF7FFF");
    EXPECT_EQ(mkdmbf(1.0000000000000002), "0800000000000081");
    EXPECT_EQ(mkdmbf(1 + 0x1p-53), "0000000000000081");
    EXPECT_EQ(mkdmbf(1.0000000000000004), "1000000000000081");

    auto cvsmbf = [&](const char *b)
    {
        rbrt_str  s = rbrt_str_view(b, 4);
        rb_single v;
        int       err = rbrt_cvsmbf(&s, &v);
        return str(err, S(v));
    };
    auto cvdmbf = [&](const char *b)
    {
        rbrt_str  s = rbrt_str_view(b, 8);
        rb_double v;
        int       err = rbrt_cvdmbf(&s, &v);
        return str(err, D(v));
    };
    EXPECT_EQ(cvsmbf("\x00\x00\x40\x81"), " 1.5");
    EXPECT_EQ(cvsmbf("\x00\x00\x00\x81"), " 1");
    EXPECT_EQ(cvsmbf("\x00\x00\x00\x00"), " 0");
    EXPECT_EQ(cvsmbf("\xFF\xFF\xFF\x00"), " 0");
    EXPECT_EQ(cvsmbf("\xFF\xFF\x7F\xFF"), " 1.701412E+38");
    EXPECT_EQ(cvsmbf("\xFF\xFF\xFF\xFF"), "-1.701412E+38");
    EXPECT_EQ(cvsmbf("\x00\x00\x00\x01"), " 0");
    EXPECT_EQ(cvsmbf("\x00\x00\x00\x02"), " 0");
    EXPECT_EQ(cvsmbf("\x00\x00\x00\x03"), " 1.175494E-38");
    EXPECT_EQ(cvdmbf("\xA8\xAA\xAA\xAA\xAA\xAA\x2A\x7F"), " .3333333333333333");
    EXPECT_EQ(cvdmbf("\x00\x00\x00\x00\x00\x00\x00\x81"), " 1");
    EXPECT_EQ(cvdmbf("\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF"), "-1.701411834604692D+38");
    EXPECT_EQ(cvdmbf("\x00\x00\x00\x00\x00\x00\x00\x01"), " 2.938735877055719D-39");
    rbrt_str  abc = view("abc");
    rb_single v;
    EXPECT_EQ(rbrt_cvsmbf(&abc, &v), RB_ERR_ILLEGAL_FUNCTION_CALL);
}

// QBasic 1.1 started with /MBF, measured: MKS$, MKD$, CVS and CVD give and take what MKSMBF$ and its kin do,
// Overflow for what Microsoft Binary Format cannot hold, 0 for what is too small for it; MKI$ and CVI do not change.
TEST_F(RbasicString, MbfSwitch)
{
    auto mks = [&](float v) { return bytes([&](rbrt_str *o) { return rbrt_mks(&heap, o, v); }); };
    auto mkd = [&](double v) { return bytes([&](rbrt_str *o) { return rbrt_mkd(&heap, o, v); }); };
    auto cvs = [&](const char *b)
    {
        rbrt_str  s   = rbrt_str_view(b, 4);
        rb_single v   = 0;
        int       err = rbrt_cvs(&s, &v);
        return str(err, S(v));
    };
    auto cvd = [&](const char *b)
    {
        rbrt_str  s   = rbrt_str_view(b, 8);
        rb_double v   = 0;
        int       err = rbrt_cvd(&s, &v);
        return str(err, D(v));
    };

    EXPECT_FALSE(rbrt_mbf());
    EXPECT_EQ(mks(1), "0000803F");
    rbrt_set_mbf(true);
    EXPECT_TRUE(rbrt_mbf());
    EXPECT_EQ(mks(0), "00000000");
    EXPECT_EQ(mks(1), "00000081");
    EXPECT_EQ(mks(-1), "00008081");
    EXPECT_EQ(mks(.5f), "00000080");
    EXPECT_EQ(mks(.1f), "CDCC4C7D");
    EXPECT_EQ(mks(-.1f), "CDCCCC7D");
    EXPECT_EQ(mks(3), "00004082");
    EXPECT_EQ(mks(1e10f), "F90215A2");
    EXPECT_EQ(mks(123.456f), "79E97687");
    EXPECT_EQ(mks(1.701411e38f), "F8FF7FFF");
    EXPECT_EQ(mks(1.701412e38f), "E6");
    EXPECT_EQ(mks(3.402823e38f), "E6");
    EXPECT_EQ(mks(-3.402823e38f), "E6");
    EXPECT_EQ(mks(1e38f), "997616FF");
    EXPECT_EQ(mks(2.938736e-38f), "00002004");
    EXPECT_EQ(mks(2.938736e-39f), "00000000");
    EXPECT_EQ(mks(1.175494e-38f), "00000000");
    EXPECT_EQ(mks(1e-40f), "00000000");
    EXPECT_EQ(mks(-1e-40f), "00000000");
    EXPECT_EQ(mks(.3333333f), "AAAA2A7F");
    EXPECT_EQ(mks(16777215), "FFFF7F98");
    EXPECT_EQ(mkd(0), "0000000000000000");
    EXPECT_EQ(mkd(1), "0000000000000081");
    EXPECT_EQ(mkd(-1), "0000000000008081");
    EXPECT_EQ(mkd(.1), "D0CCCCCCCCCC4C7D");
    EXPECT_EQ(mkd(-.1), "D0CCCCCCCCCCCC7D");
    EXPECT_EQ(mkd(1e10), "00000000F90215A2");
    EXPECT_EQ(mkd(123.456), "B8F3FDD478E97687");
    EXPECT_EQ(mkd(1.0 / 3), "A8AAAAAAAAAA2A7F");
    EXPECT_EQ(mkd(1.701411834604692e38), "F0FFFFFFFFFF7FFF");
    EXPECT_EQ(mkd(1.7014118346046923e38), "E6");
    EXPECT_EQ(mkd(1.7e38), "68FD663C9EC97FFF");
    EXPECT_EQ(mkd(1e39), "E6");
    EXPECT_EQ(mkd(1e100), "E6");
    EXPECT_EQ(mkd(-1e100), "E6");
    EXPECT_EQ(mkd(1.797693134862315e308), "E6");
    EXPECT_EQ(mkd(2.938735877055719e-39), "0000000000000001");
    EXPECT_EQ(mkd(1e-39), "0000000000000000");
    EXPECT_EQ(mkd(1e-100), "0000000000000000");
    EXPECT_EQ(mkd(4.940656458412465e-324), "0000000000000000");
    EXPECT_EQ(mkd(0.1234567890123456789), "F8B237BAE9D67C7D");
    EXPECT_EQ(cvs("\x00\x00\x00\x81"), " 1");
    EXPECT_EQ(cvs("\x00\x00\x00\x00"), " 0");
    EXPECT_EQ(cvs("\xFF\xFF\xFF\x00"), " 0");
    EXPECT_EQ(cvs("\x00\x00\x00\x01"), " 0");
    EXPECT_EQ(cvs("\x00\x00\x00\x02"), " 0");
    EXPECT_EQ(cvs("\x00\x00\x00\x03"), " 1.175494E-38");
    EXPECT_EQ(cvs("\x00\x00\x00\x80"), " .5");
    EXPECT_EQ(cvs("\x00\x00\x80\x7F"), "-.25");
    EXPECT_EQ(cvs("\xFF\xFF\xFF\xFF"), "-1.701412E+38");
    EXPECT_EQ(cvs("\xFF\xFF\x7F\xFF"), " 1.701412E+38");
    EXPECT_EQ(cvs("\x00\x00\x80\x01"), " 0");
    EXPECT_EQ(cvs("\x00\x00\x00\xFF"), " 8.507059E+37");
    EXPECT_EQ(cvd("\x00\x00\x00\x00\x00\x00\x00\x81"), " 1");
    EXPECT_EQ(cvd("\x00\x00\x00\x00\x00\x00\x00\x01"), " 2.938735877055719D-39");
    EXPECT_EQ(cvd("\xFF\xFF\xFF\xFF\xFF\xFF\x7F\xFF"), " 1.701411834604692D+38");
    EXPECT_EQ(cvd("\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF"), "-1.701411834604692D+38");
    EXPECT_EQ(cvd("\x00\x00\x00\x00\x00\x00\x80\x01"), "-2.938735877055719D-39");
    EXPECT_EQ(cvd("\x00\x00\x00\x00\x00\x00\x00\x02"), " 5.877471754111438D-39");
    EXPECT_EQ(cvd("\x00\x00\x00\x00\x00\x00\x00\xFF"), " 8.507059173023462D+37");
    EXPECT_EQ(cvd("\x11\x11\x11\x11\x11\x11\x11\x81"), " 1.133333333333333");
    // MKI$ and MKL$ are not Microsoft Binary Format's
    EXPECT_EQ(bytes([&](rbrt_str *o) { return rbrt_mki(&heap, o, 1); }), "0100");
    rbrt_set_mbf(false);
    EXPECT_EQ(mkd(1), "000000000000F03F");
}

TEST_F(RbasicString, MidStatementLsetRset)
{
    auto mid_set = [&](const char *target, int start, int length, const char *with)
    {
        rbrt_str    t = make(target), w = view(with);
        int         err = rbrt_mid_assign(&t, start, length, &w);
        std::string r   = (err ? "E" + std::to_string(err) + ":" : "") + text(t);
        rbrt_str_free(&heap, &t);
        return r;
    };
    EXPECT_EQ(mid_set("abcdef", 2, RBRT_NO_LENGTH, "XY"), "aXYdef");
    EXPECT_EQ(mid_set("abcdef", 5, 10, "1234"), "abcd12");
    EXPECT_EQ(mid_set("abcdef", 2, 1, "XYZ"), "aXcdef");
    EXPECT_EQ(mid_set("abcdef", 6, RBRT_NO_LENGTH, "XYZ"), "abcdeX");
    EXPECT_EQ(mid_set("abcdef", 7, RBRT_NO_LENGTH, "Q"), "E5:abcdef");
    EXPECT_EQ(mid_set("abcdef", 0, RBRT_NO_LENGTH, "Q"), "E5:abcdef");
    EXPECT_EQ(mid_set("abcdef", 2, 0, "Q"), "abcdef");
    EXPECT_EQ(mid_set("abcdef", 2, -1, "Q"), "E5:abcdef");
    EXPECT_EQ(mid_set("abcdef", 2, RBRT_NO_LENGTH, ""), "abcdef");
    EXPECT_EQ(mid_set("", 1, RBRT_NO_LENGTH, "Q"), "E5:");

    auto set = [&](bool right, const char *target, const char *with)
    {
        rbrt_str t = make(target), w = view(with);
        if(right)
            rbrt_rset(&t, &w);
        else
            rbrt_lset(&t, &w);
        std::string r = text(t) + "|";
        rbrt_str_free(&heap, &t);
        return r;
    };
    EXPECT_EQ(set(false, "     ", "ab"), "ab   |");
    EXPECT_EQ(set(true, "     ", "ab"), "   ab|");
    EXPECT_EQ(set(false, "     ", "abcdefg"), "abcde|");
    EXPECT_EQ(set(true, "     ", "abcdefg"), "abcde|");
    EXPECT_EQ(set(false, "", "abc"), "|");

    // DIM FS AS STRING * 5
    uint8_t  fs[5];
    rbrt_str ab = view("ab"), abcdefg = view("abcdefg"), x = view("x"), xyz = view("xyz"), empty = view("");
    rbrt_fixed_assign(fs, 5, &empty);
    EXPECT_EQ(std::string((char *)fs, 5), "     ");
    rbrt_fixed_assign(fs, 5, &ab);
    EXPECT_EQ(std::string((char *)fs, 5), "ab   ");
    rbrt_fixed_assign(fs, 5, &abcdefg);
    EXPECT_EQ(std::string((char *)fs, 5), "abcde");
    rbrt_str fixed = rbrt_str_view(fs, 5);
    rbrt_str abc   = view("abc");
    rbrt_fixed_assign(fs, 5, &abc);
    rbrt_rset(&fixed, &x);
    EXPECT_EQ(std::string((char *)fs, 5), "    x");
    rbrt_fixed_assign(fs, 5, &abc);
    EXPECT_EQ(rbrt_mid_assign(&fixed, 5, RBRT_NO_LENGTH, &xyz), RB_OK);
    EXPECT_EQ(std::string((char *)fs, 5), "abc x");
}

TEST_F(RbasicString, Compare)
{
    rbrt_str a = view("a"), b = view("b"), ab = view("ab"), A = view("A"), empty = view(""), empty2 = view("");
    EXPECT_LT(rbrt_str_compare(&a, &b), 0);
    EXPECT_GT(rbrt_str_compare(&ab, &a), 0);
    EXPECT_LT(rbrt_str_compare(&A, &a), 0);
    EXPECT_EQ(rbrt_str_compare(&empty, &empty2), 0);
    EXPECT_LT(rbrt_str_compare(&empty, &a), 0);
}

TEST_F(RbasicString, AssignAndConcat)
{
    rbrt_str a = make("ab"), b = {nullptr, 0};
    rbrt_str y = view("y"), x = view("x");
    EXPECT_EQ(rbrt_concat(&heap, &b, &a, &y), RB_OK);
    EXPECT_EQ(text(b), "aby");
    EXPECT_EQ(rbrt_concat(&heap, &a, &x, &a), RB_OK);  // A$ = "x" + A$
    EXPECT_EQ(text(a), "xab");
    EXPECT_EQ(rbrt_left(&heap, &a, &a, 2), RB_OK);  // A$ = LEFT$(A$, 2)
    EXPECT_EQ(text(a), "xa");
    EXPECT_EQ(rbrt_str_copy(&heap, &b, &a), RB_OK);
    EXPECT_EQ(text(b), "xa");
    EXPECT_NE(b.data, a.data);
    rbrt_str_free(&heap, &a);
    rbrt_str_free(&heap, &b);
    EXPECT_EQ(rbrt_heap_collect(&heap), heap.size);
}

TEST_F(RbasicString, CollectorMovesStringsAndKeepsTheirDescriptors)
{
    std::vector<rbrt_str> vars(200, rbrt_str{nullptr, 0});
    for(size_t i = 0; i < vars.size(); i++)
        ASSERT_EQ(rbrt_str_set(&heap, &vars[i], std::string(100, (char)('A' + i % 26)).data(), 100), RB_OK);
    for(size_t i = 0; i < vars.size(); i += 2) rbrt_str_free(&heap, &vars[i]);
    size_t   free_before = heap.size - heap.top;
    uint32_t sadd        = rbrt_sadd(&heap, &vars[199]);
    size_t   free_after  = rbrt_heap_collect(&heap);
    EXPECT_GT(free_after, free_before);
    EXPECT_LT(rbrt_sadd(&heap, &vars[199]), sadd);  // moved down
    EXPECT_GE(rbrt_sadd(&heap, &vars[1]), 0x1000u);
    for(size_t i = 1; i < vars.size(); i += 2) EXPECT_EQ(text(vars[i]), std::string(100, (char)('A' + i % 26)));
    for(size_t i = 1; i < vars.size(); i += 2) rbrt_str_free(&heap, &vars[i]);
    EXPECT_EQ(rbrt_heap_collect(&heap), heap.size);
}

TEST_F(RbasicString, OutOfStringSpaceCollectsFirst)
{
    // Fill the space with garbage: the next allocation must collect it rather than fail.
    rbrt_str tmp = {nullptr, 0};
    for(int i = 0; i < 100; i++) ASSERT_EQ(rbrt_space(&heap, &tmp, 2000), RB_OK);
    rbrt_str big = {nullptr, 0};
    EXPECT_EQ(rbrt_space(&heap, &big, 30000), RB_OK);
    EXPECT_EQ(big.len, 30000);
    rbrt_str big2 = {nullptr, 0}, big3 = {nullptr, 0};
    EXPECT_EQ(rbrt_space(&heap, &big2, 30000), RB_OK);
    EXPECT_EQ(rbrt_space(&heap, &big3, 10000), RB_ERR_OUT_OF_STRING_SPACE);
    EXPECT_EQ(big3.len, 0);
    rbrt_str_free(&heap, &big2);
    EXPECT_EQ(rbrt_concat(&heap, &big2, &big, &big), RB_ERR_OUT_OF_STRING_SPACE);  // longer than 32767
    rbrt_str_free(&heap, &big);
    EXPECT_EQ(rbrt_space(&heap, &big3, 32767), RB_OK);
    EXPECT_EQ(rbrt_sadd(&heap, &tmp) != 0, true);
    rbrt_str empty = {nullptr, 0};
    EXPECT_EQ(rbrt_sadd(&heap, &empty), 0u);
}