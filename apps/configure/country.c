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
 * @brief CONFIGURE's country, code page and keyboard layout: CONFIG.SYS's COUNTRY= and AUTOEXEC.BAT's KEYB.
 *
 * The countries offered are those COUNTRY.SYS has, the code pages each one's, and the layouts KEYBOARD.SYS's; a
 * country chosen with no layout set offers its usual one.
 */

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <nls/country.h>

#include "configure.h"

/** The countries' names, by DOS's country codes, for those COUNTRY.SYS has; others are shown by their code. */
static const struct
{
    uint16_t    code;
    const char *name;
} country_names[] = {
    {  1,          "United States"},
    {  2,        "Canada (French)"},
    {  3,          "Latin America"},
    {  7,                 "Russia"},
    { 30,                 "Greece"},
    { 31,            "Netherlands"},
    { 32,                "Belgium"},
    { 33,                 "France"},
    { 34,                  "Spain"},
    { 36,                "Hungary"},
    { 38,             "Yugoslavia"},
    { 39,                  "Italy"},
    { 40,                "Romania"},
    { 41,            "Switzerland"},
    { 42,         "Czechoslovakia"},
    { 43,                "Austria"},
    { 44,         "United Kingdom"},
    { 45,                "Denmark"},
    { 46,                 "Sweden"},
    { 47,                 "Norway"},
    { 48,                 "Poland"},
    { 49,                "Germany"},
    { 51,                   "Peru"},
    { 52,                 "Mexico"},
    { 53,                   "Cuba"},
    { 54,              "Argentina"},
    { 55,                 "Brazil"},
    { 56,                  "Chile"},
    { 57,               "Colombia"},
    { 58,              "Venezuela"},
    { 60,               "Malaysia"},
    { 61,  "International English"},
    { 62,              "Indonesia"},
    { 63,            "Philippines"},
    { 64,            "New Zealand"},
    { 65,              "Singapore"},
    { 66,               "Thailand"},
    { 81,                  "Japan"},
    { 82,                  "Korea"},
    { 84,                "Vietnam"},
    { 86,                  "China"},
    { 88,                 "Taiwan"},
    { 90,                 "Turkey"},
    { 91,                  "India"},
    {351,               "Portugal"},
    {352,             "Luxembourg"},
    {353,                "Ireland"},
    {354,                "Iceland"},
    {355,                "Albania"},
    {356,                  "Malta"},
    {358,                "Finland"},
    {359,               "Bulgaria"},
    {370,              "Lithuania"},
    {371,                 "Latvia"},
    {372,                "Estonia"},
    {375,                "Belarus"},
    {380,                "Ukraine"},
    {381,                 "Serbia"},
    {384,                "Croatia"},
    {385,                "Croatia"},
    {386,               "Slovenia"},
    {387, "Bosnia and Herzegovina"},
    {389,        "North Macedonia"},
    {420,         "Czech Republic"},
    {421,               "Slovakia"},
    {785,            "Middle East"},
    {972,                 "Israel"},
};

#define MAX_COUNTRIES 256
#define MAX_LAYOUTS   256

static struct
{
    // What COUNTRY.SYS and KEYBOARD.SYS offer.
    void    *country_file;
    size_t   country_size;
    uint16_t countries[MAX_COUNTRIES];
    char    *country_items[MAX_COUNTRIES];
    unsigned country_count;
    char    *layout_items[MAX_LAYOUTS];
    char     layout_codes[MAX_LAYOUTS][9];
    unsigned layout_count;

    // As chosen, and as the files set them.
    uint16_t country, codepage, was_country, was_codepage;
    char     layout[9], was_layout[9];  ///< KEYB's code, "" for none (the US layout).
} c = {.country = 1, .codepage = 437};

static const char *country_name(uint16_t code)
{
    for(size_t i = 0; i < sizeof(country_names) / sizeof(country_names[0]); i++)
        if(country_names[i].code == code) return country_names[i].name;

    return NULL;
}

/** The countries COUNTRY.SYS has, as list items: "049  Germany". */
static void list_countries(void)
{
    char path[300];

    snprintf(path, sizeof(path), "%s\\COUNTRY.SYS", configure.directory);
    c.country_file = configure_read_file(path, &c.country_size);

    for(uint16_t code = 1; code < 1000 && c.country_count < MAX_COUNTRIES; code++)
    {
        uint16_t pages[1];

        if(!c.country_file || !nls_country_codepages(c.country_file, c.country_size, code, pages, 1)) continue;

        char        item[48];
        const char *name = country_name(code);

        snprintf(item, sizeof(item), "%03u  %s", code, name ? name : "");
        c.countries[c.country_count]       = code;
        c.country_items[c.country_count++] = strdup(item);
    }
}

