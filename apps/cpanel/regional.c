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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file regional.c
 * @brief CPANEL's country, code page and keyboard layout: CONFIG.SYS's COUNTRY= and AUTOEXEC.BAT's KEYB (D409).
 *
 * COUNTRY.SYS and KEYBOARD.SYS offer the choices. The three tabs keep their state in memory until OK; Cancel
 * changes no file. OK uses CONFIGURE's line editors, keeps every unrelated line and saves the old files as .BAK.
 */

#include "regional.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <nls/country.h>

/** The countries' string ids, by DOS's country codes, for those COUNTRY.SYS has; others are shown by their code. */
static const struct
{
    uint16_t code;
    int      name_id;
} country_names[] = {
    {  1,          CP_STR_COUNTRY_UNITED_STATES},
    {  2,          CP_STR_COUNTRY_CANADA_FRENCH},
    {  3,          CP_STR_COUNTRY_LATIN_AMERICA},
    {  7,                 CP_STR_COUNTRY_RUSSIA},
    { 30,                 CP_STR_COUNTRY_GREECE},
    { 31,            CP_STR_COUNTRY_NETHERLANDS},
    { 32,                CP_STR_COUNTRY_BELGIUM},
    { 33,                 CP_STR_COUNTRY_FRANCE},
    { 34,                  CP_STR_COUNTRY_SPAIN},
    { 36,                CP_STR_COUNTRY_HUNGARY},
    { 38,             CP_STR_COUNTRY_YUGOSLAVIA},
    { 39,                  CP_STR_COUNTRY_ITALY},
    { 40,                CP_STR_COUNTRY_ROMANIA},
    { 41,            CP_STR_COUNTRY_SWITZERLAND},
    { 42,         CP_STR_COUNTRY_CZECHOSLOVAKIA},
    { 43,                CP_STR_COUNTRY_AUSTRIA},
    { 44,         CP_STR_COUNTRY_UNITED_KINGDOM},
    { 45,                CP_STR_COUNTRY_DENMARK},
    { 46,                 CP_STR_COUNTRY_SWEDEN},
    { 47,                 CP_STR_COUNTRY_NORWAY},
    { 48,                 CP_STR_COUNTRY_POLAND},
    { 49,                CP_STR_COUNTRY_GERMANY},
    { 51,                   CP_STR_COUNTRY_PERU},
    { 52,                 CP_STR_COUNTRY_MEXICO},
    { 53,                   CP_STR_COUNTRY_CUBA},
    { 54,              CP_STR_COUNTRY_ARGENTINA},
    { 55,                 CP_STR_COUNTRY_BRAZIL},
    { 56,                  CP_STR_COUNTRY_CHILE},
    { 57,               CP_STR_COUNTRY_COLOMBIA},
    { 58,              CP_STR_COUNTRY_VENEZUELA},
    { 60,               CP_STR_COUNTRY_MALAYSIA},
    { 61,  CP_STR_COUNTRY_INTERNATIONAL_ENGLISH},
    { 62,              CP_STR_COUNTRY_INDONESIA},
    { 63,            CP_STR_COUNTRY_PHILIPPINES},
    { 64,            CP_STR_COUNTRY_NEW_ZEALAND},
    { 65,              CP_STR_COUNTRY_SINGAPORE},
    { 66,               CP_STR_COUNTRY_THAILAND},
    { 81,                  CP_STR_COUNTRY_JAPAN},
    { 82,                  CP_STR_COUNTRY_KOREA},
    { 84,                CP_STR_COUNTRY_VIETNAM},
    { 86,                  CP_STR_COUNTRY_CHINA},
    { 88,                 CP_STR_COUNTRY_TAIWAN},
    { 90,                 CP_STR_COUNTRY_TURKEY},
    { 91,                  CP_STR_COUNTRY_INDIA},
    {351,               CP_STR_COUNTRY_PORTUGAL},
    {352,             CP_STR_COUNTRY_LUXEMBOURG},
    {353,                CP_STR_COUNTRY_IRELAND},
    {354,                CP_STR_COUNTRY_ICELAND},
    {355,                CP_STR_COUNTRY_ALBANIA},
    {356,                  CP_STR_COUNTRY_MALTA},
    {358,                CP_STR_COUNTRY_FINLAND},
    {359,               CP_STR_COUNTRY_BULGARIA},
    {370,              CP_STR_COUNTRY_LITHUANIA},
    {371,                 CP_STR_COUNTRY_LATVIA},
    {372,                CP_STR_COUNTRY_ESTONIA},
    {375,                CP_STR_COUNTRY_BELARUS},
    {380,                CP_STR_COUNTRY_UKRAINE},
    {381,                 CP_STR_COUNTRY_SERBIA},
    {384,                CP_STR_COUNTRY_CROATIA},
    {385,              CP_STR_COUNTRY_CROATIA_2},
    {386,               CP_STR_COUNTRY_SLOVENIA},
    {387, CP_STR_COUNTRY_BOSNIA_AND_HERZEGOVINA},
    {389,        CP_STR_COUNTRY_NORTH_MACEDONIA},
    {420,         CP_STR_COUNTRY_CZECH_REPUBLIC},
    {421,               CP_STR_COUNTRY_SLOVAKIA},
    {785,            CP_STR_COUNTRY_MIDDLE_EAST},
    {972,                 CP_STR_COUNTRY_ISRAEL},
};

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

