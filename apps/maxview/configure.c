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
 * @brief MAXVIEW's Configure Application dialog: an application's document types, whether it takes parameters, and
 *        its icon set.
 *
 * Laid out as the ViewMAX User Guide's chapter 6 shows it: the application's name and type, Takes parameters, the
 * Icon type window, which shows a set's application and document icons and scrolls through the sets, and eight
 * Documents fields, with Remove, Cancel and Install.
 */

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include <sapphire/control.h>

#include "configure.h"
#include "fs.h"
#include "icons.h"

bool configure_possible(view *v)
{
    item *chosen[1];

    return view_chosen(v, chosen, 1) == 1 && (chosen[0]->kind == ITEM_APPLICATION || chosen[0]->kind == ITEM_DOCUMENT);
}

/** An icon set in the Icon type window: its application and its documents, named under them. */
static void paint_set(ui *u, gfx_rect r, int set)
{
    static const char *const labels[2] = {"application", "files"};

    for(int k = 0; k < 2; k++)
    {
        int cx = r.x + r.w * (1 + 2 * k) / 4, y = r.y + (r.h - 24 - UI_LINE - 4) / 2;

        icons_draw(u->g, set, k == 1, cx - 16, y, false);
        gfx_text(u->g, u->font, cx - (int)strlen(labels[k]) * 4, y + 28, labels[k], strlen(labels[k]), u->theme.text,
                 -1);
    }
}

enum
{
    NAME,
    PARAMETERS,
    ICONS,
    DOCUMENTS,
    REMOVE = DOCUMENTS + APPS_TYPES,
    CANCEL,
    INSTALL,
    COUNT
};

void configure_application(view *v)
{
    item *chosen[1];

    if(!v->apps || !configure_possible(v))
    {
        sap_dialog_alert(v->u->g->h, SAP_ICON_NOTE, "Select the application to configure,\nor one of its documents.", "&OK", 0);
        return;
    }

    view_chosen(v, chosen, 1);

    // The application: the one selected, or the one configured for the document selected.
    app        a       = {.parameters = true, .app_icon = ICONS_GENERIC, .doc_icon = ICONS_GENERIC};
    const app *current = NULL;

    if(chosen[0]->kind == ITEM_DOCUMENT)
    {
        current = apps_for_document(v->apps, chosen[0]->name);

        if(!current)
        {
            sap_dialog_alert(v->u->g->h, SAP_ICON_NOTE,
                     "No application is configured for this\ndocument. Select its application and\nconfigure it.",
                     "&OK", 0);
            return;
        }
    }
    else
    {
        current = apps_find(v->apps, chosen[0]->name, false);

        // One not configured takes what the programs of its type do.
        const app *pattern = current ? NULL : apps_find(v->apps, chosen[0]->name, true);

        if(pattern) a.parameters = pattern->parameters;

        snprintf(a.name, sizeof(a.name), "%s", chosen[0]->name);
    }

    if(current) a = *current;

    if(a.app_icon == APPS_GENERIC) a.app_icon = ICONS_GENERIC;

    // The name, its type apart, as the guide shows it: in the screen's code page, the application selected as the
    // window shows it, by its alias where the code page does not spell its name.
    char named[ITEM_NAME];

    if(chosen[0]->kind == ITEM_DOCUMENT)
        fs_screen_text(a.name, named, sizeof(named));
    else
        snprintf(named, sizeof(named), "%s", chosen[0]->shown);

    char        label[APPS_NAME + 40], stem[APPS_NAME];
    const char *type = items_type(named);
    size_t      n    = *type ? (size_t)(type - named - 1) : strlen(named);

    snprintf(stem, sizeof(stem), "%.*s", (int)n, named);
    snprintf(label, sizeof(label), "Application name:  %-8.40s  %s%s", stem, *type ? "." : "", type);

    // && shows an & in a label.
    char shown[sizeof(label) * 2];
    int  k = 0;

    for(const char *p = label; *p && k < (int)sizeof(shown) - 2; p++)
    {
        if(*p == '&') shown[k++] = '&';

        shown[k++] = *p;
    }

    shown[k] = '\0';

    const char *names[ICONS_SETS];

    for(int i = 0; i < ICONS_SETS; i++) names[i] = icons_name(i);

    ui_field   fields[APPS_TYPES];
    ui_control c[COUNT] = {
        [NAME]       = {UI_TEXT, 16, 14, 0, 16, shown},
        [PARAMETERS] = {UI_CHECK, 168, 40, 180, 16, "&Takes parameters", a.parameters},
        [ICONS]      = {UI_LIST, 16, 66, 234, 132, "Icon type", a.app_icon, 0, 0, NULL, names, ICONS_SETS, a.app_icon,
                        paint_set},
        [REMOVE]     = {UI_BUTTON, 0, 0, 0, 0, "&Remove", 0, current ? 0 : UI_DISABLED},
        [CANCEL]     = {UI_BUTTON, 0, 0, 0, 0, "&Cancel"},
        [INSTALL]    = {UI_BUTTON, 0, 0, 0, 0, "&Install", 0, UI_DEFAULT},
    };

    for(int i = 0; i < APPS_TYPES; i++)
    {
        ui_field_set(&fields[i], i < a.type_count ? a.types[i] : "", 3);
        c[DOCUMENTS + i] =
            (ui_control){UI_FIELD, i ? 344 : 264, 66 + 22 * i, 0, 20, i ? "" : "&Documents:", 0, 0, 0, &fields[i]};
    }

    ui_dialog d = {"Configure Application",
                   418,
                   250,
                   c,
                   COUNT,
                   "Give the types of the documents the\n"
                   "application opens, whether it takes\n"
                   "parameters, and the icons that show\n"
                   "it and its documents; then Install."};

    int chosen_button = ui_dialog_run(v->u, &d);

    if(chosen_button == REMOVE)
        apps_remove(v->apps, a.name);
    else if(chosen_button == INSTALL)
    {
        a.parameters = c[PARAMETERS].value;
        a.app_icon = a.doc_icon = c[ICONS].value == ICONS_GENERIC ? APPS_GENERIC : c[ICONS].value;
        a.type_count            = 0;

        for(int i = 0; i < APPS_TYPES; i++)
        {
            // TXT, .TXT and *.TXT are all the type TXT.
            const char *t = fields[i].text;

            while(*t == '*' || *t == '.' || *t == ' ') t++;

            if(!*t) continue;

            snprintf(a.types[a.type_count], sizeof(a.types[0]), "%.3s", t);

            for(char *p = a.types[a.type_count]; *p; p++) *p = (char)toupper((unsigned char)*p);

            a.type_count++;
        }

        if(!apps_configure(v->apps, &a))
        {
            sap_dialog_alert(v->u->g->h, SAP_ICON_STOP, "MAXVIEW cannot configure more\napplications.", "&OK", 0);
            return;
        }
    }
    else
        return;

    view_draw(v);
}