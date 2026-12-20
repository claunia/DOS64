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
 * @file wire_tests.cpp
 * @brief Tests of FILELINK's payloads: DR DOS 6's, read as they came on the cable, and DOS64's, laid out the same.
 */

#include <cstring>
#include <vector>

#include <gtest/gtest.h>

#include "wire.h"

namespace
{
// DR DOS 6's FILELINK DIR: its request for *.*, and the slave's entry for C:\T\R.TXT, with what their stacks held
// after the strings.
const std::vector<uint8_t> dir_request = {
    0x2a, 0x2e, 0x2a, 0x00, 0xe8, 0x46, 0x05, 0xcd, 0x45, 0xd5, 0xfe, 0x0d, 0xb5, 0xcd, 0xa2, 0x0c, 0x0d, 0x61, 0x12,
    0x40, 0xc5, 0xc7, 0x06, 0x81, 0x00, 0xb8, 0x24, 0x84, 0xf1, 0xb6, 0x57, 0xcc, 0x61, 0x23, 0x63, 0x62, 0xbd, 0x40,
    0xc4, 0x0f, 0x35, 0x40, 0x78, 0xfe, 0x5a, 0xfe, 0x16, 0x0e, 0x50, 0x51, 0x76, 0xfe, 0x16, 0x0e, 0x01, 0x00, 0x20,
    0x00, 0xff, 0x7f, 0x2c, 0x0e, 0x22, 0x01, 0xb5, 0x01, 0xff, 0xff, 0x05, 0x00, 0xff, 0xff, 0x00, 0x00, 0x00, 0x00,
    0x52, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x32, 0x80, 0xda, 0x00, 0x00, 0xb6, 0xf9, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x7b, 0x81, 0x00, 0x00, 0x80, 0xda, 0x00, 0x00, 0x18, 0xfa, 0x00, 0x00, 0x40, 0x00, 0x2c, 0x0e,
    0xb2, 0xfe, 0xda, 0x07, 0x00, 0xf0, 0x2c, 0x0e, 0x4c, 0x00, 0x00, 0x00, 0xa7, 0x04, 0x0f, 0x00, 0x00, 0x00, 0x00};

const std::vector<uint8_t> dir_entry = {
    0x03, 0x3f, 0x3f, 0x3f, 0x3f, 0x3f, 0x3f, 0x3f, 0x3f, 0x3f, 0x3f, 0x3f, 0x10, 0x02, 0x00, 0x7a, 0x04, 0x00, 0x00,
    0x00, 0x00, 0x22, 0x54, 0x05, 0x94, 0x5d, 0xca, 0x01, 0x00, 0x00, 0x52, 0x2e, 0x54, 0x58, 0x54, 0x00, 0x20, 0x20,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x63, 0x3a, 0x5c, 0x74, 0x00, 0x52, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x02, 0x32, 0x80, 0xda, 0x00, 0x00, 0x2c, 0x0e, 0x22, 0x01, 0x00, 0x06, 0x04, 0x00, 0x08, 0x00, 0xff, 0x00,
    0x02, 0x00, 0x85, 0x00, 0x7a, 0xfe, 0x2c, 0x0e, 0x2c, 0x0e, 0xe4, 0x49, 0xda, 0x07, 0x2c, 0x0e, 0xff, 0x00, 0x04,
    0x00, 0x43, 0x2e, 0x13, 0x2a, 0xda, 0x07, 0x86, 0x72, 0x07, 0x00, 0xa0, 0x00, 0xda, 0x00, 0x2c, 0x0e, 0xff};
}  // namespace

TEST(FilelinkWire, ReadsDrDosPayloads)
{
    fl_request request;

    ASSERT_EQ(dir_request.size(), (size_t)FL_REQUEST_SIZE);
    fl_get_request(dir_request.data(), dir_request.size(), &request);
    EXPECT_STREQ(request.path, "*.*");
    EXPECT_EQ(request.switches, 0);
    EXPECT_EQ(request.date, 0);

    fl_entry entry;

    ASSERT_EQ(dir_entry.size(), (size_t)FL_ENTRY_SIZE);
    fl_get_entry(dir_entry.data(), dir_entry.size(), &entry);
    EXPECT_EQ(entry.attributes, 0x22);
    EXPECT_EQ(entry.time, 0x0554);  // 12:42a
    EXPECT_EQ(entry.date, 0x5D94);  // 12-20-26
    EXPECT_EQ(entry.size, 458u);
    EXPECT_STREQ(entry.name, "R.TXT");
    EXPECT_STREQ(entry.directory, "c:\\t");
}

