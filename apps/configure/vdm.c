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
 * @file vdm.c
 * @brief CONFIGURE's VDM category: every setting the VDM has, VDM.INI's value or its default, each changed with its
 * help in view.
 *
 * VDM.EXE /SETTINGS lists the settings, with their sections, types, defaults, values and help, which CONFIGURE reads
 * at start-up. A setting VDM.INI does not give has DOSBox Staging's default; one set back to its default loses its
 * line.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>
#include <tui/tui.h>

#include "configure.h"

#define SETTINGS   400
#define HELP_LINES 80
#define CHANGE     100
#define DEFAULT    101

typedef struct
{
    char  section[24], name[40], type[8];
    char *default_value, *values, *help;  ///< From malloc; values separated by |, empty for any.
    char  value[128], was[128];
    bool  in_ini;  ///< VDM.INI sets it.
} setting;

static struct
{
    setting  settings[SETTINGS];
    unsigned count;
    char    *items[SETTINGS];
    char     labels[SETTINGS][80];
    int      selected;
    bool     listed;  ///< VDM.EXE listed its settings.
} c;

/**
 * Joins the lines of each paragraph of @p text, which DOSBox breaks at 80 columns, to break them again at the
 * dialog's width: blank lines and lines that start with a blank, as a list's, stay where they are.
 */
static void join_paragraphs(char *text)
{
    for(char *p = text; *p; p++)
        if(*p == '\n' && p > text && p[-1] != '\n' && p[1] && p[1] != '\n' && p[1] != ' ') *p = ' ';
}

/** Copies @p text, its \n and \\ escapes turned back into line ends and backslashes. */
static char *unescape(const char *text)
{
    char *out = malloc(strlen(text) + 1), *o = out;

    if(!out) return NULL;

    for(; *text; text++)
        if(*text == '\\' && text[1] == 'n')
            *o++ = '\n', text++;
        else if(*text == '\\' && text[1] == '\\')
            *o++ = '\\', text++;
        else
            *o++ = *text;

    *o = 0;
    return out;
}

/** Runs VDM.EXE /SETTINGS and reads what it lists. */
static void list_settings(void)
{
    char vdm[300], file[300], arguments[320], line[4096], section[24] = "";

    snprintf(vdm, sizeof(vdm), "%s\\VDM\\VDM.EXE", configure.directory);
    snprintf(file, sizeof(file), "%c:\\VDMSET.$$$", configure.boot);
    snprintf(arguments, sizeof(arguments), "/SETTINGS %s", file);

    if(dos64_exec(vdm, arguments, NULL, 0) != 0) return;

    FILE *in = fopen(file, "r");

    if(!in) return;

    while(fgets(line, sizeof(line), in) && c.count < SETTINGS)
    {
        line[strcspn(line, "\r\n")] = 0;

        if(line[0] == '[')
        {
            snprintf(section, sizeof(section), "%.*s", (int)strcspn(line + 1, "]"), line + 1);
            continue;
        }

        char *fields[5] = {0}, *p = line;

        for(int f = 0; f < 5 && p; f++)
        {
            fields[f] = p;
            p         = strchr(p, '\t');

            if(p) *p++ = 0;
        }

        // DOSBox's [autoexec] is not listed; neither is a line that is not whole.
        if(!fields[4]) continue;

        setting *s = &c.settings[c.count++];

        snprintf(s->section, sizeof(s->section), "%s", section);
        snprintf(s->name, sizeof(s->name), "%s", fields[0]);
        snprintf(s->type, sizeof(s->type), "%s", fields[1]);
        s->default_value = unescape(fields[2]);
        s->values        = unescape(fields[3]);
        s->help          = unescape(fields[4]);

        if(s->help) join_paragraphs(s->help);
    }

    fclose(in);
    dos64_delete(file);
    c.listed = c.count > 0;
}

static void label(unsigned i)
{
    const setting *s = &c.settings[i];

    snprintf(c.labels[i], sizeof(c.labels[0]), "%c [%s] %s = %s", s->in_ini ? '*' : ' ', s->section, s->name, s->value);
    c.items[i] = c.labels[i];
}

static void read(void)
{
    list_settings();

    for(unsigned i = 0; i < c.count; i++)
    {
        setting *s = &c.settings[i];

        s->in_ini = config_ini_value(configure_original(FILE_VDM), s->section, s->name, s->value, sizeof(s->value));

        if(!s->in_ini) snprintf(s->value, sizeof(s->value), "%s", s->default_value ? s->default_value : "");

        strcpy(s->was, s->value);
        label(i);
    }
}

static bool listed(void) { return c.listed; }

/** Splits @p text into lines of at most @p width columns, in @p lines: their number. */
static unsigned wrap(const char *text, unsigned width, char lines[][72], unsigned max)
{
    unsigned count = 0;

    while(*text && count < max)
    {
        size_t length = strcspn(text, "\n"), cut = length;

        if(cut > width)
        {
            cut = width;

            while(cut && text[cut] != ' ') cut--;

            if(!cut) cut = width;
        }

        snprintf(lines[count++], 72, "%.*s", (int)cut, text);
        text += cut;

        if(*text == ' ' || *text == '\n') text++;
    }

    return count;
}

