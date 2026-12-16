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
 * @file country_tests.cpp
 * @brief Unit tests for the country data and formats in lib/nls.
 */

#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <nls/country.h>

namespace
{
std::vector<uint8_t> country_file()
{
    std::ifstream in(DOS64_COUNTRY_SYS, std::ios::binary);

    return std::vector<uint8_t>(std::istreambuf_iterator<char>(in), {});
}

nls_country find(uint16_t code, uint16_t codepage)
{
    static const std::vector<uint8_t> file = country_file();
    nls_country                       country{};

    EXPECT_EQ(nls_country_find(file.data(), file.size(), code, codepage, &country), NLS_COUNTRY_OK)
        << code << " " << codepage;

    return country;
}

std::string date(const nls_country &c, bool four)
{
    char out[32];

    nls_format_date(&c.info, 2026, 12, 6, four, out, sizeof(out));
    return out;
}

std::string time(const nls_country &c, int seconds, int hundredths)
{
    char out[32];

    nls_format_time(&c.info, 17, 5, seconds, hundredths, out, sizeof(out));
    return out;
}
}  // namespace

TEST(Country, FileHasTheMsDosCountries)
{
    std::vector<uint8_t> file = country_file();

    ASSERT_FALSE(file.empty());

    for(uint16_t code :
        {1, 2, 3, 7, 31, 32, 33, 34, 36, 38, 39, 41, 42, 44, 45, 46, 47, 48, 49, 55, 61, 81, 90, 351, 358})
    {
        nls_country c{};

        EXPECT_EQ(nls_country_find(file.data(), file.size(), code, 0, &c), NLS_COUNTRY_OK) << code;
        EXPECT_EQ(c.country, code);
    }

    nls_country c{};

    EXPECT_EQ(nls_country_find(file.data(), file.size(), 999, 0, &c), NLS_COUNTRY_NO_COUNTRY);
    EXPECT_EQ(nls_country_find(file.data(), file.size(), 49, 866, &c), NLS_COUNTRY_NO_CODEPAGE);
    EXPECT_EQ(nls_country_find(file.data(), 10, 49, 0, &c), NLS_COUNTRY_BAD_FILE);
}

TEST(Country, PreferredCodePageComesFirst)
{
    std::vector<uint8_t> file = country_file();
    uint16_t             pages[8];

    ASSERT_EQ(nls_country_codepages(file.data(), file.size(), 49, pages, 8), 3u);
    EXPECT_EQ(pages[0], 850);
    EXPECT_EQ(pages[1], 858);
    EXPECT_EQ(pages[2], 437);

    EXPECT_EQ(find(49, 0).codepage, 850);
    EXPECT_EQ(find(1, 0).codepage, 437);
    EXPECT_EQ(find(7, 0).codepage, 866);
}

TEST(Country, Formats)
{
    nls_country us = find(1, 437), de = find(49, 850), se = find(46, 850), ch = find(41, 850);

    EXPECT_EQ(date(us, true), "12-06-2026");
    EXPECT_EQ(date(us, false), "12-06-26");
    EXPECT_EQ(date(de, true), "06.12.2026");
    EXPECT_EQ(date(se, true), "2026-12-06");

    EXPECT_EQ(time(us, -1, -1), " 5:05p");
    EXPECT_EQ(time(us, 9, 50), " 5:05:09.50p");
    EXPECT_EQ(time(de, 9, -1), "17:05:09");
    EXPECT_EQ(time(ch, 9, -1), "17,05,09");

    char out[32];

    nls_format_number(&us.info, 1234567, out, sizeof(out));
    EXPECT_STREQ(out, "1,234,567");
    nls_format_number(&de.info, 1234567, out, sizeof(out));
    EXPECT_STREQ(out, "1.234.567");
    nls_format_number(&de.info, 999, out, sizeof(out));
    EXPECT_STREQ(out, "999");

    nls_date_pattern(&de.info, out, sizeof(out));
    EXPECT_STREQ(out, "dd.mm.yy");
    nls_date_pattern(&us.info, out, sizeof(out));
    EXPECT_STREQ(out, "mm-dd-yy");
    nls_time_pattern(&ch.info, out, sizeof(out));
    EXPECT_STREQ(out, "hh,mm,ss");

    EXPECT_STREQ(find(49, 858).info.currency, "\xD5");  // The euro sign of code page 858
    EXPECT_STREQ(de.info.currency, "EUR");
    EXPECT_STREQ(find(44, 437).info.currency, "\x9C");  // The pound sign
}

