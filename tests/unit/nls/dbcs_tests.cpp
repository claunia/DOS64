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
 * @file dbcs_tests.cpp
 * @brief Unit tests for the double-byte code pages in lib/nls and DOS64's DBCS.SYS.
 */

#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <nls/codepage.h>
#include <nls/console.h>

namespace
{
const std::vector<uint8_t> &dbcs_file()
{
    static const std::vector<uint8_t> file = []
    {
        std::ifstream in(DOS64_DBCS_SYS, std::ios::binary);

        return std::vector<uint8_t>(std::istreambuf_iterator<char>(in), {});
    }();

    return file;
}

nls_dbcs find(uint16_t codepage)
{
    nls_dbcs dbcs{};

    EXPECT_TRUE(nls_dbcs_find(dbcs_file().data(), dbcs_file().size(), codepage, &dbcs)) << codepage;

    return dbcs;
}

/** Decodes a whole text in a code page to Unicode. */
std::u32string decode(uint16_t number, const nls_dbcs *dbcs, const std::string &text)
{
    const nls_codepage *codepage = nls_codepage_find(number);
    std::u32string      out;
    size_t              at = 0;

    while(at < text.size())
    {
        uint32_t c;
        size_t   used = nls_codepage_decode(codepage, dbcs, text.data() + at, text.size() - at, &c);

        if(!used) break;

        out += (char32_t)c;
        at += used;
    }

    return out;
}

/** Encodes Unicode text in a code page; stops at the first character it lacks. */
std::string encode(uint16_t number, const nls_dbcs *dbcs, const std::u32string &text)
{
    const nls_codepage *codepage = nls_codepage_find(number);
    std::string         out;

    for(char32_t c : text)
    {
        char   bytes[2];
        size_t n = nls_codepage_encode(codepage, dbcs, c, bytes);

        if(!n) break;

        out.append(bytes, n);
    }

    return out;
}
}  // namespace

TEST(Dbcs, LeadBytes)
{
    const nls_codepage *cp932 = nls_codepage_find(932), *cp437 = nls_codepage_find(437);

    ASSERT_NE(cp932, nullptr);
    EXPECT_TRUE(nls_codepage_is_dbcs(cp932));
    EXPECT_FALSE(nls_codepage_is_dbcs(cp437));

    EXPECT_TRUE(nls_is_lead_byte(cp932, 0x81));
    EXPECT_TRUE(nls_is_lead_byte(cp932, 0xE0));
    EXPECT_FALSE(nls_is_lead_byte(cp932, 0xB1));  // Half-width katakana a, a byte of its own
    EXPECT_FALSE(nls_is_lead_byte(cp932, 'A'));
    EXPECT_FALSE(nls_is_lead_byte(cp437, 0x81));

    for(uint16_t number : {936, 949, 950})
    {
        ASSERT_NE(nls_codepage_find(number), nullptr) << number;
        EXPECT_TRUE(nls_is_lead_byte(nls_codepage_find(number), 0x81)) << number;
        EXPECT_TRUE(nls_is_lead_byte(nls_codepage_find(number), 0xFE)) << number;
        EXPECT_FALSE(nls_is_lead_byte(nls_codepage_find(number), 0x80)) << number;
    }

    // Single bytes still convert as before; lead bytes alone are not characters.
    EXPECT_EQ(nls_byte_to_unicode(cp932, 0xB1), 0xFF71u);
    EXPECT_EQ(nls_byte_to_unicode(cp932, 0x88), (uint32_t)NLS_REPLACEMENT_CHARACTER);

    uint8_t byte;

    EXPECT_TRUE(nls_unicode_to_byte(cp932, 0xFF71, &byte));
    EXPECT_EQ(byte, 0xB1);
}

TEST(Dbcs, LeadByteTables)
{
    uint8_t table[NLS_DBCS_TABLE_SIZE];

    // Code page 932: 81h-9Fh and E0h-FCh, the length counting the 0, 0 at the end as MS-DOS's did.
    ASSERT_EQ(nls_codepage_dbcs_table(nls_codepage_find(932), table, sizeof(table)), 8u);
    EXPECT_EQ(std::memcmp(table, "\x06\x00\x81\x9F\xE0\xFC\x00\x00", 8), 0);

    ASSERT_EQ(nls_codepage_dbcs_table(nls_codepage_find(949), table, sizeof(table)), 6u);
    EXPECT_EQ(std::memcmp(table, "\x04\x00\x81\xFE\x00\x00", 6), 0);

    ASSERT_EQ(nls_codepage_dbcs_table(nls_codepage_find(437), table, sizeof(table)), 4u);
    EXPECT_EQ(std::memcmp(table, "\x02\x00\x00\x00", 4), 0);

    EXPECT_EQ(nls_codepage_dbcs_table(nls_codepage_find(932), table, 6), 0u);
}