/** KEYBOARD.SYS's layouts, as list items: "GR    /ID:129", the first "(none: the US layout)". */
static void list_layouts(void)
{
    char   path[300];
    size_t size;

    c.layout_items[0]    = strdup("(none: the US layout)");
    c.layout_codes[0][0] = 0;
    c.layout_count       = 1;

    snprintf(path, sizeof(path), "%s\\KEYBOARD.SYS", configure.directory);

    uint8_t *file = configure_read_file(path, &size);

    if(!file || size < 16 || memcmp(file, "DOS64KBD", 8))
    {
        free(file);
        return;
    }

    unsigned names = file[10] | file[11] << 8;

    for(unsigned i = 0; i < names && 16 + (i + 1) * 16 <= size && c.layout_count < MAX_LAYOUTS; i++)
    {
        const uint8_t *record = file + 16 + i * 16;
        uint16_t       id     = (uint16_t)(record[8] | record[9] << 8);
        char           code[9];

        memcpy(code, record, 8);
        code[8] = 0;

        // A layout's other keyboards are /ID:'s; the list has each code once, with its usual layout.
        bool seen = false;

        for(unsigned k = 1; k < c.layout_count; k++)
            if(!strcmp(c.layout_codes[k], code)) seen = true;

        if(seen) continue;

        (void)id;
        strcpy(c.layout_codes[c.layout_count], code);
        c.layout_items[c.layout_count++] = strdup(code);
    }

    free(file);

    // In the order of their codes, the US layout first.
    for(unsigned i = 2; i < c.layout_count; i++)
        for(unsigned k = i; k > 1 && strcmp(c.layout_codes[k - 1], c.layout_codes[k]) > 0; k--)
        {
            char  code[9];
            char *item = c.layout_items[k];

            strcpy(code, c.layout_codes[k]);
            strcpy(c.layout_codes[k], c.layout_codes[k - 1]);
            strcpy(c.layout_codes[k - 1], code);
            c.layout_items[k]     = c.layout_items[k - 1];
            c.layout_items[k - 1] = item;
        }
}

/** The usual keyboard layout of some countries, offered when no layout was set. */
static const struct
{
    uint16_t    country;
    const char *layout;
} usual_layouts[] = {
    {  2, "CF"},
    {  3, "LA"},
    {  7, "RU"},
    { 30, "GK"},
    { 31, "NL"},
    { 32, "BE"},
    { 33, "FR"},
    { 34, "SP"},
    { 36, "HU"},
    { 39, "IT"},
    { 40, "RO"},
    { 41, "SG"},
    { 42, "CZ"},
    { 44, "UK"},
    { 45, "DK"},
    { 46, "SV"},
    { 47, "NO"},
    { 48, "PL"},
    { 49, "GR"},
    { 55, "BR"},
    { 90, "TR"},
    {351, "PO"},
    {358, "SU"},
    {380, "UR"},
};

/** What the files set now, and what COUNTRY.SYS and KEYBOARD.SYS offer. */
static void read(void)
{
    char value[64];

    if(config_directive_value(configure_original(FILE_CONFIG), "COUNTRY", value, sizeof(value)))
    {
        char *comma = strchr(value, ',');

        c.country = (uint16_t)strtoul(value, NULL, 10);

        if(comma && isdigit((unsigned char)comma[1])) c.codepage = (uint16_t)strtoul(comma + 1, NULL, 10);
    }

    long keyb = config_find_command(configure_original(FILE_AUTOEXEC), "KEYB");

    if(keyb >= 0)
    {
        // KEYB xx[,...]: the code is the first word after the program.
        const char *line = configure_original(FILE_AUTOEXEC)->lines[keyb];
        const char *word = strpbrk(line, " \t");

        if(word)
        {
            while(*word == ' ' || *word == '\t') word++;

            size_t length = strcspn(word, " ,\t/");

            if(length < sizeof(c.layout))
            {
                for(size_t i = 0; i < length; i++) c.layout[i] = (char)toupper((unsigned char)word[i]);

                c.layout[length] = 0;
            }
        }
    }

    c.was_country  = c.country;
    c.was_codepage = c.codepage;
    strcpy(c.was_layout, c.layout);
    list_countries();
    list_layouts();
}

static int country_page(bool first)
{
    int selected = 0;

    for(unsigned i = 0; i < c.country_count; i++)
        if(c.countries[i] == c.country) selected = (int)i;

    if(!c.country_count)
    {
        tui_message(&configure.screen, "Country", "COUNTRY.SYS cannot be read: the country stays as it is.", "OK",
                    true);
        return CONFIGURE_NEXT;
    }

    int r = configure_list_page("Country",
                                "The country sets how DOS64 and its programs write dates, times, numbers and "
                                "money, and how they sort and compare names, as is usual there. It is COUNTRY= "
                                "in CONFIG.SYS, from COUNTRY.SYS, which also gives each country its code pages.",
                                "The country:", c.country_items, c.country_count, &selected, first);

    if(r != CONFIGURE_CANCEL)
    {
        // Another country's code page may not be this one's: its preferred one is taken.
        uint16_t chosen = c.countries[selected];

        if(chosen != c.country)
        {
            uint16_t pages[1];

            if(nls_country_codepages(c.country_file, c.country_size, chosen, pages, 1)) c.codepage = pages[0];
        }

        c.country = chosen;
    }

    return r;
}

