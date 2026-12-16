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
 * @file country.c
 * @brief Country data: DOS64's COUNTRY.SYS, and formatting dates, times and numbers the way a country writes them.
 *
 * Freestanding: the kernel and programs both use it, so it needs nothing from a C library.
 */

#include <nls/codepage.h>
#include <nls/country.h>

_Static_assert(sizeof(nls_country_info) == 34, "INT 21h AH=38h gives 34 bytes");

#define HEADER_SIZE 16
#define ENTRY_SIZE  8

static uint16_t read16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t read32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static void copy(void *to, const void *from, size_t bytes)
{
    uint8_t       *t = to;
    const uint8_t *f = from;

    while(bytes--) *t++ = *f++;
}

/** Checks the header; gives the number of entries, or -1. */
static int entries(const uint8_t *file, size_t size)
{
    static const char magic[] = NLS_COUNTRY_MAGIC;

    if(!file || size < HEADER_SIZE) return -1;

    for(int i = 0; i < 8; i++)
        if(file[i] != (uint8_t)magic[i]) return -1;

    unsigned count = read16(file + 10);

    uint16_t version = read16(file + 8);

    if((version != 1 && version != NLS_COUNTRY_VERSION) || read32(file + 12) > size ||
       HEADER_SIZE + (size_t)count * ENTRY_SIZE > size)
        return -1;

    return (int)count;
}

nls_country_status nls_country_find(const void *file, size_t size, uint16_t country, uint16_t codepage,
                                    nls_country *out)
{
    const uint8_t *data  = file;
    int            count = entries(data, size);
    bool           seen  = false;

    if(count < 0) return NLS_COUNTRY_BAD_FILE;

    for(int i = 0; i < count; i++)
    {
        const uint8_t *entry = data + HEADER_SIZE + i * ENTRY_SIZE;

        if(read16(entry) != country) continue;

        seen = true;

        if(codepage && read16(entry + 2) != codepage) continue;

        uint32_t offset = read32(entry + 4);

        if(offset > size || size - offset < sizeof(nls_country_record)) return NLS_COUNTRY_BAD_FILE;

        const nls_country_record *record = (const nls_country_record *)(data + offset);

        out->country  = country;
        out->codepage = read16(entry + 2);
        copy(&out->info, &record->info, sizeof(out->info));
        copy(out->upper, record->upper, sizeof(out->upper));
        copy(out->file_upper, record->file_upper, sizeof(out->file_upper));
        copy(out->collate, record->collate, sizeof(out->collate));
        copy(out->terminators, record->terminators, sizeof(out->terminators));

        return NLS_COUNTRY_OK;
    }

    return seen ? NLS_COUNTRY_NO_CODEPAGE : NLS_COUNTRY_NO_COUNTRY;
}

bool nls_country_dbcs(const void *file, size_t size, uint16_t country, uint16_t codepage, uint8_t *table)
{
    const uint8_t *data  = file;
    int            count = entries(data, size);

    for(int i = 0; i < count; i++)
    {
        const uint8_t *entry = data + HEADER_SIZE + i * ENTRY_SIZE;

        if(read16(entry) != country || (codepage && read16(entry + 2) != codepage)) continue;

        // Version 1 files have no DBCS tables: their code pages all have single bytes.
        if(read16(data + 8) < 2)
        {
            static const uint8_t empty[4] = {2, 0, 0, 0};

            copy(table, empty, sizeof(empty));
            return true;
        }

        uint32_t offset = read32(entry + 4) + sizeof(nls_country_record);

        if(offset > size || size - offset < NLS_DBCS_TABLE_SIZE) return false;

        // The length word counts the ranges and the 0, 0 after them.
        unsigned length = read16(data + offset);

        if(length < 2 || length + 2 > NLS_DBCS_TABLE_SIZE || (length & 1)) return false;

        copy(table, data + offset, length + 2);
        return true;
    }

    return false;
}

unsigned nls_country_codepages(const void *file, size_t size, uint16_t country, uint16_t *codepages, unsigned max)
{
    const uint8_t *data  = file;
    int            count = entries(data, size);
    unsigned       found = 0;

    for(int i = 0; i < count; i++)
    {
        const uint8_t *entry = data + HEADER_SIZE + i * ENTRY_SIZE;

        if(read16(entry) != country) continue;

        if(found < max) codepages[found] = read16(entry + 2);

        found++;
    }

    return found;
}