cp_regional_state regional_state;

static const char *country_name(uint16_t code)
{
    for(size_t i = 0; i < sizeof(country_names) / sizeof(country_names[0]); i++)
        if(country_names[i].code == code) return CP_STR(country_names[i].name_id);

    return "";
}

static void list_countries(cp_regional_state *state, const char *path)
{
    state->country_file = cp_settings_read_file(path, &state->country_size);

    for(uint16_t code = 1; code < 1000 && state->country_count < CP_REGIONAL_MAX_COUNTRIES; code++)
    {
        uint16_t pages[1];

        if(!state->country_file || !nls_country_codepages(state->country_file, state->country_size, code, pages, 1))
            continue;

        state->countries[state->country_count++] = code;
    }
}

static void list_layouts(cp_regional_state *state, const char *path)
{
    state->layout_count       = 1;
    state->layout_codes[0][0] = 0;

    size_t   size = 0;
    uint8_t *file = cp_settings_read_file(path, &size);

    if(!file || size < 16 || memcmp(file, "DOS64KBD", 8))
    {
        free(file);
        return;
    }

    unsigned names = file[10] | file[11] << 8;

    for(unsigned i = 0; i < names && 16 + (i + 1) * 16 <= size && state->layout_count < CP_REGIONAL_MAX_LAYOUTS; i++)
    {
        const uint8_t *record = file + 16 + i * 16;
        char           code[9];

        memcpy(code, record, 8);
        code[8] = 0;

        bool seen = false;

        for(unsigned k = 1; k < state->layout_count; k++)
            if(!strcmp(state->layout_codes[k], code)) seen = true;

        if(seen) continue;

        strcpy(state->layout_codes[state->layout_count++], code);
    }

    free(file);

    for(unsigned i = 2; i < state->layout_count; i++)
        for(unsigned k = i; k > 1 && strcmp(state->layout_codes[k - 1], state->layout_codes[k]) > 0; k--)
        {
            char code[9];

            strcpy(code, state->layout_codes[k]);
            strcpy(state->layout_codes[k], state->layout_codes[k - 1]);
            strcpy(state->layout_codes[k - 1], code);
        }
}

