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
 * @file format_tests.cpp
 * @brief Tests of CONTROL.nnn's reading and writing, in MS-DOS's format and DOS64's (apps/backup/format.c).
 */

extern "C"
{
#include "format.h"
}

#include <gtest/gtest.h>
#include <cstring>
#include <string>
#include <vector>

namespace
{
bk_file file(const char *directory, const char *name, const char *short_name, uint64_t size, uint64_t offset)
{
    bk_file f = {};

    std::strcpy(f.directory, directory);
    std::strcpy(f.name, name);
    std::strcpy(f.short_name, short_name);
    f.flags      = BK_LAST_PART | BK_COMPLETE;
    f.size       = size;
    f.part       = 1;
    f.offset     = offset;
    f.part_size  = size;
    f.attributes = 0x20;
    f.time       = 0x6000;
    f.date       = 0x5B92;
    return f;
}

std::vector<bk_file> read(const bk_control &c, bk_header *header, bool *ok)
{
    std::vector<bk_file> files;

    *ok = bk_control_read(
        c.data, c.length, header,
        [](void *context, const bk_file *f)
        {
            static_cast<std::vector<bk_file> *>(context)->push_back(*f);
            return true;
        },
        &files);
    return files;
}
}  // namespace

TEST(BackupFormat, HeadersOfBothFormats)
{
    uint8_t   h[BK_HEADER];
    bk_header header;

    bk_write_header(h, BK_MSDOS, 3, true);
    ASSERT_TRUE(bk_read_header(h, sizeof(h), &header));
    EXPECT_EQ(header.format, BK_MSDOS);
    EXPECT_EQ(header.sequence, 3);
    EXPECT_TRUE(header.last);
    EXPECT_EQ(std::memcmp(h + 1, "BACKUP  ", 8), 0);

    bk_write_header(h, BK_DOS64, 1, false);
    ASSERT_TRUE(bk_read_header(h, sizeof(h), &header));
    EXPECT_EQ(header.format, BK_DOS64);
    EXPECT_FALSE(header.last);

    h[1] = 'X';
    EXPECT_FALSE(bk_read_header(h, sizeof(h), &header));
}

TEST(BackupFormat, Dos64RoundTripWithLongNamesAndLargeFiles)
{
    bk_control c;

    ASSERT_TRUE(bk_control_start(&c, BK_DOS64, 1));
    bk_file a = file("", "A long name.txt", "ALONGN~1.TXT", 10, 0);
    bk_file b = file("DOCS\\Old letters", "Letter to Ana.doc", "LETTER~1.DOC", 5ull << 30, 10);
    bk_file d = file("DOCS\\Old letters", "x.txt", "X.TXT", 3, 10 + (5ull << 30));

    ASSERT_TRUE(bk_control_add(&c, &a));
    ASSERT_TRUE(bk_control_add(&c, &b));
    ASSERT_TRUE(bk_control_add(&c, &d));
    bk_control_finish(&c, true);

    bk_header header;
    bool      ok;
    auto      files = read(c, &header, &ok);

    ASSERT_TRUE(ok);
    EXPECT_EQ(header.format, BK_DOS64);
    EXPECT_TRUE(header.last);
    ASSERT_EQ(files.size(), 3u);
    EXPECT_STREQ(files[0].directory, "");
    EXPECT_STREQ(files[0].name, "A long name.txt");
    EXPECT_STREQ(files[1].directory, "DOCS\\Old letters");
    EXPECT_STREQ(files[1].name, "Letter to Ana.doc");
    EXPECT_STREQ(files[1].short_name, "LETTER~1.DOC");
    EXPECT_EQ(files[1].size, 5ull << 30);
    EXPECT_EQ(files[2].offset, 10 + (5ull << 30));
    EXPECT_EQ(files[2].date, 0x5B92);
    bk_control_free(&c);
}

