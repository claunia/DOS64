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
 * @file configure.c
 * @brief CONFIGURE.EXE: a wizard, as DR-DOS's SETUP, that sets DOS64's configuration in CONFIG.SYS and AUTOEXEC.BAT.
 *
 * It reads the configuration the files hold, asks for each setting on a page of its own, which shows what is set now,
 * and writes the files back once the last page is confirmed, each file's old copy kept as .BAK; the files' other
 * lines stay as they were (edit.c). The country and its code page are CONFIG.SYS's COUNTRY=, the keyboard layout
 * AUTOEXEC.BAT's KEYB and the screen's lines its MODE CON LINES=.
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>
#include <nls/country.h>
#include <tui/dos64.h>
#include <tui/tui.h>

#include "edit.h"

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
#define MAX_PAGES     8

static struct
{
    tui_screen  screen;
    char        directory[260];  ///< \DOS64, where COUNTRY.SYS and KEYBOARD.SYS are.
    char        config_path[16], autoexec_path[16], config_backup[16], autoexec_backup[16];
    config_text config, autoexec;

    // What COUNTRY.SYS and KEYBOARD.SYS offer.
    void    *country_file;
    size_t   country_size;
    uint16_t countries[MAX_COUNTRIES];
    char    *country_items[MAX_COUNTRIES];
    unsigned country_count;
    char    *layout_items[MAX_LAYOUTS];
    char     layout_codes[MAX_LAYOUTS][9];
    unsigned layout_count;

    // The configuration: as the files have it, then as chosen.
    uint16_t country, codepage;
    char     layout[9];  ///< KEYB's code, "" for none (the US layout).
    unsigned lines;      ///< 25 or 50.
} c = {.country = 1, .codepage = 437, .lines = 25};

static void usage(void)
{
    printf("Sets DOS64's configuration, as a wizard asking for each setting: the\n"
           "country and code page, the keyboard layout and the screen's lines. It\n"
           "writes them in CONFIG.SYS and AUTOEXEC.BAT, keeping their other lines and\n"
           "their old copies as CONFIG.BAK and AUTOEXEC.BAK.\n\n"
           "CONFIGURE [/MONO]\n\n"
           "  /MONO  Uses no colours.\n");
}

/** Reads a whole file, its length in @p size: NULL when it is not there or memory is short. */
static void *read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");

    if(!f) return NULL;

    fseek(f, 0, SEEK_END);

    long  length = ftell(f);
    void *data   = length > 0 ? malloc((size_t)length) : NULL;

    fseek(f, 0, SEEK_SET);

    if(data && fread(data, 1, (size_t)length, f) != (size_t)length)
    {
        free(data);
        data = NULL;
    }

    fclose(f);
    *size = data ? (size_t)length : 0;
    return data;
}

/** Reads a text file into @p text; one that is not there is an empty text. */
static void read_text(const char *path, config_text *text)
{
    size_t size;
    void  *data = read_file(path, &size);

    if(!config_text_read(text, data ? data : "", size)) config_text_read(text, "", 0);

    free(data);
}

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

    snprintf(path, sizeof(path), "%s\\COUNTRY.SYS", c.directory);
    c.country_file = read_file(path, &c.country_size);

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

    snprintf(path, sizeof(path), "%s\\KEYBOARD.SYS", c.directory);

    uint8_t *file = read_file(path, &size);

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