static void read_settings(cp_regional_state *state)
{
    char value[64];

    state->country  = 1;
    state->codepage = 437;

    if(config_directive_value(&state->config.original, "COUNTRY", value, sizeof(value)))
    {
        char *comma = strchr(value, ',');

        state->country = (uint16_t)strtoul(value, NULL, 10);

        if(comma && isdigit((unsigned char)comma[1])) state->codepage = (uint16_t)strtoul(comma + 1, NULL, 10);
    }

    long keyb = config_find_command(&state->autoexec.original, "KEYB");

    if(keyb >= 0)
    {
        /* The layout is the word after KEYB's, however the line is written: @, LH or LOADHIGH, blanks before it,
         * or a path to the program. */
        const char *word = state->autoexec.original.lines[keyb];

        while(*word)
        {
            while(*word == ' ' || *word == '\t' || *word == '@') word++;

            size_t      length = strcspn(word, " \t");
            const char *name   = word;

            for(size_t i = 0; i < length; i++)
                if(word[i] == '\\' || word[i] == ':') name = word + i + 1;

            size_t name_length = (size_t)(word + length - name);

            word += length;

            if(name_length >= 4 && toupper((unsigned char)name[0]) == 'K' && toupper((unsigned char)name[1]) == 'E' &&
               toupper((unsigned char)name[2]) == 'Y' && toupper((unsigned char)name[3]) == 'B' &&
               (name_length == 4 || name[4] == '.'))
                break;
        }

        if(*word)
        {
            while(*word == ' ' || *word == '\t') word++;

            size_t length = strcspn(word, " ,\t/");

            if(length < sizeof(state->layout))
            {
                for(size_t i = 0; i < length; i++) state->layout[i] = (char)toupper((unsigned char)word[i]);

                state->layout[length] = 0;
            }
        }
    }

    state->was_country  = state->country;
    state->was_codepage = state->codepage;
    strcpy(state->was_layout, state->layout);
}

bool cp_regional_open_paths(cp_regional_state *state, const char *config, const char *config_backup,
                            const char *autoexec, const char *autoexec_backup, const char *country_sys,
                            const char *keyboard_sys)
{
    cp_regional_close(state);

    bool config_ok   = cp_settings_text_open(&state->config, config, config_backup);
    bool autoexec_ok = cp_settings_text_open(&state->autoexec, autoexec, autoexec_backup);

    read_settings(state);
    list_countries(state, country_sys);
    list_layouts(state, keyboard_sys);
    return config_ok && autoexec_ok;
}

void cp_regional_close(cp_regional_state *state)
{
    free(state->country_file);
    cp_settings_text_close(&state->config);
    cp_settings_text_close(&state->autoexec);
    memset(state, 0, sizeof(*state));
}

void cp_regional_open(sap_handle *h, const cpanel_category *cat)
{
    (void)h;
    (void)cat;

    char boot = 'C';

    const dos64_pib *pib     = dos64_get_pib();
    const char      *program = pib ? pib->program : NULL;

    if(program && isalpha((unsigned char)program[0]) && program[1] == ':') boot = program[0];

    char config[300], config_backup[300], autoexec[300], autoexec_backup[300], country[300], keyboard[300];

    snprintf(config, sizeof(config), "%c:\\CONFIG.SYS", boot);
    snprintf(config_backup, sizeof(config_backup), "%c:\\CONFIG.BAK", boot);
    snprintf(autoexec, sizeof(autoexec), "%c:\\AUTOEXEC.BAT", boot);
    snprintf(autoexec_backup, sizeof(autoexec_backup), "%c:\\AUTOEXEC.BAK", boot);
    snprintf(country, sizeof(country), "%c:\\DOS64\\COUNTRY.SYS", boot);
    snprintf(keyboard, sizeof(keyboard), "%c:\\DOS64\\KEYBOARD.SYS", boot);
    cp_regional_open_paths(&regional_state, config, config_backup, autoexec, autoexec_backup, country, keyboard);
}

static void append_item(char *buffer, size_t capacity, size_t *used, const char *item)
{
    int written = snprintf(buffer + *used, capacity - *used, "%s%s", *used ? "\n" : "", item);

    if(written < 0 || (size_t)written >= capacity - *used) return;

    *used += (size_t)written;
}

