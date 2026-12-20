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

#define SETTINGS 256
#define CHANGE   100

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

/** The dialog that changes setting @p i: what it does, then its choices, each explained, or a field. */
static void change(unsigned i)
{
    static configure_choice choices[256];
    const vdm_setting      *s = &vdm_settings[i];
    char                    title[80];

    for(unsigned k = 0; k < s->choice_count && k < 256; k++)
        choices[k] = (configure_choice){s->choices[k].value, s->choices[k].help};

    snprintf(title, sizeof(title), "[%s] %s", s->section, s->name);

    if(configure_setting_dialog(title, s->help, s->default_value, choices, s->choice_count, c.values[i],
                                sizeof(c.values[0]), NULL, NULL))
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