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
 * @brief CONFIGURE's VDM category: every setting the VDM has, VDM.INI's value or its default, each changed with what
 * it does and what each of its choices does in view.
 *
 * The settings are vdmtable.c's, made from what VDM /SETTINGS lists (D263). A setting VDM.INI does not give has
 * DOSBox Staging's default; one set back to its default loses its line.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>
#include <tui/tui.h>

#include "configure.h"
#include "vdmtable.h"

#define SETTINGS   256
#define HELP_LINES 80
#define CHANGE     100
#define DEFAULT    101

static struct
{
    char     values[SETTINGS][128], was[SETTINGS][128];
    bool     in_ini[SETTINGS];  ///< VDM.INI sets it.
    char    *items[SETTINGS];
    char     labels[SETTINGS][80];
    unsigned count;
    int      selected;
} c;

static void label(unsigned i)
{
    const vdm_setting *s = &vdm_settings[i];

    snprintf(c.labels[i], sizeof(c.labels[0]), "%c [%s] %s = %s", c.in_ini[i] ? '*' : ' ', s->section, s->name,
             c.values[i]);
    c.items[i] = c.labels[i];
}

static void read(void)
{
    c.count = vdm_setting_count < SETTINGS ? vdm_setting_count : SETTINGS;

    for(unsigned i = 0; i < c.count; i++)
    {
        const vdm_setting *s = &vdm_settings[i];

        c.in_ini[i] =
            config_ini_value(configure_original(FILE_VDM), s->section, s->name, c.values[i], sizeof(c.values[0]));

        if(!c.in_ini[i]) snprintf(c.values[i], sizeof(c.values[0]), "%s", s->default_value);

        strcpy(c.was[i], c.values[i]);
        label(i);
    }
}

/**
 * Splits @p text into lines of at most @p width columns, in @p lines: their number. The lines of a paragraph, which
 * DOSBox breaks at 80 columns, are joined first; blank lines and those that start with a blank, as a list's, stay.
 */
static unsigned wrap(const char *text, unsigned width, char lines[][72], unsigned max)
{
    char    *joined = strdup(text ? text : "");
    unsigned count  = 0;

    if(!joined) return 0;

    for(char *p = joined; *p; p++)
        if(*p == '\n' && p > joined && p[-1] != '\n' && p[1] && p[1] != '\n' && p[1] != ' ') *p = ' ';

    for(const char *t = joined; *t && count < max;)
    {
        size_t length = strcspn(t, "\n"), cut = length;

        if(cut > width)
        {
            cut = width;

            while(cut && t[cut] != ' ') cut--;

            if(!cut) cut = width;
        }

        snprintf(lines[count++], 72, "%.*s", (int)cut, t);
        t += cut;

        if(*t == ' ' || *t == '\n') t++;
    }

    free(joined);
    return count;
}

/** What the Change dialog's explanation of a choice draws: the setting, and its list of choices. */
typedef struct
{
    const vdm_setting *setting;
    const tui_control *list;
} choice_view;

/** Draws what the choice the list has highlighted does, as it moves. */
static void paint_choice(tui_screen *screen, int row, int column, int width, int height, void *context)
{
    const choice_view *view = context;
    const tui_theme   *t    = screen->theme;
    char               lines[8][72];
    const vdm_choice  *choice = &view->setting->choices[view->list->selected];
    unsigned           count  = wrap(choice->help, (unsigned)width, lines, height < 8 ? (unsigned)height : 8);

    tui_fill(screen, (tui_rect){row, column, height, width}, ' ', t->dialog);

    for(unsigned l = 0; l < count; l++) tui_text(screen, row + (int)l, column, width, lines[l], t->dialog, true);
}

/** The dialog that changes setting @p i: what it does, then its choices, each explained, or a field. */
static void change(unsigned i)
{
    static char        help[HELP_LINES][72];
    static char       *help_items[HELP_LINES], *choice_items[256];
    const vdm_setting *s      = &vdm_settings[i];
    unsigned           lines  = wrap(s->help && *s->help ? s->help : "No help is given.", 66, help, HELP_LINES);
    int                chosen = 0;
    char               typed[sizeof(c.values[0])], title[80], default_text[160];

    for(unsigned l = 0; l < lines; l++) help_items[l] = help[l];

    for(unsigned k = 0; k < s->choice_count && k < 256; k++)
    {
        choice_items[k] = (char *)s->choices[k].value;

        if(!dos64_stricmp(s->choices[k].value, c.values[i])) chosen = (int)k;
    }

    snprintf(typed, sizeof(typed), "%s", c.values[i]);
    snprintf(title, sizeof(title), "[%s] %s", s->section, s->name);
    snprintf(default_text, sizeof(default_text), "Default: %s", s->default_value);

    tui_control controls[] = {
        {.kind   = TUI_LIST,
         .row    = 1,
         .column = 2,
         .width  = 70,
         .height = 7,
         .items  = (const char *const *)help_items,
         .count  = lines},
        {.kind = TUI_LABEL, .row = 8, .column = 2, .label = default_text},
        {.kind = TUI_LABEL, .row = 10, .column = 2, .label = "&Value:"},
        s->choice_count ? (tui_control){.kind     = TUI_LIST,
         .row      = 10,
         .column   = 12,
         .width    = 40,
         .height   = 5,
         .items    = (const char *const *)choice_items,
         .count    = s->choice_count,
         .selected = chosen,
         .top      = chosen > 2 ? chosen - 2 : 0}
                        : (tui_control){.kind   = TUI_FIELD,
         .row    = 10,
         .column = 12,
         .width  = 58,
         .text   = typed,
         .size   = sizeof(typed)},
        {.kind = TUI_CANVAS, .row = 15, .column = 4, .width = 68, .height = 3},
        {.kind = TUI_BUTTON, .row = 19, .column = 4, .label = "OK", .id = 1, .is_default = true},
        {.kind = TUI_BUTTON, .row = 19, .column = 16, .label = "&Default", .id = DEFAULT},
        {.kind = TUI_BUTTON, .row = 19, .column = 32, .label = "Cancel", .id = 0, .is_cancel = true},
    };
    choice_view view = {s, &controls[3]};

    // The choice's explanation, under the list, follows the highlight.
    if(s->choice_count)
    {
        controls[4].paint   = paint_choice;
        controls[4].context = &view;
    }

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
        snprintf(c.values[i], sizeof(c.values[0]), "%s", s->default_value);
    else if(r == 1)
        snprintf(c.values[i], sizeof(c.values[0]), "%s",
                 s->choice_count ? s->choices[controls[3].selected].value : typed);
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
            "marked *, the others at their defaults. Change shows what a setting and each of its choices do. A "
            "program may override them in \\DOS64\\VDM\\PROGRAMS\\NAME.INI or NAME.VDM beside it.");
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
        const vdm_setting *s = &vdm_settings[i];

        if(!strcmp(c.values[i], c.was[i])) continue;

        if(!dos64_stricmp(c.values[i], s->default_value))
            config_ini_remove(ini, s->section, s->name);
        else
            config_ini_set(ini, s->section, s->name, c.values[i]);
    }
}

static const configure_page pages[] = {
    {"VDM settings", settings_page, NULL},
};

const configure_subject configure_vdm = {"VDM", read, apply, pages, sizeof(pages) / sizeof(pages[0])};