static void set_list(sap_object *obj, cp_regional_state *state, const char *items, int selected, int y)
{
    state->list.selected = selected;
    state->list.top      = selected > 5 ? selected - 5 : 0;
    cpanel_set_object(obj, SAP_OBJ_LIST, 0, y + 88, 440, 180, items, (uintptr_t)&state->list, SAP_OBJ_FLAG_SELECTABLE);
}

static int build_country(cp_regional_state *state, sap_object *objs, int y)
{
    size_t used     = 0;
    int    selected = 0;

    for(unsigned i = 0; i < state->country_count; i++)
    {
        char item[64];

        snprintf(item, sizeof(item), "%03u  %s", state->countries[i], country_name(state->countries[i]));
        append_item(state->country_items, sizeof(state->country_items), &used, item);

        if(state->countries[i] == state->country) selected = (int)i;
    }

    if(!state->country_count)
    {
        cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 44, CP_STR(CP_STR_REGIONAL_COUNTRY_UNAVAILABLE), 0,
                          0);
        return 4;
    }

    cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 22, CP_STR(CP_STR_REGIONAL_COUNTRY_LABEL), 0, 0);
    set_list(&objs[4], state, state->country_items, selected, y);
    return 5;
}

static int build_codepage(cp_regional_state *state, sap_object *objs, int y)
{
    state->codepage_count = state->country_file
                                ? nls_country_codepages(state->country_file, state->country_size, state->country,
                                                        state->codepages, CP_REGIONAL_MAX_CODEPAGES)
                                : 0;

    if(state->codepage_count > CP_REGIONAL_MAX_CODEPAGES) state->codepage_count = CP_REGIONAL_MAX_CODEPAGES;

    size_t used     = 0;
    int    selected = 0;

    for(unsigned i = 0; i < state->codepage_count; i++)
    {
        char item[40];

        snprintf(item, sizeof(item), "%u%s", state->codepages[i], i == 0 ? CP_STR(CP_STR_REGIONAL_CODEPAGE_OWN) : "");
        append_item(state->codepage_items, sizeof(state->codepage_items), &used, item);

        if(state->codepages[i] == state->codepage) selected = (int)i;
    }

    if(!state->codepage_count)
    {
        cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 44, CP_STR(CP_STR_REGIONAL_COUNTRY_UNAVAILABLE), 0,
                          0);
        return 4;
    }

    cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 22, CP_STR(CP_STR_REGIONAL_CODEPAGE_LABEL), 0, 0);
    set_list(&objs[4], state, state->codepage_items, selected, y);
    return 5;
}

static int build_keyboard(cp_regional_state *state, sap_object *objs, int y)
{
    size_t used     = 0;
    int    selected = 0;

    append_item(state->layout_items, sizeof(state->layout_items), &used, CP_STR(CP_STR_REGIONAL_LAYOUT_NONE));

    for(unsigned i = 1; i < state->layout_count; i++)
        append_item(state->layout_items, sizeof(state->layout_items), &used, state->layout_codes[i]);

    /* With no layout, the country's usual one is offered only for a country chosen here: a layout of none that
     * was set stays none, or looking at the tab and pressing OK would add a KEYB line. */
    if(!state->layout[0] && state->country != state->was_country)
        for(size_t i = 0; i < sizeof(usual_layouts) / sizeof(usual_layouts[0]); i++)
            if(usual_layouts[i].country == state->country)
                for(unsigned k = 1; k < state->layout_count; k++)
                    if(!strcmp(state->layout_codes[k], usual_layouts[i].layout)) selected = (int)k;

    for(unsigned i = 1; i < state->layout_count && state->layout[0]; i++)
        if(!strcmp(state->layout_codes[i], state->layout)) selected = (int)i;

    cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 22, CP_STR(CP_STR_REGIONAL_KEYBOARD_LABEL), 0, 0);
    set_list(&objs[4], state, state->layout_items, selected, y);
    return 5;
}