TEST(BackupFormat, MsdosRoundTripAndItsLimits)
{
    bk_control c;

    ASSERT_TRUE(bk_control_start(&c, BK_MSDOS, 2));
    bk_file a = file("", "AUTOEXEC.BAT", "AUTOEXEC.BAT", 100, 0);
    bk_file b = file("DOS", "MEM.EXE", "MEM.EXE", 3000, 100);

    ASSERT_TRUE(bk_control_add(&c, &a));
    ASSERT_TRUE(bk_control_add(&c, &b));

    // What MS-DOS's format cannot hold.
    bk_file big = file("DOS", "BIG.DAT", "BIG.DAT", 5ull << 30, 0);
    EXPECT_FALSE(bk_control_add(&c, &big));

    bk_control_finish(&c, false);
    EXPECT_EQ(c.length, (size_t)BK_HEADER + 70 + 34 + 70 + 34);

    bk_header header;
    bool      ok;
    auto      files = read(c, &header, &ok);

    ASSERT_TRUE(ok);
    EXPECT_EQ(header.sequence, 2);
    EXPECT_FALSE(header.last);
    ASSERT_EQ(files.size(), 2u);
    EXPECT_STREQ(files[1].directory, "DOS");
    EXPECT_STREQ(files[1].name, "MEM.EXE");
    EXPECT_EQ(files[1].offset, 100u);
    bk_control_free(&c);
}

TEST(BackupFormat, ReadsMsdosBlocksAsTheirLayoutSays)
{
    // A CONTROL.001 put together from the layout itself, not by the writer: one directory, one split file's part.
    std::vector<uint8_t> f(139 + 70 + 34, 0);

    f[0] = 139;
    std::memcpy(&f[1], "BACKUP  ", 8);
    f[9]   = 1;
    f[138] = 0xFF;

    size_t d = 139;
    f[d]     = 70;
    std::memcpy(&f[d + 1], "WORK\\SUB", 8);
    f[d + 64] = 1;                     // One file.
    std::memset(&f[d + 66], 0xFF, 4);  // The last directory.

    size_t e = d + 70;
    f[e]     = 34;
    std::memcpy(&f[e + 1], "REPORT.TXT", 10);
    f[e + 13] = BK_COMPLETE;                               // Not its last part.
    f[e + 14] = 0x00, f[e + 15] = 0x00, f[e + 16] = 0x02;  // 128 KiB in all.
    f[e + 18] = 1;                                         // Part 1.
    f[e + 20] = 0x10;                                      // At 16 in BACKUP.001.
    f[e + 24] = 0x00, f[e + 25] = 0x80;                    // 32 KiB of it here.
    f[e + 28] = 0x20;

    std::vector<bk_file> files;
    bk_header            header;

    ASSERT_TRUE(bk_control_read(
        f.data(), f.size(), &header,
        [](void *context, const bk_file *file)
        {
            static_cast<std::vector<bk_file> *>(context)->push_back(*file);
            return true;
        },
        &files));
    ASSERT_EQ(files.size(), 1u);
    EXPECT_STREQ(files[0].directory, "WORK\\SUB");
    EXPECT_STREQ(files[0].name, "REPORT.TXT");
    EXPECT_EQ(files[0].flags, BK_COMPLETE);
    EXPECT_EQ(files[0].size, 128u * 1024);
    EXPECT_EQ(files[0].offset, 16u);
    EXPECT_EQ(files[0].part_size, 32u * 1024);
    EXPECT_EQ(files[0].attributes, 0x20);
}

TEST(BackupFormat, RejectsADamagedFile)
{
    bk_control c;

    ASSERT_TRUE(bk_control_start(&c, BK_DOS64, 1));
    bk_file a = file("X", "a", "A", 1, 0);
    ASSERT_TRUE(bk_control_add(&c, &a));
    bk_control_finish(&c, true);

    bk_header header;
    bool      ok;

    c.length -= 3;  // Cut short.
    read(c, &header, &ok);
    EXPECT_FALSE(ok);
    bk_control_free(&c);
}