TEST(Country, ParsesDatesInTheCountrysOrder)
{
    nls_country us = find(1, 437), de = find(49, 850), se = find(46, 850);
    int         y, m, d;

    ASSERT_TRUE(nls_parse_date(&us.info, "12-06-26", &y, &m, &d));
    EXPECT_EQ(y, 2026);
    EXPECT_EQ(m, 12);
    EXPECT_EQ(d, 6);

    ASSERT_TRUE(nls_parse_date(&de.info, "6.12.1994", &y, &m, &d));
    EXPECT_EQ(y, 1994);
    EXPECT_EQ(m, 12);
    EXPECT_EQ(d, 6);

    ASSERT_TRUE(nls_parse_date(&se.info, "26-12-06", &y, &m, &d));
    EXPECT_EQ(y, 2026);
    EXPECT_EQ(m, 12);
    EXPECT_EQ(d, 6);

    ASSERT_TRUE(nls_parse_date(&de.info, "2026-12-06", &y, &m, &d));  // A four-digit year first, whatever the order
    EXPECT_EQ(d, 6);

    EXPECT_FALSE(nls_parse_date(&de.info, "31.02.2026", &y, &m, &d));
    EXPECT_FALSE(nls_parse_date(&us.info, "13-01-2026", &y, &m, &d));
    EXPECT_FALSE(nls_parse_date(&us.info, "1-2", &y, &m, &d));
}

TEST(Country, CollatingAndUpperCase)
{
    nls_country es = find(34, 850), dk = find(45, 850), de = find(49, 850);

    // Spanish: N tilde after N; Danish: A ring after Z; German: a umlaut with A.
    EXPECT_LT(nls_country_compare(&es, "N", "\xA5"), 0);
    EXPECT_LT(nls_country_compare(&es, "\xA5", "O"), 0);
    EXPECT_GT(nls_country_compare(&dk, "\x86", "Z"), 0);
    EXPECT_EQ(nls_country_compare(&de, "\x84", "a"), 0);
    EXPECT_EQ(nls_country_compare(&de, "abc", "ABC"), 0);
    EXPECT_LT(nls_country_compare(&de, "ab", "abc"), 0);

    EXPECT_EQ(nls_country_upper(&de, 0x84), 0x8E);  // a umlaut
    EXPECT_EQ(nls_country_upper(&de, 'q'), 'Q');
    EXPECT_EQ(de.terminators[0] | de.terminators[1] << 8, NLS_TERMINATORS_SIZE - 2);
}

TEST(Country, Arabic)
{
    nls_country ar = find(785, 0);

    EXPECT_EQ(ar.codepage, 864);
    EXPECT_EQ(ar.info.date_format, NLS_DATE_DMY);
    EXPECT_EQ((uint8_t)ar.info.currency[0], 0xA4);  // The currency sign
    EXPECT_EQ(ar.info.currency_digits, 3);
    EXPECT_STREQ(ar.info.decimal, ",");

    // The forms of a letter sort as the letter, and the letters in their order: alef, beh, then meem.
    EXPECT_EQ(nls_country_compare(&ar, "\xA9", "\xC8"), 0);  // Beh, isolated and initial
    EXPECT_LT(nls_country_compare(&ar, "\xC7", "\xA9"), 0);  // Alef before beh
    EXPECT_LT(nls_country_compare(&ar, "\xC8", "\xE5"), 0);  // Beh before meem
    EXPECT_EQ(find(785, 850).codepage, 850);
}