/** What the files set now. */
static void read_configuration(void)
{
    char value[64];

    if(config_directive_value(&c.config, "COUNTRY", value, sizeof(value)))
    {
        char *comma = strchr(value, ',');

        c.country = (uint16_t)strtoul(value, NULL, 10);

        if(comma && isdigit((unsigned char)comma[1])) c.codepage = (uint16_t)strtoul(comma + 1, NULL, 10);
    }

    long keyb = config_find_command(&c.autoexec, "KEYB");

    if(keyb >= 0)
    {
        // KEYB xx[,...]: the code is the first word after the program.
        const char *line = c.autoexec.lines[keyb];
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

    long mode = config_find_command(&c.autoexec, "MODE");

    if(mode >= 0)
    {
        const char *lines = strstr(c.autoexec.lines[mode], "LINES=");

        if(!lines) lines = strstr(c.autoexec.lines[mode], "lines=");

        if(lines && strtoul(lines + 6, NULL, 10) >= 43) c.lines = 50;
    }
}

/// The pages. Each returns what the user pressed: NEXT, BACK or CANCEL.

enum
{
    NEXT = 1,
    BACK,
    CANCEL,
};

/** A page's buttons, at its foot: < Back, Next >, Cancel; the first page has no Back. */
static unsigned buttons(tui_control *controls, unsigned at, int rows, bool first, const char *next)
{
    controls[at++] = (tui_control){
        .kind = TUI_BUTTON, .row = rows - 3, .column = 4, .label = "&Back", .id = BACK, .disabled = first};
    controls[at++] =
        (tui_control){.kind = TUI_BUTTON, .row = rows - 3, .column = 18, .label = next, .id = NEXT, .is_default = true};
    controls[at++] = (tui_control){
        .kind = TUI_BUTTON, .row = rows - 3, .column = 34, .label = "Cancel", .id = CANCEL, .is_cancel = true};
    return at;
}

/** A page with a list to choose from: the item chosen in @p selected. */
static int list_page(const char *title, const char *text, char *const *items, unsigned count, int *selected, bool first)
{
    tui_control controls[8];
    unsigned    n    = 0;
    int         rows = 20;

    controls[n++] = (tui_control){.kind = TUI_LABEL, .row = 1, .column = 2, .label = text};
    controls[n++] = (tui_control){.kind     = TUI_LIST,
                                  .row      = 3,
                                  .column   = 2,
                                  .width    = 52,
                                  .height   = rows - 8,
                                  .items    = (const char *const *)items,
                                  .count    = count,
                                  .selected = *selected,
                                  // The chosen item in view, as the list does not scroll to it itself.
                                  .top      = *selected > rows - 11 ? *selected - (rows - 11) : 0};
    n             = buttons(controls, n, rows, first, "&Next");

    tui_dialog dialog = {.title    = title,
                         .row      = -1,
                         .column   = -1,
                         .rows     = rows,
                         .columns  = 58,
                         .controls = controls,
                         .count    = n,
                         .focus    = 1};
    int        r      = tui_dialog_run(&c.screen, &dialog);

    *selected = controls[1].selected;
    return r < 0 ? CANCEL : r;
}

static int country_page(void)
{
    int selected = 0;

    for(unsigned i = 0; i < c.country_count; i++)
        if(c.countries[i] == c.country) selected = (int)i;

    if(!c.country_count)
    {
        tui_message(&c.screen, "Country", "COUNTRY.SYS cannot be read: the country stays as it is.", "OK", true);
        return NEXT;
    }

    int r = list_page("Country", "The country, for dates, times, numbers and sorting:", c.country_items,
                      c.country_count, &selected, true);

    if(r == NEXT)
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

static int codepage_page(void)
{
    uint16_t pages[16];
    char    *items[16];
    unsigned count = c.country_file ? nls_country_codepages(c.country_file, c.country_size, c.country, pages, 16) : 0;
    int      selected = 0;

    if(count > 16) count = 16;

    if(!count) return NEXT;

    for(unsigned i = 0; i < count; i++)
    {
        char item[32];

        snprintf(item, sizeof(item), "%u%s", pages[i], i == 0 ? "  (the country's own)" : "");
        items[i] = strdup(item);

        if(pages[i] == c.codepage) selected = (int)i;
    }

    int r = list_page("Code page", "The code page, the characters text is written in:", items, count, &selected, false);

    if(r == NEXT) c.codepage = pages[selected];

    for(unsigned i = 0; i < count; i++) free(items[i]);

    return r;
}

static int keyboard_page(void)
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

    int r = list_page("Keyboard", "The keyboard layout, which KEYB installs:", c.layout_items, c.layout_count,
                      &selected, false);

    if(r == NEXT) strcpy(c.layout, c.layout_codes[selected]);

    return r;
}

static int screen_page(void)
{
    tui_control controls[8];
    unsigned    n    = 0;
    int         rows = 12;

    controls[n++] = (tui_control){.kind = TUI_LABEL, .row = 1, .column = 2, .label = "The screen's lines:"};
    controls[n++] = (tui_control){.kind    = TUI_RADIO,
                                  .row     = 3,
                                  .column  = 4,
                                  .label   = "&25 lines of 80 columns",
                                  .checked = c.lines != 50,
                                  .group   = 1};
    controls[n++] = (tui_control){.kind    = TUI_RADIO,
                                  .row     = 4,
                                  .column  = 4,
                                  .label   = "&50 lines of 80 columns",
                                  .checked = c.lines == 50,
                                  .group   = 1};
    n             = buttons(controls, n, rows, false, "&Next");

    tui_dialog dialog = {.title    = "Screen",
                         .row      = -1,
                         .column   = -1,
                         .rows     = rows,
                         .columns  = 58,
                         .controls = controls,
                         .count    = n,
                         .focus    = c.lines == 50 ? 2 : 1};
    int        r      = tui_dialog_run(&c.screen, &dialog);

    if(r == NEXT) c.lines = controls[2].checked ? 50 : 25;

    return r < 0 ? CANCEL : r;
}

/** The last page: what will be written, and Write. */
static int summary_page(void)
{
    char        text[6][80];
    tui_control controls[12];
    unsigned    n    = 0;
    int         rows = 16;
    const char *name = country_name(c.country);

    snprintf(text[0], sizeof(text[0]), "These settings will be written:");
    snprintf(text[1], sizeof(text[1]), "  Country:    %03u %s", c.country, name ? name : "");
    snprintf(text[2], sizeof(text[2]), "  Code page:  %u", c.codepage);
    snprintf(text[3], sizeof(text[3]), "  Keyboard:   %s", c.layout[0] ? c.layout : "US");
    snprintf(text[4], sizeof(text[4]), "  Screen:     %u lines", c.lines);
    snprintf(text[5], sizeof(text[5]), "They take effect when DOS64 starts again.");

    for(int i = 0; i < 6; i++)
        controls[n++] = (tui_control){.kind = TUI_LABEL, .row = 1 + i + (i == 5), .column = 2, .label = text[i]};

    n = buttons(controls, n, rows, false, "&Write");

    tui_dialog dialog = {.title    = "Configuration",
                         .row      = -1,
                         .column   = -1,
                         .rows     = rows,
                         .columns  = 58,
                         .controls = controls,
                         .count    = n,
                         .focus    = (int)n - 2};
    int        r      = tui_dialog_run(&c.screen, &dialog);

    return r < 0 ? CANCEL : r;
}

/** Writes @p text to @p path, the old file kept as @p backup: false when it cannot. */
static bool write_text(const char *path, const char *backup, const config_text *text)
{
    size_t length;
    char  *data = config_text_write(text, &length);

    if(!data) return false;

    dos64_delete(backup);
    dos64_rename(path, backup);

    FILE *f  = fopen(path, "wb");
    bool  ok = f && fwrite(data, 1, length, f) == length;

    if(f && fclose(f)) ok = false;

    free(data);
    return ok;
}

/** Puts the choices in the files' texts. */
static void apply(void)
{
    char value[64], old[64] = "";
    char line[64];

    // COUNTRY=ccc,cp[,file]: a file the line named stays.
    config_directive_value(&c.config, "COUNTRY", old, sizeof(old));

    char *file = strchr(old, ',');

    file = file ? strchr(file + 1, ',') : NULL;
    snprintf(value, sizeof(value), "%03u,%u%s", c.country, c.codepage, file ? file : "");
    config_set_directive(&c.config, "COUNTRY", value);

    if(c.layout[0])
    {
        snprintf(line, sizeof(line), "KEYB %s,%u", c.layout, c.codepage);
        config_set_command(&c.autoexec, "KEYB", line);
    }
    else
        config_remove_command(&c.autoexec, "KEYB");

    if(c.lines == 50)
        config_set_command(&c.autoexec, "MODE", "MODE CON LINES=50");
    else
        config_remove_command(&c.autoexec, "MODE");
}

static void locate(const char *program)
{
    const char *slash = strrchr(program, '\\');

    if(slash)
        snprintf(c.directory, sizeof(c.directory), "%.*s", (int)(slash - program), program);
    else
        snprintf(c.directory, sizeof(c.directory), "C:\\DOS64");

    // The files are on the drive DOS64 started from, COMMAND.COM's.
    const char *comspec = getenv("COMSPEC");
    char drive = comspec && isalpha((unsigned char)comspec[0]) && comspec[1] == ':' ? comspec[0] : c.directory[0];

    snprintf(c.config_path, sizeof(c.config_path), "%c:\\CONFIG.SYS", drive);
    snprintf(c.autoexec_path, sizeof(c.autoexec_path), "%c:\\AUTOEXEC.BAT", drive);
    snprintf(c.config_backup, sizeof(c.config_backup), "%c:\\CONFIG.BAK", drive);
    snprintf(c.autoexec_backup, sizeof(c.autoexec_backup), "%c:\\AUTOEXEC.BAK", drive);
}

int main(int argc, char **argv)
{
    bool mono = false;

    for(int i = 1; i < argc; i++)
    {
        if(!strcmp(argv[i], "/?"))
        {
            usage();
            return 0;
        }

        if(!dos64_stricmp(argv[i], "/MONO"))
            mono = true;
        else
        {
            printf("CONFIGURE: invalid switch - %s\n", argv[i]);
            return 1;
        }
    }

    locate(dos64_get_pib()->program);
    read_text(c.config_path, &c.config);
    read_text(c.autoexec_path, &c.autoexec);
    read_configuration();
    list_countries();
    list_layouts();

    if(!tui_dos64_open(&c.screen, mono ? &tui_theme_mono : &tui_theme_dos))
    {
        printf("CONFIGURE: the screen cannot be used\n");
        return 1;
    }

    int (*pages[])(void) = {country_page, codepage_page, keyboard_page, screen_page, summary_page};
    int page = 0, count = (int)(sizeof(pages) / sizeof(pages[0])), result = 1;

    while(page >= 0 && page < count)
    {
        tui_fill(&c.screen, (tui_rect){0, 0, (int)c.screen.rows, (int)c.screen.columns}, ' ', c.screen.theme->desktop);
        tui_text(&c.screen, 0, 0, (int)c.screen.columns, " DOS64 Configuration", c.screen.theme->menu_bar, true);
        tui_status(&c.screen, "Enter=Next  Esc=Cancel");
        c.screen.backend.cursor(c.screen.backend.context, 0, 0, false);

        int r = pages[page]();

        if(r == CANCEL) break;

        page += r == BACK ? -1 : 1;
    }

    if(page == count)
    {
        apply();

        bool ok = write_text(c.config_path, c.config_backup, &c.config) &&
                  write_text(c.autoexec_path, c.autoexec_backup, &c.autoexec);

        tui_dos64_close(&c.screen);

        if(ok)
            printf("CONFIGURE: %s and %s written; the settings take effect when DOS64 starts again.\n", c.config_path,
                   c.autoexec_path);
        else
            printf("CONFIGURE: the files cannot be written\n");

        result = ok ? 0 : 1;
    }
    else
    {
        tui_dos64_close(&c.screen);
        printf("CONFIGURE: nothing was changed\n");
    }

    return result;
}