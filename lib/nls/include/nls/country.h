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
 * @file country.h
 * @brief Country data: DOS64's COUNTRY.SYS, and formatting dates, times and numbers the way a country writes them.
 *
 * A country's data depends on the code page: the currency symbol and the separators are bytes in it, and so are the
 * upper-case, file name and collating tables INT 21h AH=65h gives. DOS64's COUNTRY.SYS keeps one record for each
 * country and code page that go together, generated from tools/nls/countries.txt by tools/nls/gen_country.py:
 *
 * - A 16-byte header: the magic "DOS64CTY", the format version (uint16_t), the number of records (uint16_t) and the
 *   size of the file (uint32_t).
 * - A directory of 8-byte entries: country (uint16_t), code page (uint16_t) and the record's offset (uint32_t). The
 *   entries of one country are together, its preferred code page first.
 * - The records, nls_country_record each, and from version 2 the code page's DBCS lead byte table after each, in
 *   NLS_DBCS_TABLE_SIZE bytes (see nls_codepage_dbcs_table); records with the same contents are shared.
 *
 * Every number is little-endian.
 */

#ifndef DOS64_NLS_COUNTRY_H
#define DOS64_NLS_COUNTRY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <nls/codepage.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define NLS_COUNTRY_MAGIC   "DOS64CTY"
#define NLS_COUNTRY_VERSION 2  ///< Version 1 files, without DBCS tables, are read as well.

/// nls_country_info.date_format
#define NLS_DATE_MDY 0  ///< USA: month, day, year.
#define NLS_DATE_DMY 1  ///< Europe: day, month, year.
#define NLS_DATE_YMD 2  ///< Japan, ISO: year, month, day.

/// nls_country_info.currency_format bits
#define NLS_CURRENCY_AFTER   0x01  ///< The symbol follows the value.
#define NLS_CURRENCY_SPACE   0x02  ///< A space between the value and the symbol.
#define NLS_CURRENCY_DECIMAL 0x04  ///< The symbol takes the place of the decimal separator.

/// nls_country_info.time_format bits
#define NLS_TIME_24 0x01  ///< A 24-hour clock; otherwise 12 hours with a or p.

    /** The country information INT 21h AH=38h gives, 34 bytes laid out as DOS lays them. Strings are in the code page.
     */
    typedef struct
    {
        uint16_t date_format;  ///< NLS_DATE_*
        char     currency[5];  ///< Ends with a zero byte.
        char     thousands[2];
        char     decimal[2];
        char     date_separator[2];
        char     time_separator[2];
        uint8_t  currency_format;  ///< NLS_CURRENCY_* bits.
        uint8_t  currency_digits;  ///< Digits after the decimal separator in amounts.
        uint8_t  time_format;      ///< NLS_TIME_* bits.
        uint8_t  case_map[4];      ///< The far address of DOS's case map routine; always zero.
        char     list_separator[2];
        uint8_t  reserved[10];
    } nls_country_info;

/// Bytes of the file name terminator table, its size word included, as INT 21h AX=6505h points to it.
#define NLS_TERMINATORS_SIZE 24

    /** What COUNTRY.SYS holds for a country and code page. */
    typedef struct
    {
        uint16_t         country;
        uint16_t         codepage;
        nls_country_info info;
        uint8_t          upper[128];                         ///< Upper case of bytes 0x80 to 0xFF (AX=6502h).
        uint8_t          file_upper[128];                    ///< The same for file names (AX=6504h).
        uint8_t          collate[256];                       ///< The sorting weight of each byte (AX=6506h).
        uint8_t          terminators[NLS_TERMINATORS_SIZE];  ///< Characters that end a file name (AX=6505h).
    } nls_country;

    /** How a record is stored in the file; nls_country without the country and code page. */
    typedef struct
    {
        nls_country_info info;
        uint8_t          upper[128];
        uint8_t          file_upper[128];
        uint8_t          collate[256];
        uint8_t          terminators[NLS_TERMINATORS_SIZE];
    } nls_country_record;

    typedef enum
    {
        NLS_COUNTRY_OK = 0,
        NLS_COUNTRY_BAD_FILE,     ///< Not DOS64's COUNTRY.SYS, or damaged.
        NLS_COUNTRY_NO_COUNTRY,   ///< The file has no such country.
        NLS_COUNTRY_NO_CODEPAGE,  ///< The country is there, but not with that code page.
    } nls_country_status;

    /**
     * Finds a country in a COUNTRY.SYS file in memory. A @p codepage of 0 takes the country's preferred one.
     */
    nls_country_status nls_country_find(const void *file, size_t size, uint16_t country, uint16_t codepage,
                                        nls_country *out);

    /**
     * Lists the code pages the file has for @p country, preferred first. At most @p max are stored.
     * @return How many there are, or 0 when the country is not there or the file is damaged.
     */
    unsigned nls_country_codepages(const void *file, size_t size, uint16_t country, uint16_t *codepages, unsigned max);

    /**
     * The DBCS lead byte table of a country and code page, as INT 21h AX=6507h gives it: a length word, the ranges of
     * lead bytes and 0, 0. A @p codepage of 0 takes the country's preferred one. @p table takes NLS_DBCS_TABLE_SIZE
     * bytes. Returns false when the file lacks the country or code page, or is damaged.
     */
    bool nls_country_dbcs(const void *file, size_t size, uint16_t country, uint16_t codepage, uint8_t *table);

    /** The United States with code page 437, for when there is no COUNTRY.SYS. */
    void nls_country_default(nls_country *out);

    /** Upper case of a byte with a country's table, as INT 21h AX=6520h. */
    uint8_t nls_country_upper(const nls_country *country, uint8_t byte);

    /** Compares two strings by a country's collating sequence, as sorting programs do. */
    int nls_country_compare(const nls_country *country, const char *a, const char *b);

    /** Formats a date the country's way; @p four_digit_year chooses 2026 over 26. Returns the length. */
    size_t nls_format_date(const nls_country_info *info, unsigned year, unsigned month, unsigned day,
                           bool four_digit_year, char *out, size_t size);

    /**
     * Formats a time the country's way: 17:35 or 5:35p. @p seconds may be -1 to leave them out, and @p hundredths -1
     * as well. Returns the length.
     */
    size_t nls_format_time(const nls_country_info *info, unsigned hour, unsigned minute, int seconds, int hundredths,
                           char *out, size_t size);

    /** Formats a number with the country's thousands separator: 1,234,567 or 1.234.567. Returns the length. */
    size_t nls_format_number(const nls_country_info *info, uint64_t value, char *out, size_t size);

    /** The pattern DATE asks for: mm-dd-yy, dd.mm.yy or yy-mm-dd, with the country's separator. */
    size_t nls_date_pattern(const nls_country_info *info, char *out, size_t size);

    /** The pattern TIME asks for: hh:mm:ss, or hh.mm.ss, with the country's separator. */
    size_t nls_time_pattern(const nls_country_info *info, char *out, size_t size);

    /**
     * Reads a date in the country's order, with -, /, . or the country's separator between the numbers. A first
     * number of four digits is a year, whatever the order. Two-digit years 80 to 99 are 1980 to 1999, the rest
     * 2000 to 2079.
     */
    bool nls_parse_date(const nls_country_info *info, const char *text, int *year, int *month, int *day);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NLS_COUNTRY_H