static int codepage_page(bool first)
{
    uint16_t pages[16];
    char    *items[16];
    unsigned count = c.country_file ? nls_country_codepages(c.country_file, c.country_size, c.country, pages, 16) : 0;
    int      selected = 0;

    if(count > 16) count = 16;

    if(!count) return CONFIGURE_NEXT;

    for(unsigned i = 0; i < count; i++)
    {
        char item[32];

        snprintf(item, sizeof(item), "%u%s", pages[i], i == 0 ? "  (the country's own)" : "");
        items[i] = strdup(item);

        if(pages[i] == c.codepage) selected = (int)i;
    }

    int r = configure_list_page("Code page",
                                "The code page is the set of characters text files and the screen use: the "
                                "letters, accents and symbols that bytes 128 to 255 stand for. 850 and 858 have "
                                "most Western European letters, 858 the euro sign; 437 is the original PC's. It is "
                                "COUNTRY='s second number, and KEYB's.",
                                "The code page:", items, count, &selected, first);

    if(r != CONFIGURE_CANCEL) c.codepage = pages[selected];

    for(unsigned i = 0; i < count; i++) free(items[i]);

    return r;
}

static int keyboard_page(bool first)
{
    int selected = 0;

    // With no layout set, the country's usual one is offered first.
    if(!c.layout[0])
        for(size_t i = 0; i < sizeof(usual_layouts) / sizeof(usual_layouts[0]); i++)
            if(usual_layouts[i].country == c.country)
                for(unsigned k = 1; k < c.layout_count; k++)
                    if(!strcmp(c.layout_codes[k], usual_layouts[i].layout)) selected = (int)k;

    for(unsigned i = 1; i < c.layout_count && c.layout[0]; i++)
        if(!strcmp(c.layout_codes[i], c.layout)) selected = (int)i;

    int r = configure_list_page("Keyboard",
                                "The keyboard layout says which character each key gives, as printed on keyboards "
                                "of that language. AUTOEXEC.BAT's KEYB loads it from KEYBOARD.SYS; with none, the "
                                "keys give the US layout's characters. Ctrl+Alt+F1 switches to the US layout and "
                                "Ctrl+Alt+F2 back.",
                                "The keyboard layout:", c.layout_items, c.layout_count, &selected, first);

    if(r != CONFIGURE_CANCEL) strcpy(c.layout, c.layout_codes[selected]);

    return r;
}

/** The layout in AUTOEXEC.BAT's KEYB, with the code page; none for the US layout. */
static void apply_layout(void)
{
    char line[64];

    if(c.layout[0])
    {
        snprintf(line, sizeof(line), "KEYB %s,%u", c.layout, c.codepage);
        config_set_command(configure_text(FILE_AUTOEXEC), "KEYB", line);
    }
    else
        config_remove_command(configure_text(FILE_AUTOEXEC), "KEYB");
}

/** The country and code page in COUNTRY=, a file the line named kept; the layout in KEYB: each when it changes. */
static void apply(void)
{
    char value[64], old[64] = "";
    bool regional = c.country != c.was_country || c.codepage != c.was_codepage;

    // KEYB names the code page too.
    if(regional || strcmp(c.layout, c.was_layout)) apply_layout();

    if(!regional) return;

    config_directive_value(configure_original(FILE_CONFIG), "COUNTRY", old, sizeof(old));

    char *file = strchr(old, ',');

    file = file ? strchr(file + 1, ',') : NULL;
    snprintf(value, sizeof(value), "%03u,%u%s", c.country, c.codepage, file ? file : "");
    config_set_directive(configure_text(FILE_CONFIG), "COUNTRY", value);
}

/** The code page has its page when the country has code pages to choose from; with one, the country's is taken. */
static bool codepage_applies(void)
{
    uint16_t pages[2];

    return c.country_file && nls_country_codepages(c.country_file, c.country_size, c.country, pages, 2) > 1;
}

static const configure_page pages[] = {
    {  "Country",  country_page,             NULL},
    {"Code page", codepage_page, codepage_applies},
    { "Keyboard", keyboard_page,             NULL},
};

const configure_subject configure_country = {"Regional settings", read, apply, pages, sizeof(pages) / sizeof(pages[0])};