/// The characters that cannot be in a file name, after those up to the space.
static const char illegal[] = ".\"/\\[]:|<>+=;,";

void nls_country_default(nls_country *out)
{
    static const nls_country_info us = {
        .date_format     = NLS_DATE_MDY,
        .currency        = "$",
        .thousands       = ",",
        .decimal         = ".",
        .date_separator  = "-",
        .time_separator  = ":",
        .currency_format = 0,
        .currency_digits = 2,
        .time_format     = 0,
        .list_separator  = ",",
    };

    const nls_codepage *cp437 = nls_codepage_find(437);

    out->country  = 1;
    out->codepage = 437;
    copy(&out->info, &us, sizeof(us));

    for(unsigned i = 0; i < 128; i++) out->upper[i] = out->file_upper[i] = nls_byte_upper(cp437, (uint8_t)(0x80 + i));

    // Sorting ignores case; accented letters sort as their upper case.
    for(unsigned i = 0; i < 256; i++) out->collate[i] = nls_byte_upper(cp437, (uint8_t)i);

    uint8_t *t = out->terminators;

    t[0] = NLS_TERMINATORS_SIZE - 2;
    t[1] = 0;
    t[2] = 1;     // Permissible characters: from
    t[3] = 0x00;  // here
    t[4] = 0xFF;  // to here,
    t[5] = 0;
    t[6] = 0x00;  // but not from here
    t[7] = 0x20;  // to here,
    t[8] = 2;     // nor any of these:
    t[9] = sizeof(illegal) - 1;
    copy(t + 10, illegal, sizeof(illegal) - 1);
}

uint8_t nls_country_upper(const nls_country *country, uint8_t byte)
{
    if(byte >= 'a' && byte <= 'z') return (uint8_t)(byte - 'a' + 'A');

    return byte < 0x80 ? byte : country->upper[byte - 0x80];
}

int nls_country_compare(const nls_country *country, const char *a, const char *b)
{
    const uint8_t *x = (const uint8_t *)a;
    const uint8_t *y = (const uint8_t *)b;

    for(;; x++, y++)
    {
        uint8_t wx = country->collate[*x], wy = country->collate[*y];

        if(wx != wy) return wx < wy ? -1 : 1;
        if(!*x || !*y) return *x == *y ? 0 : *x ? 1 : -1;
    }
}

/** Appends text to a bounded buffer, counting what would have been written. */
typedef struct
{
    char  *out;
    size_t size;
    size_t length;
} writer;

static void put(writer *w, char c)
{
    if(w->length + 1 < w->size) w->out[w->length] = c;

    w->length++;
}

static void put_text(writer *w, const char *text, size_t max)
{
    for(size_t i = 0; i < max && text[i]; i++) put(w, text[i]);
}

/** Writes @p value with at least @p width digits, padded with @p pad. */
static void put_number(writer *w, uint64_t value, unsigned width, char pad)
{
    char     digits[24];
    unsigned n = 0;

    do
    {
        digits[n++] = (char)('0' + value % 10);
        value /= 10;
    } while(value);

    while(width > n)
    {
        put(w, pad);
        width--;
    }

    while(n) put(w, digits[--n]);
}

static size_t finish(writer *w)
{
    if(w->size) w->out[w->length < w->size ? w->length : w->size - 1] = '\0';

    return w->length;
}

size_t nls_format_date(const nls_country_info *info, unsigned year, unsigned month, unsigned day, bool four_digit_year,
                       char *out, size_t size)
{
    writer   w         = {out, size, 0};
    unsigned y         = four_digit_year ? year : year % 100;
    unsigned y_width   = four_digit_year ? 4 : 2;
    char     separator = info->date_separator[0] ? info->date_separator[0] : '-';

    switch(info->date_format)
    {
        case NLS_DATE_DMY:
            put_number(&w, day, 2, '0');
            put(&w, separator);
            put_number(&w, month, 2, '0');
            put(&w, separator);
            put_number(&w, y, y_width, '0');
            break;
        case NLS_DATE_YMD:
            put_number(&w, y, y_width, '0');
            put(&w, separator);
            put_number(&w, month, 2, '0');
            put(&w, separator);
            put_number(&w, day, 2, '0');
            break;
        default:
            put_number(&w, month, 2, '0');
            put(&w, separator);
            put_number(&w, day, 2, '0');
            put(&w, separator);
            put_number(&w, y, y_width, '0');
            break;
    }

    return finish(&w);
}

