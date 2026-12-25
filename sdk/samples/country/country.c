// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file country.c
 * @brief The country, as INT 21h AH=38h and AH=65h gave it: its formats of dates, times, numbers and money, words
 * upper-cased and sorted by its tables, the code pages there are data and fonts for, and the keyboard layout.
 *
 * COUNTRY.EXE [code], typed with its extension as COMMAND.COM has a COUNTRY command of its own, shows the current
 * country, which CONFIG.SYS's COUNTRY= chose, or the one of that code, as 49 for Germany, without making it current.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

static dos64_country_info country;

/** A date in the country's order and with its separator. */
static void format_date(const dos64_time *t, char *text, size_t size)
{
    const char *s = country.info.date_separator;

    switch(country.info.date_format)
    {
        case DOS64_DATE_DMY:
            snprintf(text, size, "%02u%s%02u%s%04u", t->day, s, t->month, s, t->year);
            break;
        case DOS64_DATE_YMD:
            snprintf(text, size, "%04u%s%02u%s%02u", t->year, s, t->month, s, t->day);
            break;
        default:
            snprintf(text, size, "%02u%s%02u%s%04u", t->month, s, t->day, s, t->year);
            break;
    }
}

/** A time on the country's clock, of 24 hours or of 12 with a or p. */
static void format_time(const dos64_time *t, char *text, size_t size)
{
    const char *s = country.info.time_separator;

    if(country.info.time_format & DOS64_TIME_24)
        snprintf(text, size, "%02u%s%02u%s%02u", t->hour, s, t->minute, s, t->second);
    else
        snprintf(text, size, "%2u%s%02u%s%02u%c", t->hour % 12 ? t->hour % 12 : 12, s, t->minute, s, t->second,
                 t->hour < 12 ? 'a' : 'p');
}

/**
 * A number of hundredths with the country's thousands separator, then @p decimal and @p digits decimals, the third
 * and later being zeros.
 */
static void format_number(long long hundredths, const char *decimal, unsigned digits, char *text, size_t size)
{
    char   whole[32], grouped[48], decimals[8];
    size_t length, at = 0;

    snprintf(whole, sizeof(whole), "%lld", hundredths / 100);
    length = strlen(whole);

    // A separator before each group of three digits from the right.
    for(size_t i = 0; i < length; i++)
    {
        if(i && (length - i) % 3 == 0)
            at += (size_t)snprintf(grouped + at, sizeof(grouped) - at, "%s", country.info.thousands);

        grouped[at++] = whole[i];
    }

    grouped[at] = 0;
    snprintf(decimals, sizeof(decimals), "%02lld00000", hundredths % 100);
    decimals[digits < 7 ? digits : 7] = 0;
    snprintf(text, size, "%s%s%s", grouped, digits ? decimal : "", decimals);
}

/** An amount of money, the symbol before or after it, with a space or not, or in place of the decimal sign. */
static void format_money(long long hundredths, char *text, size_t size)
{
    char           number[64];
    const unsigned format = country.info.currency_format;
    const char    *space  = format & DOS64_CURRENCY_SPACE ? " " : "";

    if(format & DOS64_CURRENCY_DECIMAL)
        format_number(hundredths, country.info.currency, country.info.currency_digits, text, size);
    else
    {
        format_number(hundredths, country.info.decimal, country.info.currency_digits, number, sizeof(number));

        if(format & DOS64_CURRENCY_AFTER)
            snprintf(text, size, "%s%s%s", number, space, country.info.currency);
        else
            snprintf(text, size, "%s%s%s", country.info.currency, space, number);
    }
}

/** Upper-cases in place by the country's table: ASCII as always, the bytes from 0x80 by the code page's letters. */
static void upper(char *text)
{
    for(unsigned char *c = (unsigned char *)text; *c; c++)
    {
        if(*c >= 'a' && *c <= 'z')
            *c = (unsigned char)(*c - 'a' + 'A');
        else if(*c >= 0x80)
            *c = country.upper[*c - 0x80];
    }
}

/** Compares by the country's sorting weights, which put an accented letter beside its plain one. */
static int by_collation(const void *a, const void *b)
{
    const unsigned char *x = *(const unsigned char *const *)a, *y = *(const unsigned char *const *)b;

    for(; *x && country.collate[*x] == country.collate[*y]; x++, y++) {}

    return country.collate[*x] - country.collate[*y];
}