int cp_regional_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap)
{
    (void)h;

    if(cap < 5 || tab < CP_REGIONAL_TAB_COUNTRY || tab > CP_REGIONAL_TAB_KEYBOARD) return -1;

    static const int lines[3][3] = {
        { CP_STR_REGIONAL_COUNTRY_LINE1,  CP_STR_REGIONAL_COUNTRY_LINE2,  CP_STR_REGIONAL_COUNTRY_LINE3},
        {CP_STR_REGIONAL_CODEPAGE_LINE1, CP_STR_REGIONAL_CODEPAGE_LINE2, CP_STR_REGIONAL_CODEPAGE_LINE3},
        {CP_STR_REGIONAL_KEYBOARD_LINE1, CP_STR_REGIONAL_KEYBOARD_LINE2, CP_STR_REGIONAL_KEYBOARD_LINE3},
    };
    int y = CP_BODY_Y(cat);

    for(int i = 0; i < 3; i++)
        cpanel_set_object(&objs[i], SAP_OBJ_TEXT, 0, y + i * 18, 460, 16, CP_STR(lines[tab][i]), 0, 0);

    if(tab == CP_REGIONAL_TAB_COUNTRY) return build_country(&regional_state, objs, y);

    if(tab == CP_REGIONAL_TAB_CODEPAGE) return build_codepage(&regional_state, objs, y);

    return build_keyboard(&regional_state, objs, y);
}

void cp_regional_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count)
{
    (void)h;
    (void)cat;

    const sap_list *list = NULL;

    for(int i = 0; i < count; i++)
        if(objs[i].kind == SAP_OBJ_LIST && objs[i].value)
        {
            list = (const sap_list *)objs[i].value;
            break;
        }

    if(!list || list->selected < 0) return;

    int selected = list->selected;

    if(tab == CP_REGIONAL_TAB_COUNTRY && selected < (int)regional_state.country_count)
    {
        uint16_t chosen = regional_state.countries[selected];

        if(chosen != regional_state.country)
        {
            uint16_t pages[1];

            if(nls_country_codepages(regional_state.country_file, regional_state.country_size, chosen, pages, 1))
                regional_state.codepage = pages[0];
        }

        regional_state.country = chosen;
    }
    else if(tab == CP_REGIONAL_TAB_CODEPAGE && selected < (int)regional_state.codepage_count)
        regional_state.codepage = regional_state.codepages[selected];
    else if(tab == CP_REGIONAL_TAB_KEYBOARD && selected < (int)regional_state.layout_count)
        strcpy(regional_state.layout, regional_state.layout_codes[selected]);
}

static bool apply_layout(cp_regional_state *state)
{
    if(!state->layout[0])
    {
        config_remove_command(&state->autoexec.text, "KEYB");
        return true;
    }

    char line[64];

    snprintf(line, sizeof(line), "KEYB %s,%u", state->layout, state->codepage);
    return config_set_command(&state->autoexec.text, "KEYB", line);
}

int cp_regional_apply(sap_handle *h, const cpanel_category *cat)
{
    (void)h;
    (void)cat;

    cp_regional_state *state    = &regional_state;
    bool               regional = state->country != state->was_country || state->codepage != state->was_codepage;

    if((regional || strcmp(state->layout, state->was_layout)) && !apply_layout(state)) return -1;

    if(regional || strcmp(state->layout, state->was_layout))
        if(!cp_settings_autoexec_echo_off(&state->autoexec)) return -1;

    if(regional)
    {
        char value[64], old[64] = "";

        config_directive_value(&state->config.original, "COUNTRY", old, sizeof(old));

        char *file = strchr(old, ',');

        file = file ? strchr(file + 1, ',') : NULL;
        snprintf(value, sizeof(value), "%03u,%u%s", state->country, state->codepage, file ? file : "");

        if(!config_set_directive(&state->config.text, "COUNTRY", value)) return -1;
    }

    if(!cp_settings_text_write(&state->config)) return -1;

    if(!cp_settings_text_write(&state->autoexec)) return -1;

    return 0;
}