TEST(Dbcs, File)
{
    ASSERT_FALSE(dbcs_file().empty());

    nls_dbcs dbcs{};

    EXPECT_FALSE(nls_dbcs_find(dbcs_file().data(), dbcs_file().size(), 437, &dbcs));
    EXPECT_FALSE(nls_dbcs_find(dbcs_file().data(), 20, 932, &dbcs));

    std::vector<uint8_t> damaged = dbcs_file();

    damaged[0] = 'X';
    EXPECT_FALSE(nls_dbcs_find(damaged.data(), damaged.size(), 932, &dbcs));

    for(uint16_t number : {932, 936, 949, 950})
    {
        nls_dbcs found = find(number);

        EXPECT_EQ(found.codepage, number);
        EXPECT_GT(found.from_count, 9000u) << number;
    }
}

TEST(Dbcs, Conversions)
{
    nls_dbcs cp932 = find(932), cp936 = find(936), cp949 = find(949), cp950 = find(950);

    // Japanese, with a half-width katakana of one byte among characters of two.
    EXPECT_EQ(decode(932, &cp932, "\x93\xFA\x96\x7B\x8C\xEA\xB1"), U"日本語ｱ");
    EXPECT_EQ(encode(932, &cp932, U"日本語ｱA"), "\x93\xFA\x96\x7B\x8C\xEA\xB1"
                                                "A");

    EXPECT_EQ(decode(936, &cp936, "\xD6\xD0\xCE\xC4"), U"中文");
    EXPECT_EQ(encode(936, &cp936, U"中文"), "\xD6\xD0\xCE\xC4");
    EXPECT_EQ(decode(949, &cp949, "\xC7\xD1\xB1\xB9\xBE\xEE"), U"한국어");
    EXPECT_EQ(encode(949, &cp949, U"한국어"), "\xC7\xD1\xB1\xB9\xBE\xEE");
    EXPECT_EQ(decode(950, &cp950, "\xA4\xA4\xA4\xE5"), U"中文");
    EXPECT_EQ(encode(950, &cp950, U"中文"), "\xA4\xA4\xA4\xE5");

    // A lead byte at the end, or before a 0, is U+FFFD on its own; without the pairs, a pair is U+FFFD.
    EXPECT_EQ(decode(932, &cp932, "A\x93"), U"A�");
    EXPECT_EQ(decode(932, &cp932, std::string("\x93\0B", 3)), std::u32string(U"\uFFFD\0B", 3));
    EXPECT_EQ(decode(932, nullptr, "\x93\xFA"), U"�");
    EXPECT_EQ(decode(932, &cp936, "\x93\xFA"), U"�") << "pairs of another code page";
    EXPECT_EQ(encode(932, nullptr, U"日"), "");
    EXPECT_EQ(encode(437, &cp932, U"日"), "");

    // A double-byte code page spells the names its pairs hold, and not those of another script.
    EXPECT_TRUE(nls_codepage_spells_utf8(nls_codepage_find(932), &cp932, "\xE6\x97\xA5\xE6\x9C\xAC.txt", 10));
    EXPECT_FALSE(nls_codepage_spells_utf8(nls_codepage_find(932), &cp932, "\xEA\xB0\x80", 3));  // 가
    EXPECT_FALSE(nls_codepage_spells_utf8(nls_codepage_find(932), nullptr, "\xE6\x97\xA5", 3)) << "without its pairs";

    // Every pair of each code page comes back to itself, and every character back to its pair.
    for(nls_dbcs *dbcs : {&cp932, &cp936, &cp949, &cp950})
    {
        unsigned checked = 0;

        for(unsigned lead = dbcs->lead_first; lead <= dbcs->lead_last; lead++)
            for(unsigned trail = dbcs->trail_first; trail <= dbcs->trail_last; trail++)
            {
                uint32_t c = nls_dbcs_to_unicode(dbcs, (uint8_t)lead, (uint8_t)trail);
                uint16_t code;

                if(c == NLS_REPLACEMENT_CHARACTER) continue;

                ASSERT_TRUE(nls_dbcs_from_unicode(dbcs, c, &code)) << dbcs->codepage << " " << lead << " " << trail;
                EXPECT_EQ(nls_dbcs_to_unicode(dbcs, (uint8_t)(code >> 8), (uint8_t)code), c);
                checked++;
            }

        EXPECT_GT(checked, 9000u) << dbcs->codepage;
    }
}

namespace
{
/** What the console shows of UTF-8 written in parts, the rest kept between them shown at the end. */
std::string shown(uint16_t number, const nls_dbcs *dbcs, std::initializer_list<std::string> writes)
{
    const nls_codepage *codepage = nls_codepage_find(number);
    nls_utf8_stream     stream   = {};
    std::string         out;

    for(const std::string &text : writes)
    {
        uint8_t bytes[64];
        size_t  n = nls_console_encode(codepage, dbcs, &stream, text.data(), text.size(), bytes);

        out.append((const char *)bytes, n);
    }

    uint8_t rest[sizeof(stream.bytes)];
    size_t  n = nls_console_flush(codepage, dbcs, &stream, rest);

    return out + std::string((const char *)rest, n);
}
}  // namespace