TEST(Country, DoubleByteCodePages)
{
    std::vector<uint8_t> file = country_file();
    uint8_t              table[NLS_DBCS_TABLE_SIZE];

    // Japan, Korea, China and Taiwan have their double-byte code pages, after those the console can show.
    for(uint16_t country : {81, 82, 86, 88}) EXPECT_EQ(find(country, 0).codepage, 437) << country;

    nls_country jp = find(81, 932), ko = find(82, 949), cn = find(86, 936), tw = find(88, 950);

    EXPECT_EQ(jp.codepage, 932);
    EXPECT_STREQ(jp.info.currency, "\\");        // The yen sign of Japanese fonts
    EXPECT_STREQ(ko.info.currency, "\xA3\xDC");  // Full-width won sign, two bytes
    EXPECT_STREQ(cn.info.currency, "\xA3\xA4");  // Full-width yuan sign
    EXPECT_STREQ(tw.info.currency, "NT$");
    EXPECT_EQ(jp.upper[0xB1 - 0x80], 0xB1);  // Half-width katakana have no case

    ASSERT_TRUE(nls_country_dbcs(file.data(), file.size(), 81, 932, table));
    EXPECT_EQ(std::memcmp(table, "\x06\x00\x81\x9F\xE0\xFC\x00\x00", 8), 0);
    ASSERT_TRUE(nls_country_dbcs(file.data(), file.size(), 86, 936, table));
    EXPECT_EQ(std::memcmp(table, "\x04\x00\x81\xFE\x00\x00", 6), 0);

    // Single-byte code pages have an empty table.
    ASSERT_TRUE(nls_country_dbcs(file.data(), file.size(), 81, 0, table));
    EXPECT_EQ(std::memcmp(table, "\x02\x00\x00\x00", 4), 0);
    ASSERT_TRUE(nls_country_dbcs(file.data(), file.size(), 49, 850, table));
    EXPECT_EQ(std::memcmp(table, "\x02\x00\x00\x00", 4), 0);

    EXPECT_FALSE(nls_country_dbcs(file.data(), file.size(), 49, 932, table));
    EXPECT_FALSE(nls_country_dbcs(file.data(), file.size(), 999, 0, table));
}

TEST(Country, CountriesOfTheNewerCodePages)
{
    nls_country lt = find(370, 0);

    EXPECT_EQ(lt.codepage, 775);
    EXPECT_EQ(lt.info.date_format, NLS_DATE_YMD);
    EXPECT_GT(nls_country_compare(&lt, "\xB6", "C"), 0);  // C caron after C
    EXPECT_LT(nls_country_compare(&lt, "\xB6", "D"), 0);  // and before D

    EXPECT_EQ(find(371, 0).codepage, 775);
    EXPECT_EQ(find(372, 0).codepage, 775);
    EXPECT_EQ(find(356, 0).codepage, 853);
    EXPECT_EQ(find(375, 0).codepage, 1131);
    EXPECT_EQ(find(380, 1125).codepage, 1125);
    EXPECT_EQ(find(7, 808).codepage, 808);
}

TEST(Country, DefaultIsTheUnitedStates)
{
    nls_country def{}, us = find(1, 437);

    nls_country_default(&def);
    EXPECT_EQ(def.country, 1);
    EXPECT_EQ(def.codepage, 437);
    EXPECT_EQ(std::memcmp(&def.info, &us.info, sizeof(def.info)), 0);
    EXPECT_EQ(std::memcmp(def.upper, us.upper, sizeof(def.upper)), 0);
    EXPECT_EQ(std::memcmp(def.terminators, us.terminators, sizeof(def.terminators)), 0);
}