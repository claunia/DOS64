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
 * @file schemes.c
 * @brief The system theme as MAXVIEW draws it, and the Color Schemes dialog (D269).
 *
 * MAXVIEW keeps no colour schemes of its own: the theme is the system's, read from the host through the
 * bindings (D269), and the dialog sets it for the whole of DOS64. The presets are the default, FreeGEM's
 * classic look and DR DOS 6's eight colour sets, which the host carries.
 */

#include <string.h>

#include <sapphire/control.h>
#include <sapphire/theme.h>

#include "schemes.h"

/** Links @p obj into its parent's child list, after @p prev (NULL for first). */
static void link_child(sap_object *parent, sap_object *obj, sap_object *prev)
{
    obj->next = NULL;

    if(prev)
        prev->next = obj;
    else
        parent->child = obj;

    parent->last = obj;
}

ui_theme ui_theme_from_system(const sap_theme *sys)
{
    /* GEM's lightest dither, density 1: an eighth of the pixels in the foreground. */
    static const sap_pattern lightest = {{0x44, 0x00, 0x11, 0x00, 0x44, 0x00, 0x11, 0x00}};

    ui_theme t;

    t.text      = sys->text;
    t.paper     = sys->paper;
    t.mnemonic  = sys->mnemonic;
    t.highlight = sys->highlight;
    t.shadow    = sys->shadow;

    t.desktop  = (ui_fill){sys->desktop_pattern, sys->desktop_fg, sys->desktop_bg};
    t.face     = (ui_fill){sys->face_pattern, sys->face_fg, sys->face_bg};
    t.title    = (ui_fill){sys->title_pattern, sys->title_fg, sys->title_bg};
    t.inactive = (ui_fill){sys->inactive_pattern, sys->inactive_fg, sys->inactive_bg};
    t.info     = (ui_fill){sys->info_pattern, sys->info_fg, sys->info_bg};
    t.track    = (ui_fill){sys->track_pattern, sys->track_fg, sys->track_bg};

    /* The dialog title bar MAXVIEW derives: the text colour on the paper colour under the lightest dither,
     * which is what ViewMAX's Color scheme — the default theme — had. */
    t.dialog_title = (ui_fill){lightest, sys->text, sys->paper};

    return t;
}

/* ----- The Color Schemes dialog */

/* Button values returned by sap_dialog_run. */
#define BTN_CANCEL 0
#define BTN_OK     1
#define BTN_HELP   2

/** Case-insensitive equality, for matching the selector name against the presets' names. */
static bool same_name(const char *a, const char *b)
{
    while(*a && *b)
    {
        char ca = *a++, cb = *b++;

        if(ca >= 'A' && ca <= 'Z') ca += 'a' - 'A';
        if(cb >= 'A' && cb <= 'Z') cb += 'a' - 'A';
        if(ca != cb) return false;
    }

    return *a == *b;
}

bool schemes_dialog(sap_handle *h)
{
    int count = sap_theme_preset_count(h);

    if(count <= 0) return false;

    /* The preset names, newline-separated, for the list box. */
    static char names[16 * 40];
    names[0] = '\0';

    for(int i = 0; i < count && i < 16; i++)
    {
        const char *name = sap_theme_preset_name(h, i);

        if(!name) break;
        if(i > 0) strcat(names, "\n");
        strcat(names, name);
    }

    /* The current selection: the preset the system theme's selector name names, or none when the theme is
     *  custom. */
    const char *current = sap_theme_name(h);
    int         selected = -1;

    for(int i = 0; i < count && i < 16; i++)
    {
        const char *name = sap_theme_preset_name(h, i);

        if(name && current && same_name(name, current))
        {
            selected = i;
            break;
        }
    }

    /* The dialog as a tree of sap_object's (D344, D402). The host owns the theme during a dialog, so there
     *  is no live preview: the chosen preset is set as the system theme after the dialog closes. */
    static sap_object root, list_obj, btn_help, btn_cancel, btn_ok;
    static sap_list   list_state;

    memset(&list_state, 0, sizeof(list_state));
    list_state.selected = selected;
    list_state.top      = selected > 5 ? selected - 5 : 0;

    memset(&root, 0, sizeof(root));
    root.kind = SAP_OBJ_BOX;
    root.text = "Color Schemes";
    root.w    = 330;
    root.h    = 162;

    sap_object *prev = NULL;

    memset(&list_obj, 0, sizeof(list_obj));
    list_obj.kind  = SAP_OBJ_LIST;
    list_obj.flags = SAP_OBJ_FLAG_SELECTABLE;
    list_obj.x = 24; list_obj.y = 14; list_obj.w = 282; list_obj.h = 134;
    list_obj.text  = names;
    list_obj.value = (uintptr_t)&list_state;
    link_child(&root, &list_obj, prev); prev = &list_obj;

    memset(&btn_help, 0, sizeof(btn_help));
    btn_help.kind  = SAP_OBJ_BUTTON;
    btn_help.flags = SAP_OBJ_FLAG_SELECTABLE;
    btn_help.text  = "?";
    btn_help.w = 24; btn_help.h = 20;
    btn_help.x = 330 - 70 - 70 - 16 - 24 - 8; btn_help.y = 162 - 28;
    btn_help.value = BTN_HELP;
    link_child(&root, &btn_help, prev); prev = &btn_help;

    memset(&btn_cancel, 0, sizeof(btn_cancel));
    btn_cancel.kind  = SAP_OBJ_BUTTON;
    btn_cancel.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT;
    btn_cancel.text  = "&Cancel";
    btn_cancel.w = 70; btn_cancel.h = 20;
    btn_cancel.x = 330 - 70 - 70 - 16; btn_cancel.y = 162 - 28;
    btn_cancel.value = BTN_CANCEL;
    link_child(&root, &btn_cancel, prev); prev = &btn_cancel;

    memset(&btn_ok, 0, sizeof(btn_ok));
    btn_ok.kind  = SAP_OBJ_BUTTON;
    btn_ok.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_DEFAULT | SAP_OBJ_FLAG_EXIT;
    btn_ok.text  = "&OK";
    btn_ok.w = 60; btn_ok.h = 20;
    btn_ok.x = 330 - 60 - 8; btn_ok.y = 162 - 28;
    btn_ok.value = BTN_OK;
    link_child(&root, &btn_ok, prev);

    for(;;)
    {
        int chosen = sap_dialog_run(h, &root);

        if(chosen == BTN_HELP)
        {
            sap_dialog_alert(h, SAP_ICON_READ,
                             "Chooses the system theme — one for the whole of DOS64, used by every Sapphire\n"
                             "program — from the built-in presets: the default, FreeGEM's classic look, and\n"
                             "DR DOS 6's eight colour sets. OK sets it for every program and keeps it in\n"
                             "SAPPHIRE.INI. CONFIGURE's Sapphire theme page edits a custom theme's colours.",
                             "&OK", 0);
            continue;
        }

        if(chosen != BTN_OK || list_state.selected < 0) return false;

        /* Sets the system theme: the host applies it live to every program and persists it to SAPPHIRE.INI. */
        sap_theme   theme;
        const char *name = sap_theme_preset_name(h, list_state.selected);

        if(!name || !sap_theme_preset(h, list_state.selected, &theme)) return false;

        sap_theme_set(h, &theme, name);
        return true;
    }
}