size_t nls_format_time(const nls_country_info *info, unsigned hour, unsigned minute, int seconds, int hundredths,
                       char *out, size_t size)
{
    writer w         = {out, size, 0};
    char   separator = info->time_separator[0] ? info->time_separator[0] : ':';
    bool   h24       = info->time_format & NLS_TIME_24;
    char   decimal   = info->decimal[0] ? info->decimal[0] : '.';

    if(h24)
        put_number(&w, hour, 2, '0');
    else
        put_number(&w, hour % 12 ? hour % 12 : 12, 2, ' ');

    put(&w, separator);
    put_number(&w, minute, 2, '0');

    if(seconds >= 0)
    {
        put(&w, separator);
        put_number(&w, (unsigned)seconds, 2, '0');

        if(hundredths >= 0)
        {
            put(&w, decimal);
            put_number(&w, (unsigned)hundredths, 2, '0');
        }
    }

    if(!h24) put(&w, hour < 12 ? 'a' : 'p');

    return finish(&w);
}

size_t nls_format_number(const nls_country_info *info, uint64_t value, char *out, size_t size)
{
    writer   w = {out, size, 0};
    char     digits[24];
    unsigned n = 0;

    do
    {
        digits[n++] = (char)('0' + value % 10);
        value /= 10;
    } while(value);

    while(n)
    {
        put(&w, digits[--n]);

        if(n && n % 3 == 0) put_text(&w, info->thousands, sizeof(info->thousands));
    }

    return finish(&w);
}

size_t nls_date_pattern(const nls_country_info *info, char *out, size_t size)
{
    writer                   w            = {out, size, 0};
    char                     separator    = info->date_separator[0] ? info->date_separator[0] : '-';
    static const char *const orders[3][3] = {
        {"mm", "dd", "yy"},
        {"dd", "mm", "yy"},
        {"yy", "mm", "dd"},
    };
    const char *const *parts = orders[info->date_format <= NLS_DATE_YMD ? info->date_format : NLS_DATE_MDY];

    for(int i = 0; i < 3; i++)
    {
        if(i) put(&w, separator);

        put_text(&w, parts[i], 2);
    }

    return finish(&w);
}

size_t nls_time_pattern(const nls_country_info *info, char *out, size_t size)
{
    writer w         = {out, size, 0};
    char   separator = info->time_separator[0] ? info->time_separator[0] : ':';

    put_text(&w, "hh", 2);
    put(&w, separator);
    put_text(&w, "mm", 2);
    put(&w, separator);
    put_text(&w, "ss", 2);

    return finish(&w);
}

bool nls_parse_date(const nls_country_info *info, const char *text, int *year, int *month, int *day)
{
    long parts[3];
    int  digits[3];
    int  n         = 0;
    char separator = info->date_separator[0];

    while(*text == ' ') text++;

    while(n < 3)
    {
        long value = 0;
        int  count = 0;

        while(*text >= '0' && *text <= '9' && count < 6)
        {
            value = value * 10 + (*text++ - '0');
            count++;
        }

        if(!count) return false;

        parts[n]    = value;
        digits[n++] = count;

        if(n == 3) break;

        if(*text != '-' && *text != '/' && *text != '.' && (!separator || *text != separator)) return false;

        text++;
    }

    while(*text == ' ') text++;

    if(*text) return false;

    long y, m, d;

    if(digits[0] == 4 || info->date_format == NLS_DATE_YMD)
    {
        y = parts[0];
        m = parts[1];
        d = parts[2];
    }
    else if(info->date_format == NLS_DATE_DMY)
    {
        d = parts[0];
        m = parts[1];
        y = parts[2];
    }
    else
    {
        m = parts[0];
        d = parts[1];
        y = parts[2];
    }

    int y_digits = digits[0] == 4 || info->date_format == NLS_DATE_YMD ? digits[0] : digits[2];

    if(y_digits <= 2) y += y >= 80 ? 1900 : 2000;

    static const uint8_t days_in_month[] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

    if(y < 1980 || y > 2099 || m < 1 || m > 12 || d < 1 || d > days_in_month[m - 1]) return false;

    bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;

    if(m == 2 && d == 29 && !leap) return false;

    *year  = (int)y;
    *month = (int)m;
    *day   = (int)d;

    return true;
}