static int by_bytes(const void *a, const void *b) { return strcmp(*(const char *const *)a, *(const char *const *)b); }

static void show_words(const char *what, const char *const *words, size_t count)
{
    printf("%s", what);

    for(size_t i = 0; i < count; i++) printf(" %s", words[i]);

    printf("\n");
}

int main(int argc, char **argv)
{
    unsigned asked = argc > 1 ? (unsigned)atoi(argv[1]) : 0;

    // 0 asks for the current country, in its own code page.
    if(dos64_get_country(asked, 0, &country) < 0)
    {
        printf("No data for country %u\n", asked);
        return 1;
    }

    // The tables below are in the code page's bytes, which the console shows as they are once told so; DOS64's
    // programs write UTF-8 to it otherwise.
    int64_t encoding = dos64_console_encoding(DOS64_CONSOLE_CODEPAGE);

    printf("Country %u, code page %u\n\n", country.country, country.codepage);

    // Its formats.
    dos64_time now;
    char       text[64];

    dos64_get_time(&now);
    format_date(&now, text, sizeof(text));
    printf("Date:     %s\n", text);
    format_time(&now, text, sizeof(text));
    printf("Time:     %s\n", text);
    format_number(123456789, country.info.decimal, 2, text, sizeof(text));
    printf("Number:   %s\n", text);
    format_money(123456789, text, sizeof(text));
    printf("Money:    %s\n", text);
    printf("List:     one%s two%s three\n\n", country.info.list_separator, country.info.list_separator);

    // Upper case: the letters from 0x80 are the code page's, here those code pages 437 and 850 share.
    char word[] = "Stra\x84"
                  "e, \x82l\x8A"
                  "ve, ma\xA4"
                  "ana, \x81"
                  "ber";

    printf("Upper case of [%s]: ", word);
    upper(word);
    printf("[%s]\n", word);

    // Sorting: by bytes the accented letters come after z; by the country's weights, beside their plain letters.
    const char *words[] = {"zebra",
                           "\x82"
                           "cole",
                           "apple",
                           "\x90"
                           "tude",
                           "ear",
                           "Zone",
                           "\x84rger",
                           "Ast"};
    size_t      count   = sizeof(words) / sizeof(words[0]);

    qsort(words, count, sizeof(words[0]), by_bytes);
    show_words("Sorted by bytes:  ", words, count);
    qsort(words, count, sizeof(words[0]), by_collation);
    show_words("Sorted by country:", words, count);

    // The code pages: the one in use, COUNTRY='s, those the country file has data for, those the console has fonts for.
    unsigned system = 0;
    int64_t  active = dos64_get_codepage(&system);
    uint16_t pages[16];
    int64_t  n = dos64_get_codepages(pages, 16);

    printf("\nActive code page %lld, system code page %u\n", (long long)active, system);
    printf("Code pages with data for the country:");

    for(int64_t i = 0; i < n && i < 16; i++) printf(" %u", pages[i]);

    n = dos64_get_font_codepages(pages, 16);
    printf("\nCode pages prepared for the console:");

    for(int64_t i = 0; i < n && i < 16; i++) printf(" %u", pages[i]);

    if(n <= 0) printf(" none, but the built-in font's");

    // The keyboard layout KEYB installed, if any, and the one in use.
    dos64_keyb_info keyboard;

    printf("\n\n");

    if(dos64_keyb_get_info(&keyboard) >= 0 && keyboard.installed)
    {
        printf("Keyboard layout %s, id %u, in code page %u, %s\n", keyboard.name, keyboard.id, keyboard.codepage,
               keyboard.active ? "in use" : "not in use: the US layout is (Ctrl+Alt+F2 uses it)");
        printf("Made for code pages:");

        for(int i = 0; i < 8 && keyboard.codepages[i]; i++) printf(" %u", keyboard.codepages[i]);

        printf("\n");
    }
    else
        printf("Keyboard layout: the US one, built in; KEYB installs others\n");

    dos64_console_encoding((int)encoding);

    return 0;
}