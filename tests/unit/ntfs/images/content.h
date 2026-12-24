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
 * @file content.h
 * @brief What the NTFS test image holds, shared by the program that writes it and the tests that read it.
 *
 * Every file's data comes from ntfs_test_fill(), from its kind and size, so that the tests check every byte the
 * reader gives without keeping copies of the files.
 */

#ifndef DOS64_TESTS_NTFS_CONTENT_H
#define DOS64_TESTS_NTFS_CONTENT_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/** The kinds of data a test file holds. */
enum ntfs_test_kind
{
    NTFS_TEST_TEXT,   /**< Numbered lines of text, which compress well. */
    NTFS_TEST_RANDOM, /**< Bytes from a generator, repeated every 4 KiB: no compression unit of NTFS or WOF shrinks
                         them. */
    NTFS_TEST_SPARSE, /**< Text with runs of zeros, written as holes. */
};

/** The label, the serial number and the times of the image. */
#define NTFS_TEST_LABEL       "DOS64NTFS"
#define NTFS_TEST_TIME_CREATE 0x01d1a94a2ae38000ull /* 2016-05-08 16:53:38.268 UTC */
#define NTFS_TEST_TIME_WRITE  0x01d8bd97c7e5c000ull /* 2022-09-01 00:14:19.886 UTC */
#define NTFS_TEST_MANY        600                   /* The files in \MANY, MANY0000.TXT to MANY0599.TXT. */
#define NTFS_TEST_SPARSE_RUN  65536                 /* In sparse files, a hole follows every run of data. */

/** One file of the image. */
struct ntfs_test_file
{
    const char         *path; /**< Its path, with slashes. */
    enum ntfs_test_kind kind;
    uint32_t            size;
    uint32_t            wof; /**< 0, or the WOF format + 1: 1 XPRESS 4K, 2 LZX, 3 XPRESS 8K, 4 XPRESS 16K. */
};

/** The regular files of the image, besides those of \MANY. Directories are made as their paths need them. */
static const struct ntfs_test_file ntfs_test_files[] = {
    {                                          "README.TXT",   NTFS_TEST_TEXT,               300, 0},
    {                                           "empty.txt",   NTFS_TEST_TEXT,                 0, 0},
    {"A file with a rather long name, spaces and more.text",   NTFS_TEST_TEXT,              5000, 0},
    {                  "\xc3\x9c"
                  "n"
                  "\xc3\xaf"
                  "c"
                  "\xc3\xb6"
                  "d"
                  "\xc3\xa9"
                  " \xe6\x97\xa5\xe6\x9c\xac.txt",   NTFS_TEST_TEXT,              1234, 0     },
    {                                       "MixedCase.Txt",   NTFS_TEST_TEXT,               777, 0},
    {                                             "big.bin",   NTFS_TEST_TEXT,    1048576 + 1234, 0},
    {                                          "random.bin", NTFS_TEST_RANDOM,              8192, 0},
    {                                          "sparse.bin", NTFS_TEST_SPARSE,           1048576, 0},
    {                                           "frag1.bin",   NTFS_TEST_TEXT,            262144, 0},
    {                                           "frag2.bin",   NTFS_TEST_TEXT,            262144, 0},
    {                                         "streams.txt",   NTFS_TEST_TEXT,              4000, 0},
    {                                        "attrlist.txt",   NTFS_TEST_TEXT,              3000, 0},
    {                         "deep/er/and/deeper/leaf.txt",   NTFS_TEST_TEXT,               100, 0},
    {                                 "compressed/text.txt",   NTFS_TEST_TEXT,            200000, 0},
    {                               "compressed/random.bin", NTFS_TEST_RANDOM,             66000, 0},
    {                               "compressed/sparse.bin", NTFS_TEST_SPARSE, 6 * 65536 + 30000, 0},
    {                                "compressed/small.txt",   NTFS_TEST_TEXT,               200, 0},
    {                                    "wof/xpress4k.txt",   NTFS_TEST_TEXT,             40000, 1},
    {                                         "wof/lzx.txt",   NTFS_TEST_TEXT,             40000, 2},
    {                                    "wof/xpress8k.txt",   NTFS_TEST_TEXT,             40000, 3},
    {                                   "wof/xpress16k.txt",   NTFS_TEST_TEXT,             40000, 4},
    {                                       "wof/mixed.bin", NTFS_TEST_RANDOM,             12000, 1},
    {                                       "wof/small.txt",   NTFS_TEST_TEXT,              3000, 2},
};

/** The name of the file of \MANY numbered @p i. */
static inline void ntfs_test_many_name(unsigned i, char *name, size_t size) { snprintf(name, size, "MANY%04u.TXT", i); }

/** The data of a file of @p kind, @p seed telling files apart, from @p offset. */
static inline void ntfs_test_fill(enum ntfs_test_kind kind, uint32_t seed, uint64_t offset, uint8_t *buffer,
                                  size_t length)
{
    for(size_t i = 0; i < length; i++)
    {
        uint64_t pos = offset + i;
        if(kind == NTFS_TEST_RANDOM)
        {
            uint64_t x = (pos % 4096 / 8 + 1) * 0x9e3779b97f4a7c15ull ^ seed;
            x ^= x >> 31;
            x *= 0xbf58476d1ce4e5b9ull;
            x ^= x >> 29;
            buffer[i] = (uint8_t)(x >> (8 * (pos % 8)));
            continue;
        }
        if(kind == NTFS_TEST_SPARSE && (pos / NTFS_TEST_SPARSE_RUN) % 2 == 1)
        {
            buffer[i] = 0;
            continue;
        }
        /* Lines of 32 bytes: "s0000 L0000000000 of this file.\n". */
        uint64_t line = pos / 32;
        char     text[33];
        snprintf(text, sizeof(text), "s%04u L%010llu of this file.\n", (unsigned)(seed % 10000),
                 (unsigned long long)line);
        buffer[i] = (uint8_t)text[pos % 32];
    }
}

#endif