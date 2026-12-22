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
 * @file io_files.cpp
 * @brief Tests of OPEN, CLOSE, RANDOM and BINARY files, the statements on names, ENVIRON and the devices, against
 *        what QBasic 1.1 answered for each case.
 */

#include "io_helpers.h"

#include <vector>

namespace
{
TEST_F(RbasicIo, OpenErrors)
{
    h.write_file("E.TXT", "e");
    h.write_file("RO.TXT", "ro");
    h.read_only("RO.TXT");
    std::filesystem::create_directory(h.map("DIR1"));
    EXPECT_EQ(open("NOSUCH.TXT", RBIO_INPUT, 1), RB_ERR_FILE_NOT_FOUND);
    EXPECT_EQ(open("\\NODIR\\X.TXT", RBIO_OUTPUT, 1), RB_ERR_PATH_NOT_FOUND);
    EXPECT_EQ(open("E.TXT", RBIO_OUTPUT, 0), RB_ERR_BAD_FILE_NAME_OR_NUMBER);
    EXPECT_EQ(open("E.TXT", RBIO_OUTPUT, 256), RB_ERR_BAD_FILE_NAME_OR_NUMBER);
    EXPECT_EQ(open("E.TXT", RBIO_OUTPUT, 255), RB_OK);
    rbio_close(&h.io, 255);

    struct
    {
        rbio_mode a, b;
        int       err;
    } twice[] = {
        // Measured on QBasic 1.1: only a second opening that writes, OUTPUT or APPEND, finds the file open
        {RBIO_OUTPUT,  RBIO_INPUT,  0},
        { RBIO_INPUT, RBIO_OUTPUT, 55},
        {RBIO_OUTPUT, RBIO_OUTPUT, 55},
        {RBIO_APPEND,  RBIO_INPUT,  0},
        { RBIO_INPUT, RBIO_APPEND, 55},
        { RBIO_INPUT,  RBIO_INPUT,  0},
        {RBIO_RANDOM, RBIO_OUTPUT, 55},
        {RBIO_OUTPUT, RBIO_RANDOM,  0},
        {RBIO_RANDOM, RBIO_RANDOM,  0},
        {RBIO_BINARY, RBIO_BINARY,  0},
        {RBIO_BINARY,  RBIO_INPUT,  0},
        {RBIO_OUTPUT, RBIO_BINARY,  0},
        {RBIO_APPEND, RBIO_APPEND, 55},
    };

    for(auto &t : twice)
    {
        EXPECT_EQ(open("E.TXT", t.a, 1), RB_OK);
        EXPECT_EQ(open("e.txt", t.b, 2), t.err);
        rbio_close_all(&h.io);
    }
    EXPECT_EQ(open("E.TXT", RBIO_OUTPUT, 1), RB_OK);
    EXPECT_EQ(open("F.TXT", RBIO_OUTPUT, 1), RB_ERR_FILE_ALREADY_OPEN);
    rbio_close(&h.io, 1);
    EXPECT_EQ(open("", RBIO_OUTPUT, 1), RB_ERR_BAD_FILE_NAME_OR_NUMBER);
    EXPECT_EQ(open("A?B", RBIO_OUTPUT, 1), RB_ERR_BAD_FILE_NAME);
    EXPECT_EQ(open("A*B", RBIO_INPUT, 1), RB_ERR_BAD_FILE_NAME);
    EXPECT_EQ(open("DIR1", RBIO_INPUT, 1), RB_ERR_PATH_FILE_ACCESS);
    EXPECT_EQ(open("DIR1", RBIO_OUTPUT, 1), RB_ERR_PATH_FILE_ACCESS);
    EXPECT_EQ(open("RO.TXT", RBIO_OUTPUT, 1), RB_ERR_PATH_FILE_ACCESS);
    EXPECT_EQ(open("RO.TXT", RBIO_APPEND, 1), RB_ERR_PATH_FILE_ACCESS);
    /* Without ACCESS, BINARY and RANDOM open a read-only file to read it. */
    for(rbio_mode m : {RBIO_BINARY, RBIO_RANDOM, RBIO_INPUT})
    {
        EXPECT_EQ(open("RO.TXT", m, 1), RB_OK);
        rbio_close(&h.io, 1);
    }
    for(rbio_mode m : {RBIO_BINARY, RBIO_RANDOM, RBIO_APPEND})
    {
        EXPECT_EQ(open("NEW.TXT", m, 1), RB_OK);
        EXPECT_EQ(where(1).substr(0, 3), m == RBIO_APPEND ? "0 1" : "0 1");
        rbio_close(&h.io, 1);
        EXPECT_EQ(h.read_file("NEW.TXT"), "");
    }
    rb_integer i = 7;
    EXPECT_EQ(open("E.TXT", RBIO_BINARY, 1, RBIO_NONE, RBIO_ACCESS_READ), RB_OK);
    EXPECT_EQ(rbio_put_data(&h.io, 1, 1, &i, 2), RB_ERR_PATH_FILE_ACCESS);
    rbio_close(&h.io, 1);
    EXPECT_EQ(open("E.TXT", RBIO_BINARY, 1, RBIO_NONE, RBIO_ACCESS_WRITE), RB_OK);
    EXPECT_EQ(rbio_get_data(&h.io, 1, 1, &i, 2), RB_ERR_PATH_FILE_ACCESS);
    rbio_close(&h.io, 1);
    EXPECT_EQ(open("RO.TXT", RBIO_BINARY, 1, RBIO_NONE, RBIO_ACCESS_READ), RB_OK);
    rbio_close(&h.io, 1);
    EXPECT_EQ(open("R.DAT", RBIO_RANDOM, 1, 0), RB_ERR_ILLEGAL_FUNCTION_CALL);
    EXPECT_EQ(open("R.DAT", RBIO_INPUT, 1, 5), RB_ERR_FILE_NOT_FOUND);
    EXPECT_EQ(open("E.TXT", RBIO_INPUT, 1, 5), RB_OK);
    rbio_close(&h.io, 1);
}

TEST_F(RbasicIo, LockAndUnlock)
{
    /* Measured with SHARE loaded: ranges must be unlocked as they were locked, a sequential file is locked whole. */
    ASSERT_EQ(open("LK.DAT", RBIO_RANDOM, 1, 10), RB_OK);
    EXPECT_EQ(rbio_lock(&h.io, 1, 2, 3, true), RB_OK);
    EXPECT_EQ(rbio_lock(&h.io, 1, 2, RBIO_NONE, false), RB_ERR_PERMISSION_DENIED);
    EXPECT_EQ(rbio_lock(&h.io, 1, 2, 3, false), RB_OK);
    EXPECT_EQ(rbio_lock(&h.io, 1, RBIO_NONE, RBIO_NONE, true), RB_OK);
    EXPECT_EQ(rbio_lock(&h.io, 1, RBIO_NONE, RBIO_NONE, false), RB_OK);
    EXPECT_EQ(rbio_lock(&h.io, 1, 3, 2, true), RB_ERR_PERMISSION_DENIED);
    EXPECT_EQ(rbio_lock(&h.io, 1, 0, RBIO_NONE, true), RB_ERR_BAD_RECORD_NUMBER);
    EXPECT_EQ(rbio_lock(&h.io, 1, RBIO_NONE, 2, true), RB_OK);
    EXPECT_EQ(rbio_lock(&h.io, 1, RBIO_NONE, 2, false), RB_OK);
    EXPECT_EQ(rbio_lock(&h.io, 1, 100, RBIO_NONE, true), RB_OK);
    EXPECT_EQ(rbio_lock(&h.io, 1, 100, RBIO_NONE, false), RB_OK);
    EXPECT_EQ(rbio_lock(&h.io, 1, 2, RBIO_NONE, true), RB_OK);
    EXPECT_EQ(rbio_lock(&h.io, 1, 2, RBIO_NONE, true), RB_ERR_PERMISSION_DENIED);
    rbio_close(&h.io, 1);
    ASSERT_EQ(open("LK.DAT", RBIO_INPUT, 1), RB_OK);
    EXPECT_EQ(rbio_lock(&h.io, 1, 2, 3, true), RB_OK);
    EXPECT_EQ(rbio_lock(&h.io, 1, RBIO_NONE, RBIO_NONE, false), RB_OK);
    EXPECT_EQ(rbio_lock(&h.io, 1, 2, 3, false), RB_ERR_PERMISSION_DENIED);
}

TEST_F(RbasicIo, NumbersThatAreNotOpen)
{
    rb_integer e;
    rb_long    l;
    EXPECT_EQ(rbio_close(&h.io, 7), RB_OK);
    EXPECT_EQ(rbio_close(&h.io, 0), RB_OK);
    EXPECT_EQ(rbio_close(&h.io, 256), RB_OK);
    EXPECT_EQ(rbio_eof(&h.io, 7, &e), RB_ERR_BAD_FILE_NAME_OR_NUMBER);
    EXPECT_EQ(rbio_lof(&h.io, 7, &l), RB_ERR_BAD_FILE_NAME_OR_NUMBER);
    EXPECT_EQ(rbio_loc(&h.io, 7, &l), RB_ERR_BAD_FILE_NAME_OR_NUMBER);
    EXPECT_EQ(rbio_seek_pos(&h.io, 7, &l), RB_ERR_BAD_FILE_NAME_OR_NUMBER);
    EXPECT_EQ(print(7, "x"), RB_ERR_BAD_FILE_NAME_OR_NUMBER);
    EXPECT_EQ(rbio_eof(&h.io, 0, &e), RB_ERR_BAD_FILE_NAME_OR_NUMBER);
    EXPECT_EQ(rbio_eof(&h.io, 256, &e), RB_ERR_BAD_FILE_NAME_OR_NUMBER);
}

TEST_F(RbasicIo, FreefileCloseAndReset)
{
    rb_integer n;
    open("E.TXT", RBIO_OUTPUT, 3);
    open("F.TXT", RBIO_OUTPUT, 1);
    open("G.TXT", RBIO_OUTPUT, 9);
    EXPECT_EQ(rbio_freefile(&h.io, &n), RB_OK);
    EXPECT_EQ(n, 2);
    rbio_close(&h.io, 1);
    rbio_freefile(&h.io, &n);
    EXPECT_EQ(n, 1);
    EXPECT_EQ(rbio_close_all(&h.io), RB_OK);
    EXPECT_EQ(print(3, "x"), RB_ERR_BAD_FILE_NAME_OR_NUMBER);
}

TEST_F(RbasicIo, OldFormOfOpen)
{
    auto old = [&](const std::string &mode, const std::string &name, int len = RBIO_NONE)
    {
        rbrt_str m = h.str(mode), n = h.str(name);
        int      err = rbio_open_old(&h.io, &m, 1, &n, len);
        return err;
    };
    EXPECT_EQ(old("O", "OLD.TXT"), RB_OK);
    println(1, "old");
    rbio_close(&h.io, 1);
    EXPECT_EQ(old("i", "OLD.TXT"), RB_OK);
    EXPECT_EQ(line_input(1), "old");
    rbio_close(&h.io, 1);
    EXPECT_EQ(old("X", "OLD.TXT"), RB_ERR_BAD_FILE_MODE);
    EXPECT_EQ(old("R", "OLD.DAT", 20), RB_OK);
    EXPECT_EQ(rbio_field(&h.io, 1, 0, 20, &var), RB_OK);
    rbio_close(&h.io, 1);
    EXPECT_EQ(old("Rand", "OLD.DAT"), RB_OK);
    rbio_close(&h.io, 1);
    EXPECT_EQ(old("", "OLD.DAT"), RB_ERR_BAD_FILE_MODE);
    EXPECT_EQ(old(" O", "OLD.TXT"), RB_ERR_BAD_FILE_MODE);
    EXPECT_EQ(old("A", "OLD.TXT"), RB_OK);
    EXPECT_EQ(where(1), "0 6 5 E54");
}

TEST_F(RbasicIo, RandomFileWithFields)
{
    ASSERT_EQ(open("R.DAT", RBIO_RANDOM, 1, 10), RB_OK);
    EXPECT_EQ(where(1), "0 1 0 0");
    rbrt_str f1 = {nullptr, 0}, f2 = {nullptr, 0}, g1 = {nullptr, 0}, g2 = {nullptr, 0};
    EXPECT_EQ(rbio_field(&h.io, 1, 0, 4, &f1), RB_OK);
    EXPECT_EQ(rbio_field(&h.io, 1, 4, 6, &f2), RB_OK);
    EXPECT_EQ(rbio_test::Host::text(f1), std::string(4, '\0'));
    rbrt_str ab = h.str("ab"), cd = h.str("cd"), e = h.str("e"), ff = h.str("f");
    rbrt_lset(&f1, &ab);
    rbrt_rset(&f2, &cd);
    EXPECT_EQ(rbio_put_record(&h.io, 1, 1), RB_OK);
    EXPECT_EQ(where(1), "1 2 10 0");
    rbrt_lset(&f1, &e);
    EXPECT_EQ(rbio_put_record(&h.io, 1, RBIO_NONE), RB_OK);
    EXPECT_EQ(where(1), "2 3 20 0");
    rbrt_lset(&f1, &ff);
    EXPECT_EQ(rbio_put_record(&h.io, 1, 5), RB_OK);
    EXPECT_EQ(where(1), "5 6 50 0");
    EXPECT_EQ(rbio_get_record(&h.io, 1, 1), RB_OK);
    EXPECT_EQ(rbio_test::Host::text(f1) + "|" + rbio_test::Host::text(f2), "ab  |    cd");
    EXPECT_EQ(where(1), "1 2 50 0");
    EXPECT_EQ(rbio_get_record(&h.io, 1, RBIO_NONE), RB_OK);
    EXPECT_EQ(rbio_test::Host::text(f1), "e   ");
    EXPECT_EQ(rbio_get_record(&h.io, 1, 5), RB_OK);
    EXPECT_EQ(where(1), "5 6 50 0");
    /* Past the end: zeros, and EOF. */
    EXPECT_EQ(rbio_get_record(&h.io, 1, 9), RB_OK);
    EXPECT_EQ(f1.data[0], 0);
    EXPECT_EQ(where(1), "9 10 50 -1");
    EXPECT_EQ(rbio_get_record(&h.io, 1, RBIO_NONE), RB_OK);
    EXPECT_EQ(where(1), "10 11 50 -1");
    EXPECT_EQ(rbio_put_record(&h.io, 1, 0), RB_ERR_BAD_RECORD_NUMBER);
    EXPECT_EQ(rbio_get_record(&h.io, 1, -1), RB_ERR_BAD_RECORD_NUMBER);
    EXPECT_EQ(rbio_seek(&h.io, 1, 0), RB_ERR_BAD_RECORD_NUMBER);
    EXPECT_EQ(rbio_seek(&h.io, 1, 3), RB_OK);
    EXPECT_EQ(where(1), "2 3 50 0");
    /* FIELD maps its variables one after the other, stopping at the one past the record. */
    EXPECT_EQ(rbio_field(&h.io, 1, 0, 8, &f1), RB_OK);
    EXPECT_EQ(rbio_field(&h.io, 1, 8, 3, &f2), RB_ERR_FIELD_OVERFLOW);
    EXPECT_EQ(f1.len, 8);
    EXPECT_EQ(f2.len, 6);
    EXPECT_EQ(rbio_field(&h.io, 1, 0, 5, &g1), RB_OK);
    EXPECT_EQ(rbio_field(&h.io, 1, 5, 5, &g2), RB_OK);
    /* PRINT # writes in the record buffer, INPUT # reads it, both stopped by its end. */
    EXPECT_EQ(rbio_get_record(&h.io, 1, 9), RB_OK);
    EXPECT_EQ(println(1, "x"), RB_OK);
    EXPECT_EQ(input(1), "E50");
    rb_integer i = 258;
    EXPECT_EQ(rbio_put_data(&h.io, 1, 7, &i, 2), RB_ERR_FIELD_STATEMENT_ACTIVE);
    rbrt_str hello = h.str("helloworld");
    EXPECT_EQ(rbio_put_string(&h.io, 1, 9, &hello), RB_ERR_BAD_RECORD_LENGTH);
    rbrt_str hellowor = h.str("hellowor");
    EXPECT_EQ(rbio_put_string(&h.io, 1, 9, &hellowor), RB_ERR_FIELD_STATEMENT_ACTIVE);
    EXPECT_EQ(rbio_get_data(&h.io, 1, 7, &i, 2), RB_ERR_FIELD_STATEMENT_ACTIVE);
    EXPECT_EQ(rbio_test::Host::text(f1), std::string("x\r\n\0\0\0\0\0", 8));
    EXPECT_EQ(rbio_test::Host::text(g1), std::string("x\r\n\0\0", 5));
    rbio_close(&h.io, 1);
    EXPECT_EQ(f1.len + g1.len, 0);

    /* The default record is 128 bytes; a record cut by the end of the file makes EOF true. */
    ASSERT_EQ(open("R.DAT", RBIO_RANDOM, 1), RB_OK);
    rbrt_str big = {nullptr, 0};
    EXPECT_EQ(rbio_field(&h.io, 1, 0, 128, &big), RB_OK);
    EXPECT_EQ(rbio_field(&h.io, 1, 0, 129, &big), RB_ERR_FIELD_OVERFLOW);
    EXPECT_EQ(rbio_get_record(&h.io, 1, 1), RB_OK);
    EXPECT_EQ(where(1), "1 2 50 -1");
    EXPECT_EQ(rbio_test::Host::text(big).substr(0, 2), "ab");
    /* A variable given another value leaves the buffer. */
    rbrt_str abc = h.str("abc");
    rbrt_str_copy(&h.heap, &big, &abc);
    rbio_close(&h.io, 1);
    EXPECT_EQ(rbio_test::Host::text(big), "abc");
    rbrt_str_free(&h.heap, &big);
    EXPECT_EQ(h.read_file("R.DAT").substr(0, 20), std::string("ab      cde       cd", 20));
}

TEST_F(RbasicIo, RandomFileWithVariables)
{
    ASSERT_EQ(open("V.DAT", RBIO_RANDOM, 1, 10), RB_OK);
    rb_long lof;
    auto    size = [&]
    {
        rbio_lof(&h.io, 1, &lof);
        return lof;
    };
    rbrt_str hello = h.str("hello");
    EXPECT_EQ(rbio_put_string(&h.io, 1, 1, &hello), RB_OK);
    EXPECT_EQ(size(), 7);
    rb_integer i = 258;
    EXPECT_EQ(rbio_put_data(&h.io, 1, 2, &i, 2), RB_OK);
    EXPECT_EQ(size(), 12);
    rbrt_str nine = h.str("123456789"), eight = h.str("12345678");
    EXPECT_EQ(rbio_put_string(&h.io, 1, 3, &nine), RB_ERR_BAD_RECORD_LENGTH);
    EXPECT_EQ(size(), 12);
    EXPECT_EQ(rbio_put_string(&h.io, 1, 3, &eight), RB_OK);
    EXPECT_EQ(size(), 30);
    uint8_t rec[5] = {7, 0, 'x', 'y', 'z'};
    EXPECT_EQ(rbio_put_data(&h.io, 1, 4, rec, 5), RB_OK);
    EXPECT_EQ(size(), 35);
    EXPECT_EQ(rbio_put_data(&h.io, 1, 5, "abcd", 4), RB_OK);
    EXPECT_EQ(size(), 44);
    rb_double d = 1.5;
    EXPECT_EQ(rbio_put_data(&h.io, 1, 6, &d, 8), RB_OK);
    EXPECT_EQ(size(), 58);
    rbrt_str empty = {nullptr, 0};
    EXPECT_EQ(rbio_put_string(&h.io, 1, 7, &empty), RB_OK);
    EXPECT_EQ(size(), 62);
    EXPECT_EQ(rbio_get_string(&h.io, 1, 1, &var), RB_OK);
    EXPECT_EQ(rbio_test::Host::text(var), "hello");
    EXPECT_EQ(rbio_get_data(&h.io, 1, 1, &i, 2), RB_OK);
    EXPECT_EQ(i, 5);
    EXPECT_EQ(rbio_get_string(&h.io, 1, 9, &var), RB_OK);
    EXPECT_EQ(var.len, 0);
    EXPECT_EQ(where(1), "9 10 62 -1");
    char fs[4];
    EXPECT_EQ(rbio_get_data(&h.io, 1, 5, fs, 4), RB_OK);
    EXPECT_EQ(std::string(fs, 4), "abcd");
    EXPECT_EQ(rbio_put_data(&h.io, 1, RBIO_NONE, &d, 8), RB_OK);
    EXPECT_EQ(where(1), "6 7 62 0");
    EXPECT_EQ(rbio_field(&h.io, 1, 0, 2, &var), RB_OK);
    rbio_close(&h.io, 1);

    ASSERT_EQ(open("V.DAT", RBIO_RANDOM, 1, 10), RB_OK);
    rbrt_str f = {nullptr, 0};
    rbio_field(&h.io, 1, 0, 10, &f);
    EXPECT_EQ(println(1, "abc"), RB_OK);
    EXPECT_EQ(println(1, "defghij"), RB_ERR_FIELD_OVERFLOW);
    EXPECT_EQ(rbio_put_record(&h.io, 1, 9), RB_OK);
    EXPECT_EQ(println(1, "12345678"), RB_OK);
    EXPECT_EQ(println(1, "1"), RB_ERR_FIELD_OVERFLOW);
    EXPECT_EQ(rbio_put_record(&h.io, 1, 10), RB_OK);
    EXPECT_EQ(rbio_get_record(&h.io, 1, 10), RB_OK);
    EXPECT_EQ(line_input(1), "12345678");
    EXPECT_EQ(line_input(1), "E50");
    EXPECT_EQ(rbio_get_record(&h.io, 1, 1), RB_OK);
    EXPECT_EQ(input_chars(1, 3), std::string("\5\0h", 3));
    EXPECT_EQ(rbio_write_string(&h.io, 1, (const uint8_t *)"ab", 2, true), RB_OK);
    rb_long loc;
    rbio_loc(&h.io, 1, &loc);
    EXPECT_EQ(loc, 1);
    rbio_close(&h.io, 1);
}

TEST_F(RbasicIo, BinaryFile)
{
    ASSERT_EQ(open("B.DAT", RBIO_BINARY, 1), RB_OK);
    EXPECT_EQ(where(1), "0 1 0 0");
    rbrt_str hello = h.str("hello");
    EXPECT_EQ(rbio_put_string(&h.io, 1, RBIO_NONE, &hello), RB_OK);
    EXPECT_EQ(where(1), "5 6 5 0");
    rb_integer i = -2;
    EXPECT_EQ(rbio_put_data(&h.io, 1, 10, &i, 2), RB_OK);
    EXPECT_EQ(where(1), "11 12 11 0");
    rb_long   l = 65537;
    rb_single s = 1.5f;
    rbio_put_data(&h.io, 1, RBIO_NONE, &l, 4);
    rbio_put_data(&h.io, 1, RBIO_NONE, &s, 4);
    EXPECT_EQ(where(1), "19 20 19 0");
    rbrt_str_set(&h.heap, &var, "   ", 3);
    EXPECT_EQ(rbio_get_string(&h.io, 1, 2, &var), RB_OK);
    EXPECT_EQ(rbio_test::Host::text(var), "ell");
    EXPECT_EQ(where(1), "4 5 19 0");
    rbrt_str_free(&h.heap, &var);
    /* An empty string reads nothing, and does not move either. */
    EXPECT_EQ(rbio_get_string(&h.io, 1, 2, &var), RB_OK);
    EXPECT_EQ(where(1), "4 5 19 0");
    /* Reading past the end: what is there, zeros after, the position moved by what was read. */
    i = 7;
    EXPECT_EQ(rbio_get_data(&h.io, 1, 19, &i, 2), RB_OK);
    EXPECT_EQ(i, 63);
    EXPECT_EQ(where(1), "19 20 19 -1");
    i = 7;
    EXPECT_EQ(rbio_get_data(&h.io, 1, 25, &i, 2), RB_OK);
    EXPECT_EQ(i, 0);
    EXPECT_EQ(where(1), "24 25 19 -1");
    rbrt_str_set(&h.heap, &var, "abcd", 4);
    EXPECT_EQ(rbio_get_string(&h.io, 1, 18, &var), RB_OK);
    EXPECT_EQ(var.len, 4);
    EXPECT_EQ(rbio_test::Host::text(var), std::string("\xc0\x3f\0\0", 4));
    EXPECT_EQ(where(1), "19 20 19 -1");
    EXPECT_EQ(rbio_seek(&h.io, 1, 0), RB_ERR_BAD_RECORD_NUMBER);
    EXPECT_EQ(rbio_seek(&h.io, 1, 30), RB_OK);
    EXPECT_EQ(where(1), "29 30 19 0");
    EXPECT_EQ(input_chars(1, 2), "");
    EXPECT_EQ(rbio_seek(&h.io, 1, 1), RB_OK);
    EXPECT_EQ(input_chars(1, 3), "hel");
    EXPECT_EQ(where(1), "3 4 19 0");
    EXPECT_EQ(line_input(1), "E54");
    EXPECT_EQ(print(1, "ZZ"), RB_ERR_BAD_FILE_MODE);
    EXPECT_EQ(rbio_write_string(&h.io, 1, (const uint8_t *)"Q", 1, true), RB_ERR_BAD_FILE_MODE);
    EXPECT_EQ(rbio_field(&h.io, 1, 0, 2, &var), RB_ERR_BAD_FILE_MODE);
    EXPECT_EQ(rbio_get_record(&h.io, 1, 1), RB_ERR_VARIABLE_REQUIRED);
    EXPECT_EQ(input(1), "E54");
    rbrt_str q = h.str("q");
    EXPECT_EQ(rbio_put_string(&h.io, 1, 40, &q), RB_OK);
    EXPECT_EQ(where(1), "40 41 40 0");
    rbrt_str empty = {nullptr, 0};
    EXPECT_EQ(rbio_put_string(&h.io, 1, 1, &empty), RB_OK);
    EXPECT_EQ(where(1), "0 1 40 0");
    rbio_close(&h.io, 1);
}

TEST_F(RbasicIo, KillNameAndDirectories)
{
    h.write_file("OLD.TXT", "old");
    h.write_file("RO.TXT", "ro");
    h.read_only("RO.TXT");
    std::filesystem::create_directory(h.map("DIR1"));
    std::filesystem::create_directory(h.map("DIR2"));
    auto kill = [&](const std::string &p)
    {
        rbrt_str s = h.str(p);
        return rbio_kill(&h.io, &s);
    };
    auto name = [&](const std::string &a, const std::string &b)
    {
        rbrt_str s = h.str(a), t = h.str(b);
        return rbio_name(&h.io, &s, &t);
    };
    auto dir = [&](int (*op)(rbio *, const rbrt_str *), const std::string &p)
    {
        rbrt_str s = h.str(p);
        return op(&h.io, &s);
    };
    EXPECT_EQ(kill("NOSUCH.TXT"), RB_ERR_FILE_NOT_FOUND);
    h.write_file("K1.TMP", "");
    h.write_file("K2.TMP", "");
    EXPECT_EQ(kill("K?.TMP"), RB_OK);
    EXPECT_FALSE(h.exists("K1.TMP") || h.exists("K2.TMP"));
    open("K3.TMP", RBIO_OUTPUT, 1);
    EXPECT_EQ(kill("K3.TMP"), RB_ERR_FILE_ALREADY_OPEN);
    rbio_close(&h.io, 1);
    EXPECT_EQ(kill("DIR1"), RB_ERR_FILE_NOT_FOUND);
    EXPECT_EQ(kill("RO.TXT"), RB_ERR_PATH_FILE_ACCESS);
    EXPECT_EQ(kill(""), RB_ERR_FILE_NOT_FOUND);
    EXPECT_EQ(kill("\\NODIR\\*.*"), RB_ERR_FILE_NOT_FOUND);

    h.write_file("E.TXT", "e");
    EXPECT_EQ(name("OLD.TXT", "OLD2.TXT"), RB_OK);
    EXPECT_EQ(name("OLD2.TXT", "E.TXT"), RB_ERR_FILE_ALREADY_EXISTS);
    EXPECT_EQ(name("NOSUCH.TXT", "N.TXT"), RB_ERR_FILE_NOT_FOUND);
    open("OLD2.TXT", RBIO_INPUT, 1);
    EXPECT_EQ(name("OLD2.TXT", "OLD3.TXT"), RB_ERR_FILE_ALREADY_OPEN);
    rbio_close(&h.io, 1);
    EXPECT_EQ(name("OLD2.TXT", "DIR1\\OLD2.TXT"), RB_OK);
    EXPECT_EQ(name("DIR1\\OLD2.TXT", "\\NODIR\\X.TXT"), RB_ERR_PATH_NOT_FOUND);
    EXPECT_EQ(name("*.TXT", "X.TXT"), RB_ERR_BAD_FILE_NAME);
    EXPECT_EQ(name("DIR2", "DIR3"), RB_OK);

    EXPECT_EQ(dir(rbio_mkdir, "DIR1"), RB_ERR_PATH_FILE_ACCESS);
    EXPECT_EQ(dir(rbio_mkdir, "DIR4"), RB_OK);
    EXPECT_EQ(dir(rbio_mkdir, "\\NODIR\\DIR5"), RB_ERR_PATH_NOT_FOUND);
    EXPECT_EQ(dir(rbio_mkdir, ""), RB_ERR_PATH_NOT_FOUND);
    EXPECT_EQ(dir(rbio_mkdir, "E.TXT"), RB_ERR_PATH_FILE_ACCESS);
    EXPECT_EQ(dir(rbio_chdir, "NODIR"), RB_ERR_PATH_NOT_FOUND);
    EXPECT_EQ(dir(rbio_chdir, "DIR4"), RB_OK);
    EXPECT_EQ(h.cwd, "DIR4");
    EXPECT_EQ(dir(rbio_chdir, ".."), RB_OK);
    EXPECT_EQ(dir(rbio_chdir, ""), RB_ERR_PATH_NOT_FOUND);
    EXPECT_EQ(dir(rbio_chdir, "E.TXT"), RB_ERR_PATH_NOT_FOUND);
    EXPECT_EQ(dir(rbio_rmdir, "DIR1"), RB_ERR_PATH_FILE_ACCESS);
    EXPECT_EQ(dir(rbio_rmdir, "DIR4"), RB_OK);
    EXPECT_EQ(dir(rbio_rmdir, "NODIR"), RB_ERR_PATH_NOT_FOUND);
    EXPECT_EQ(dir(rbio_rmdir, "E.TXT"), RB_ERR_PATH_FILE_ACCESS);
    EXPECT_EQ(dir(rbio_rmdir, ""), RB_ERR_PATH_NOT_FOUND);
}

TEST_F(RbasicIo, LongNamesAreTakenAsTheyAre)
{
    ASSERT_EQ(open("LONGFILENAME.TEXT", RBIO_OUTPUT, 1), RB_OK);
    println(1, "long");
    rbio_close(&h.io, 1);
    EXPECT_EQ(h.read_file("LONGFILENAME.TEXT"), "long\r\n");
}

struct Text
{ std::string text; };

void collect(void *ctx, const uint8_t *data, size_t len)
{ static_cast<Text *>(ctx)->text.append((const char *)data, len); }

TEST_F(RbasicIo, FilesListsAsQBasic)
{
    for(const char *f : {"IL.TXT", "IM.TXT", "IN.TXT", "IS.TXT", "IZ.TXT", "RO.TXT", "W2.TXT", "F1.BAS"})
        h.write_file(f, "x");
    std::filesystem::create_directory(h.map("DIR1"));
    std::filesystem::create_directory(h.map("T"));
    Text      t;
    rbrt_sink sink = {collect, &t};
    rbrt_str  pat  = h.str("*.TXT");
    EXPECT_EQ(rbio_files(&h.io, &pat, 80, &sink), RB_OK);
    EXPECT_EQ(t.text, "C:\\\r\n"
                      "IL      .TXT      IM      .TXT      IN      .TXT      IS      .TXT      \r\n"
                      "IZ      .TXT      RO      .TXT      W2      .TXT      \r\n"
                      " 123456789 Bytes free\r\n");
    rbrt_str t_dir = h.str("T");
    rbio_chdir(&h.io, &t_dir);
    t.text.clear();
    rbrt_str all = h.str("");
    EXPECT_EQ(rbio_files(&h.io, &all, 80, &sink), RB_OK);
    EXPECT_EQ(t.text, "C:\\T\r\n        .   <DIR>         ..  <DIR> \r\n 123456789 Bytes free\r\n");
    t.text.clear();
    rbrt_str dir1 = h.str("\\DIR1");
    EXPECT_EQ(rbio_files(&h.io, &dir1, 80, &sink), RB_OK);
    EXPECT_EQ(t.text, "C:\\T\r\nDIR1        <DIR> \r\n 123456789 Bytes free\r\n");
    // The directory is written before File not found, as QBasic 1.1 wrote it
    rbrt_str none = h.str("NOSUCH.*"), nodir = h.str("\\NODIR\\*.*");
    t.text.clear();
    EXPECT_EQ(rbio_files(&h.io, &none, 80, &sink), RB_ERR_FILE_NOT_FOUND);
    EXPECT_EQ(t.text, "C:\\T\r\n");
    EXPECT_EQ(rbio_files(&h.io, &nodir, 80, &sink), RB_ERR_FILE_NOT_FOUND);
}

TEST_F(RbasicIo, ShellRunsItsCommand)
{
    rbrt_str cmd = h.str("DIR /W"), none = {nullptr, 0};
    EXPECT_EQ(rbio_shell(&h.io, &cmd), RB_OK);
    EXPECT_EQ(rbio_shell(&h.io, &none), RB_OK);
    EXPECT_EQ(h.shell_commands, (std::vector<std::string>{"DIR /W", ""}));
    EXPECT_EQ(h.shell_environments[0], std::vector<std::string>{});
}

TEST_F(RbasicIo, ShellGivesTheEnvironmentEnvironLeft)
{
    /* QBasic 1.1 (qbasic/SHELLENV.BAS): ENVIRON's changes, a value changed, one removed, one added, reach SET. */
    const char *start[] = {"COMSPEC=C:\\COMMAND.COM", "RBFIX=0123456789", "RBPAD=0123456789", nullptr};
    ASSERT_EQ(rbio_env_init(&h.io, start), RB_OK);
    rbrt_str fix = h.str("RBFIX=hello"), pad = h.str("RBPAD="), add = h.str("RBNEW=abc"), set = h.str("SET");
    ASSERT_EQ(rbio_environ(&h.io, &fix), RB_OK);
    ASSERT_EQ(rbio_environ(&h.io, &pad), RB_OK);
    ASSERT_EQ(rbio_environ(&h.io, &add), RB_OK);
    EXPECT_EQ(rbio_shell(&h.io, &set), RB_OK);
    ASSERT_EQ(h.shell_environments.size(), 1u);
    EXPECT_EQ(h.shell_environments[0],
              (std::vector<std::string>{"COMSPEC=C:\\COMMAND.COM", "RBFIX=hello", "RBNEW=abc"}));
}

TEST_F(RbasicIo, Environment)
{
    const char *start[] = {"PATH=C:\\DOS", nullptr};
    ASSERT_EQ(rbio_env_init(&h.io, start), RB_OK);
    auto set = [&](const std::string &s)
    {
        rbrt_str v = h.str(s);
        return rbio_environ(&h.io, &v);
    };
    auto get = [&](const std::string &s)
    {
        rbrt_str n   = h.str(s);
        int      err = rbio_environ_name(&h.io, &n, &var);
        return err ? "E" + std::to_string(err) : rbio_test::Host::text(var);
    };
    auto at = [&](int i)
    {
        int err = rbio_environ_index(&h.io, i, &var);
        return err ? "E" + std::to_string(err) : rbio_test::Host::text(var);
    };
    EXPECT_EQ(get("PATH"), "C:\\DOS");
    EXPECT_EQ(get("path"), "");
    EXPECT_EQ(get("NOSUCH"), "");
    EXPECT_EQ(set("RBX=1 2"), RB_OK);
    EXPECT_EQ(get("RBX"), "1 2");
    EXPECT_EQ(set("RBY 5"), RB_OK);
    EXPECT_EQ(get("RBY"), "5");
    EXPECT_EQ(set("rbz=low"), RB_OK);
    EXPECT_EQ(get("RBZ"), "");
    EXPECT_EQ(get("rbz"), "low");
    EXPECT_EQ(set("RBX="), RB_OK);
    EXPECT_EQ(get("RBX"), "");
    EXPECT_EQ(set(" RBW = 3 "), RB_ERR_ILLEGAL_FUNCTION_CALL);
    EXPECT_EQ(set("RBV;7"), RB_ERR_ILLEGAL_FUNCTION_CALL);
    EXPECT_EQ(set("RBU=a=b"), RB_OK);
    EXPECT_EQ(get("RBU"), "a=b");
    EXPECT_EQ(set("RBT  9"), RB_OK);
    EXPECT_EQ(get("RBT"), "9");
    EXPECT_EQ(set("RBY=6"), RB_OK);
    EXPECT_EQ(set("RBY"), RB_ERR_ILLEGAL_FUNCTION_CALL);
    EXPECT_EQ(set("RBS="), RB_OK);
    EXPECT_EQ(set("=5"), RB_ERR_ILLEGAL_FUNCTION_CALL);
    EXPECT_EQ(set(""), RB_ERR_ILLEGAL_FUNCTION_CALL);
    EXPECT_EQ(set("RBW==3"), RB_OK);
    EXPECT_EQ(get("RBW"), "=3");
    EXPECT_EQ(get(""), "E5");
    EXPECT_EQ(at(0), "E5");
    EXPECT_EQ(at(-1), "E5");
    EXPECT_EQ(at(256), "E5");
    EXPECT_EQ(at(255), "");
    const char *expect[] = {"PATH=C:\\DOS", "rbz=low", "RBU=a=b", "RBT=9", "RBY=6", "RBW==3", ""};
    for(int i = 0; i < 7; i++) EXPECT_EQ(at(i + 1), expect[i]);
}

TEST_F(RbasicIo, CommandLine)
{
    EXPECT_EQ(rbio_command(&h.io, &var), RB_OK);
    EXPECT_EQ(var.len, 0);
    EXPECT_EQ(rbio_set_command(&h.io, "  abc Def"), RB_OK);
    EXPECT_EQ(rbio_command(&h.io, &var), RB_OK);
    EXPECT_EQ(rbio_test::Host::text(var), "ABC DEF");
}

TEST_F(RbasicIo, DevicesTakeTheirModes)
{
    struct
    {
        const char *name;
        rbio_mode   mode;
        int         err;
    } cases[] = {
        {          "SCRN:",  RBIO_INPUT, 54},
        {          "KYBD:", RBIO_OUTPUT, 54},
        {          "SCRN:", RBIO_RANDOM,  0},
        {          "SCRN:", RBIO_BINARY, 54},
        {          "SCRN:", RBIO_APPEND, 54},
        {          "CONS:",  RBIO_INPUT, 54},
        {          "LPT1:",  RBIO_INPUT, 54},
        {          "LPT1:", RBIO_RANDOM,  0},
        {          "LPT4:", RBIO_OUTPUT, 64},
        {           "XYZ:", RBIO_OUTPUT, 64},
        {          "scrn:", RBIO_OUTPUT,  0},
        {          "KYBD:",  RBIO_INPUT,  0},
        {       "SCRN:XYZ", RBIO_OUTPUT,  0},
        {          "COM3:", RBIO_RANDOM, 64},
        {          "CONS:", RBIO_RANDOM, 54},
        {          "LPT1:", RBIO_APPEND, 54},
        {          "CONS:", RBIO_APPEND, 54},
        {          "KYBD:", RBIO_RANDOM, 54},
        {          "KYBD:", RBIO_BINARY, 54},
        {       "LPT1:BIN", RBIO_OUTPUT,  0},
        {"COM1:9600,N,8,1", RBIO_BINARY, 54},
        {"COM1:9600,N,8,1", RBIO_APPEND,  0},
        {          "COM2:", RBIO_RANDOM, 68},
    };

    for(auto &c : cases)
    {
        SCOPED_TRACE(c.name);
        EXPECT_EQ(open(c.name, c.mode, 1), c.err);
        rbio_close(&h.io, 1);
    }
    EXPECT_EQ(open("SCRN:", RBIO_OUTPUT, 1), RB_OK);
    EXPECT_EQ(open("SCRN:", RBIO_OUTPUT, 2), RB_OK);
    rbio_close_all(&h.io);
    EXPECT_EQ(open("COM1:", RBIO_RANDOM, 1), RB_OK);
    EXPECT_EQ(open("COM1:", RBIO_RANDOM, 2), RB_ERR_FILE_ALREADY_OPEN);
    rbio_close_all(&h.io);
}

TEST_F(RbasicIo, DevicesFunctions)
{
    ASSERT_EQ(open("SCRN:", RBIO_OUTPUT, 1), RB_OK);
    EXPECT_EQ(where(1), "E5 0 E5 E5");
    EXPECT_EQ(rbio_seek(&h.io, 1, 1), RB_OK);
    EXPECT_EQ(rbio_put_record(&h.io, 1, 1), RB_ERR_BAD_FILE_MODE);
    EXPECT_EQ(rbio_width(&h.io, 1, 20), RB_OK);
    println(1, "on screen");
    // Measured on QBasic 1.1: SCRN: takes a carriage return and its line feed as one new line, either alone as one
    print(1, "a\nb");
    println(1, "c\rd");
    print(1, "e\r");
    print(1, "\nf\n\n");
    rbio_close(&h.io, 1);
    EXPECT_EQ(h.screen, "on screen\ra\nbc\rd\re\rf\n\n");
    ASSERT_EQ(open("KYBD:", RBIO_INPUT, 1), RB_OK);
    EXPECT_EQ(where(1).substr(0, 7), "E5 0 E5");
    h.keys = {'a', 'b', '\r', 'c'};
    EXPECT_EQ(line_input(1), "ab");
    EXPECT_EQ(input_chars(1, 1), "c");
    rbio_close(&h.io, 1);
    ASSERT_EQ(open("LPT1:", RBIO_OUTPUT, 1), RB_OK);
    EXPECT_EQ(where(1), "E5 0 E5 E5");
    println(1, "printed");
    rbio_close(&h.io, 1);
    EXPECT_EQ(h.printer, "printed\r\n");
    ASSERT_EQ(open("CONS:", RBIO_OUTPUT, 1), RB_OK);
    rb_long l;
    EXPECT_EQ(rbio_lof(&h.io, 1, &l), RB_ERR_BAD_FILE_MODE);
    println(1, "console");
    rbio_close(&h.io, 1);
    EXPECT_EQ(h.console, "console\r\n");
}

TEST_F(RbasicIo, SerialPort)
{
    ASSERT_EQ(open("COM1:9600,N,8,1,CS0,DS0,CD0,LF", RBIO_RANDOM, 1), RB_OK);
    EXPECT_EQ(where(1), "0 0 512 -1");
    EXPECT_EQ(h.com_options.speed, 9600u);
    EXPECT_EQ(h.com_options.parity, 'N');
    EXPECT_EQ(h.com_options.data, 8);
    EXPECT_EQ(h.com_options.stop, 1);
    EXPECT_TRUE(h.com_options.lf);
    // QBasic 1.1 ends a line with a carriage return on a serial port, and LF adds its line feed
    println(1, "AT");
    EXPECT_EQ(h.com_sent, "AT\r\n");
    h.com_in = {'O', 'K', '\r', '\n'};
    EXPECT_EQ(where(1), "4 0 508 0");
    EXPECT_EQ(line_input(1), "OK");
    rbio_close(&h.io, 1);
    ASSERT_EQ(open("COM1:9600,N,8,1,CS0,DS0,CD0,RS", RBIO_RANDOM, 1), RB_OK);
    h.com_sent.clear();
    println(1, "to serial");
    EXPECT_EQ(h.com_sent, "to serial\r");
    rbio_close(&h.io, 1);
}

TEST_F(RbasicIo, SerialOptionsAsQBasicChecksThem)
{
    struct
    {
        const char *options;
        int         err;
    } cases[] = {
        {                                      "9600,N,8,1",  0},
        {                                              "75",  0},
        {                                             "110",  0},
        {                                             "150",  0},
        {                                             "300",  0},
        {                                             "600",  0},
        {                                            "1200",  0},
        {                                            "1800",  0},
        {                                            "2400",  0},
        {                                            "4800",  0},
        {                                            "9600",  0},
        {                                           "19200",  0},
        {                                           "38400", 64},
        {                                               "0", 64},
        {                                              "50", 64},
        {                                             "100", 64},
        {                                              ",N",  0},
        {                                              ",E",  0},
        {                                              ",O",  0},
        {                                              ",S",  0},
        {                                              ",M",  0},
        {                                             ",PE", 64},
        {                                              ",X", 64},
        {                                              ",n",  0},
        {                                             ",,5",  0},
        {                                             ",,6",  0},
        {                                             ",,7",  0},
        {                                             ",,8", 64},
        {                                             ",,4", 64},
        {                                             ",,9", 64},
        {                                         ",,5,1.5", 64},
        {                                         ",,8,1.5", 64},
        {                                         ",,6,1.5", 64},
        {                                           ",,5,2",  0},
        {                                           ",,8,2", 64},
        {                                           ",,8,0", 64},
        {                                           ",,8,3", 64},
        {                                          ",,,,RS",  0},
        {                                          ",,,,CS",  0},
        {                                         ",,,,CS0",  0},
        {                                     ",,,,CS65535",  0},
        {                                     ",,,,CS65536", 64},
        {                                          ",,,,DS",  0},
        {                                      ",,,,DS1000",  0},
        {                                          ",,,,CD",  0},
        {                                         ",,,,CD5",  0},
        {                                          ",,,,LF",  0},
        {                                          ",,,,OP",  0},
        {                                         ",,,,OP0",  0},
        {                                       ",,,,OP100",  0},
        {                                         ",,,,RB0",  0},
        {                                         ",,,,RB1",  0},
        {                                     ",,,,RB32767",  0},
        {                                     ",,,,RB32768",  0},
        {                                         ",,,,TB0",  0},
        {                                     ",,,,TB40000",  0},
        {                                         ",,,,ASC",  0},
        {                                         ",,,,BIN",  0},
        {                                     ",,,,ASC,BIN", 64},
        {                                          ",,,,XX", 64},
        {                                       ",,,,RS,RS",  0},
        {                                        ",,,,CS-1", 64},
        {                                         ",,,,CSX", 64},
        {                                        ",,,,CS 5",  0},
        {                                      ",,,,  LF  ",  0},
        {                                         ",,,,,LF",  0},
        {                                  "9600,N,8,1,,LF",  0},
        {                                         "9600 ,N",  0},
        {                                        "1200,E,7",  0},
        {                                          "1200,E",  0},
        {                                       "1200,,7,2",  0},
        {"9600,N,8,1,RS,CS0,DS0,CD0,LF,OP0,RB512,TB512,ASC",  0},
        {                                      "9601,N,8,1", 64},
        {                              "9600,N,8,1,CD70000", 64},
    };

    for(auto &c : cases)
    {
        SCOPED_TRACE(c.options);
        rbio_com_options o;
        EXPECT_EQ(rbio_com_parse((const uint8_t *)c.options, strlen(c.options), &o), c.err);
    }
}
}  // namespace