TEST(Dbcs, ConsoleShowsPairs)
{
    nls_dbcs cp932 = find(932), cp936 = find(936), cp949 = find(949), cp950 = find(950);

    // UTF-8 becomes the pairs, a half-width katakana its byte.
    EXPECT_EQ(shown(932, &cp932, {"日本語ｱA"}), "\x93\xFA\x96\x7B\x8C\xEA\xB1"
                                                "A");
    EXPECT_EQ(shown(936, &cp936, {"中文"}), "\xD6\xD0\xCE\xC4");
    EXPECT_EQ(shown(949, &cp949, {"한국어"}), "\xC7\xD1\xB1\xB9\xBE\xEE");
    EXPECT_EQ(shown(950, &cp950, {"中文"}), "\xA4\xA4\xA4\xE5");

    // Cut between writes, as UTF-8 or as a pair.
    EXPECT_EQ(shown(932, &cp932, {"\xE6\x97", "\xA5"}), "\x93\xFA");
    EXPECT_EQ(shown(932, &cp932,
                    {"\x93", "\xFA"
                             "A"}),
              "\x93\xFA"
              "A");

    // Code page text stays as it is, its trail bytes never read as UTF-8 or ASCII: 表 is 0x95 0x5C in 932.
    EXPECT_EQ(shown(932, &cp932, {"\x95\x5C\x93\xFA"}), "\x95\x5C\x93\xFA");
    EXPECT_EQ(shown(936, &cp936, {"\xD6\xD0\xCE\xC4"}), "\xD6\xD0\xCE\xC4");

    // A write that is not UTF-8 throughout is code page text: ﾅ then も (C5 82 E0) would read as UTF-8 ł alone, and
    // GBK's 说 (CB B5) is UTF-8 too.
    EXPECT_EQ(shown(932, &cp932, {"\xB6\xC5\x82\xE0OK"}), "\xB6\xC5\x82\xE0OK");
    EXPECT_EQ(shown(936, &cp936, {"\xCB\xB5\xD6\xD0"}), "\xCB\xB5\xD6\xD0");
    EXPECT_EQ(shown(932, &cp932, {"\x93\xFA\x93", "\xFA"}), "\x93\xFA\x93\xFA") << "a pair cut between writes";
    EXPECT_EQ(shown(932, &cp932, {"A\x93\xFA"}), "A\x93\xFA") << "its trail byte is a lead byte, not kept";

    // A lead byte before a byte that cannot follow it, or at the very end, is shown alone.
    EXPECT_EQ(shown(932, &cp932, {"\x93\r\n"}), "\x93\r\n");
    EXPECT_EQ(shown(932, &cp932, {"A\x93"}), "A\x93");

    // Box drawing keeps one cell; characters the code page lacks get one too.
    EXPECT_EQ(shown(932, &cp932, {"\xE2\x94\x80"}), "-");
    EXPECT_EQ(shown(932, &cp932, {"한"}), "?");
    EXPECT_EQ(shown(932, nullptr, {"日"}), "?");
}

TEST(Dbcs, ConsoleTypedPairs)
{
    nls_dbcs            cp932    = find(932);
    const nls_codepage *codepage = nls_codepage_find(932);
    char                out[4];

    ASSERT_EQ(nls_console_decode_pair(codepage, &cp932, 0x93, 0xFA, out), 3u);
    EXPECT_EQ(std::string(out, 3), "日");
    ASSERT_EQ(nls_console_decode_pair(codepage, nullptr, 0x93, 0xFA, out), 1u);
    EXPECT_EQ(out[0], '?');
    ASSERT_EQ(nls_console_decode(codepage, 0xB1, out), 3u);
    EXPECT_EQ(std::string(out, 3), "ｱ");
}

TEST(Dbcs, RegisteredPairs)
{
    nls_dbcs            cp932    = find(932);
    const nls_codepage *codepage = nls_codepage_find(932);
    char                out[16];

    EXPECT_EQ(nls_dbcs_registered(932), nullptr);
    EXPECT_EQ(decode(932, nullptr, "\x93\xFA"), U"�");

    // Registered, the pairs are used when none are given.
    nls_dbcs_register(932, &cp932);
    EXPECT_EQ(nls_dbcs_registered(932), &cp932);
    EXPECT_EQ(decode(932, nullptr, "\x93\xFA"), U"日");
    EXPECT_EQ(encode(932, nullptr, U"日"), "\x93\xFA");

    EXPECT_EQ(nls_codepage_to_utf8(codepage,
                                   "\x93\xFA\x96\x7B"
                                   "A\xB1",
                                   6, out, sizeof(out)),
              10u);
    EXPECT_STREQ(out, "日本Aｱ");
    EXPECT_EQ(nls_codepage_to_utf8(codepage, "\x93\xFA\x96\x7B", 4, out, 5), 3u) << "stops before what does not fit";
    EXPECT_STREQ(out, "日");
    EXPECT_EQ(nls_codepage_to_utf8(codepage, "A\0B", 3, out, sizeof(out)), 1u) << "a 0 byte ends the text";

    nls_dbcs_register(932, nullptr);
    EXPECT_EQ(nls_dbcs_registered(932), nullptr);
    EXPECT_EQ(nls_dbcs_registered(437), nullptr);
}