/** The dialog that changes setting @p i: its help, then its values or a field. */
static void change(unsigned i)
{
    static char  help[HELP_LINES][72];
    static char *help_items[HELP_LINES], *value_items[64];
    static char  value_copies[64][40];
    setting     *s           = &c.settings[i];
    unsigned     lines       = wrap(s->help && *s->help ? s->help : "No help is given.", 66, help, HELP_LINES);
    unsigned     value_count = 0;
    int          chosen      = 0;
    char         typed[sizeof(s->value)], title[80];

    for(unsigned l = 0; l < lines; l++) help_items[l] = help[l];

    // The values it takes, or a field when it takes any.
    for(const char *v = s->values; v && *v && value_count < 64;)
    {
        size_t length = strcspn(v, "|");

        snprintf(value_copies[value_count], sizeof(value_copies[0]), "%.*s", (int)length, v);

        if(!dos64_stricmp(value_copies[value_count], s->value)) chosen = (int)value_count;

        value_items[value_count] = value_copies[value_count];
        value_count++;
        v += length + (v[length] == '|');
    }

    snprintf(typed, sizeof(typed), "%s", s->value);
    snprintf(title, sizeof(title), "[%s] %s", s->section, s->name);

    char default_text[160];

    snprintf(default_text, sizeof(default_text), "Default: %s", s->default_value ? s->default_value : "");

    tui_control controls[] = {
        {.kind   = TUI_LIST,
         .row    = 1,
         .column = 2,
         .width  = 70,
         .height = 10,
         .items  = (const char *const *)help_items,
         .count  = lines},
        {.kind = TUI_LABEL, .row = 11, .column = 2, .label = default_text},
        {.kind = TUI_LABEL, .row = 13, .column = 2, .label = "&Value:"},
        value_count ? (tui_control){.kind     = TUI_LIST,
         .row      = 13,
         .column   = 12,
         .width    = 40,
         .height   = 5,
         .items    = (const char *const *)value_items,
         .count    = value_count,
         .selected = chosen,
         .top      = chosen > 2 ? chosen - 2 : 0}
                    : (tui_control){.kind   = TUI_FIELD,
         .row    = 13,
         .column = 12,
         .width  = 58,
         .text   = typed,
         .size   = sizeof(typed)},
        {.kind = TUI_BUTTON, .row = 19, .column = 4, .label = "OK", .id = 1, .is_default = true},
        {.kind = TUI_BUTTON, .row = 19, .column = 16, .label = "&Default", .id = DEFAULT},
        {.kind = TUI_BUTTON, .row = 19, .column = 32, .label = "Cancel", .id = 0, .is_cancel = true},
    };
    tui_dialog dialog = {.title    = title,
                         .row      = -1,
                         .column   = -1,
                         .rows     = 22,
                         .columns  = 76,
                         .controls = controls,
                         .count    = sizeof(controls) / sizeof(controls[0]),
                         .focus    = 3};
    int        r      = tui_dialog_run(&configure.screen, &dialog);

    if(r == DEFAULT)
        snprintf(s->value, sizeof(s->value), "%s", s->default_value ? s->default_value : "");
    else if(r == 1)
        snprintf(s->value, sizeof(s->value), "%s", value_count ? value_copies[controls[3].selected] : typed);
    else
        return;

    label(i);
}

static int settings_page(bool first)
{
    for(;;)
    {
        tui_control controls[24];
        unsigned    n        = 0;
        int         explains = configure_explain(
            controls, &n, 1,
            "The VDM runs DOS programs on an emulated PC, built on DOSBox Staging: these are its settings, VDM.INI's "
            "marked *, the others at their defaults. Change shows what a setting does. A program may override them "
            "in \\DOS64\\VDM\\PROGRAMS\\NAME.INI or NAME.VDM beside it.");
        int top    = 1 + explains + 1;
        int height = 16 - top;

        controls[n++] = (tui_control){.kind = TUI_LABEL, .row = top, .column = 2, .label = "&Settings:"};
        unsigned list = n;
        controls[n++] = (tui_control){.kind     = TUI_LIST,
                                      .row      = top + 1,
                                      .column   = 2,
                                      .width    = 70,
                                      .height   = height,
                                      .items    = (const char *const *)c.items,
                                      .count    = c.count,
                                      .selected = c.selected,
                                      .top      = c.selected > height - 3 ? c.selected - (height - 3) : 0};
        controls[n++] =
            (tui_control){.kind = TUI_BUTTON, .row = top + height + 2, .column = 50, .label = "&Change", .id = CHANGE};
        n = configure_buttons(controls, n, top + height + 2, first, "&Next");

        int r = configure_run("VDM settings", controls, n, top + height + 5, (int)list);

        c.selected = controls[list].selected;

        if(r != CHANGE) return r;

        change((unsigned)c.selected);
    }
}

/** VDM.INI's lines for the settings that changed: none for one at its default. */
static void apply(void)
{
    config_text *ini = configure_text(FILE_VDM);

    for(unsigned i = 0; i < c.count; i++)
    {
        const setting *s = &c.settings[i];

        if(!strcmp(s->value, s->was)) continue;

        if(s->default_value && !dos64_stricmp(s->value, s->default_value))
            config_ini_remove(ini, s->section, s->name);
        else
            config_ini_set(ini, s->section, s->name, s->value);
    }
}

static const configure_page pages[] = {
    {"VDM settings", settings_page, listed},
};

const configure_subject configure_vdm = {"VDM", read, apply, pages, sizeof(pages) / sizeof(pages[0])};