TEST(FilelinkWire, LaysOutAsDrDos)
{
    fl_entry entry = {};
    uint8_t  out[FL_ENTRY_SIZE];

    entry.attributes = 0x22;
    entry.time       = 0x0554;
    entry.date       = 0x5D94;
    entry.size       = 458;
    std::strcpy(entry.name, "R.TXT");
    std::strcpy(entry.directory, "c:\\t");
    fl_put_entry(&entry, out);

    // DR DOS's bytes where it puts something; zeros for what was on its stack.
    for(size_t i = 0; i < FL_ENTRY_SIZE; i++)
    {
        bool meaningful = (i >= 0x15 && i < 0x24) || (i >= 0x2D && i < 0x32);

        EXPECT_EQ(out[i], meaningful ? dir_entry[i] : 0) << "at " << i;
    }

    fl_request request = {};
    uint8_t    raw[FL_REQUEST_SIZE];

    std::strcpy(request.path, "A:*.DOC");
    request.switches = FL_SWITCH_S | FL_SWITCH_M;
    request.date     = 0x1421;
    fl_put_request(&request, raw);
    EXPECT_EQ(std::memcmp(raw, "A:*.DOC\0\0", 9), 0);
    EXPECT_EQ(raw[0x81], 0x90);
    EXPECT_EQ(raw[0x82], 0x00);
    EXPECT_EQ(raw[0x83], 0x21);
    EXPECT_EQ(raw[0x84], 0x14);
}

TEST(FilelinkWire, PathsAndErrors)
{
    fl_path path = {2, "c:\\t", "*.*"}, back;
    uint8_t raw[FL_PATH_SIZE];

    fl_put_path(&path, raw);
    EXPECT_EQ(raw[0], 2);
    EXPECT_EQ(std::memcmp(raw + 2, "c:\\t", 5), 0);
    EXPECT_EQ(std::memcmp(raw + 0x46, "*.*", 4), 0);
    fl_get_path(raw, sizeof(raw), &back);
    EXPECT_EQ(back.number, 2);
    EXPECT_STREQ(back.path, "c:\\t");
    EXPECT_STREQ(back.name, "*.*");

    fl_error error = {FL_ERROR_FILE, -5, FL_MESSAGE_SYSTEM, "C:\\T\\R.TXT"}, again;
    uint8_t  bytes[FL_ERROR_SIZE];

    fl_put_error(&error, bytes);
    EXPECT_EQ(bytes[2], 0xFB);
    EXPECT_EQ(bytes[3], 0xFF);
    EXPECT_EQ(bytes[4], FL_MESSAGE_SYSTEM);
    fl_get_error(bytes, sizeof(bytes), &again);
    EXPECT_EQ(again.code, -5);
    EXPECT_STREQ(again.name, "C:\\T\\R.TXT");

    // A string that fills its field is cut to leave its NUL; a short payload reads as zeros.
    std::memset(path.name, 'N', sizeof(path.name) - 1);
    path.name[sizeof(path.name) - 1] = '\0';
    fl_put_path(&path, raw);
    EXPECT_EQ(raw[FL_PATH_SIZE - 1], 0);
    fl_get_path(raw, 10, &back);
    EXPECT_STREQ(back.name, "");
}

TEST(FilelinkWire, Hello)
{
    fl_hello mine = {FL_VERSION, 0x12345678}, back = {};
    uint8_t  raw[FL_HELLO_SIZE];

    fl_put_hello(&mine, raw);
    EXPECT_EQ(std::memcmp(raw, "DOS64\0\x01\x00\x78\x56\x34\x12", FL_HELLO_SIZE), 0);
    ASSERT_TRUE(fl_get_hello(raw, sizeof(raw), &back));
    EXPECT_EQ(back.version, FL_VERSION);
    EXPECT_EQ(back.features, 0x12345678u);

    // DR DOS's answer, an error, is not one; nor is a short one.
    EXPECT_FALSE(fl_get_hello(dir_request.data(), dir_request.size(), &back));
    EXPECT_FALSE(fl_get_hello(raw, FL_HELLO_SIZE - 1, &back));
}