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
 * @file schemes.c
 * @brief MAXVIEW's colour schemes: DR DOS 6's colour sets in GEM's colours and fill patterns, GEM's palette, and
 *        the Color Schemes dialog.
 *
 * The eight colour sets are those DR DOS 6's VIEWMAX.INI defines, in GEM's VDI terms: a foreground and a background
 * colour, an interior and a style. The patterns and the palette were measured from ViewMAX running on VGA.
 */

#include <string.h>

#include <sapphire/control.h>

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

void schemes_defaults(scheme_list *l)
{
    static const scheme sets[] = {
        {"Monochrome", {1, 0, 2, 5}, {0, 0, 2, 4},  {1, 0, 2, 4}, {1, 0, 2, 4},  {1, 0, 2, 2}, {0, 0, 2, 4}},
        {     "Color", {4, 5, 2, 5}, {8, 0, 2, 4},  {5, 0, 2, 4}, {4, 8, 2, 4},  {5, 8, 2, 2}, {5, 8, 2, 4}},
        {"LCD/Plasma", {0, 1, 2, 5}, {0, 1, 1, 0},  {1, 0, 2, 4}, {0, 0, 1, 0},  {1, 0, 2, 2}, {0, 0, 1, 0}},
        {    "Bright", {2, 0, 1, 0}, {5, 0, 1, 0},  {6, 0, 1, 0}, {6, 6, 1, 0},  {5, 5, 1, 0}, {3, 0, 1, 0}},
        {    "Pastel", {3, 0, 2, 4}, {6, 0, 2, 4},  {5, 0, 2, 4}, {5, 0, 2, 4},  {0, 6, 2, 4}, {3, 0, 2, 4}},
        {   "Pasture", {3, 6, 2, 4}, {3, 5, 2, 4},  {3, 6, 2, 4}, {5, 3, 2, 4},  {3, 6, 2, 4}, {3, 6, 2, 4}},
        {      "Trad", {7, 5, 2, 4}, {2, 0, 2, 4}, {11, 0, 2, 4}, {4, 2, 2, 4}, {11, 0, 2, 4}, {6, 4, 2, 4}},
        {    "Sunset", {2, 2, 2, 2}, {6, 6, 2, 4},  {6, 2, 2, 4}, {2, 6, 2, 1},  {6, 6, 2, 5}, {2, 6, 2, 4}},
    };

    memset(l, 0, sizeof(*l));
    memcpy(l->sets, sets, sizeof(sets));
    l->count   = (int)(sizeof(sets) / sizeof(sets[0]));
    l->current = 1;
}

uint8_t schemes_colour(int vdi)
{
    // GEM's colours: white, black, the six full ones, the greys, then the six dark ones.
    static const uint8_t colours[16] = {GFX_WHITE,      GFX_BLACK,      GFX_LIGHT_RED, GFX_LIGHT_GREEN,
                                        GFX_LIGHT_BLUE, GFX_LIGHT_CYAN, GFX_YELLOW,    GFX_LIGHT_MAGENTA,
                                        GFX_LIGHT_GRAY, GFX_DARK_GRAY,  GFX_RED,       GFX_GREEN,
                                        GFX_BLUE,       GFX_CYAN,       GFX_BROWN,     GFX_MAGENTA};

    return colours[vdi & 15];
}

const sap_pattern *schemes_pattern(int style)
{
    // GEM's dither patterns, from an eighth of the pixels in the foreground to all of them.
    static const sap_pattern patterns[8] = {
        {{0x44, 0x00, 0x11, 0x00, 0x44, 0x00, 0x11, 0x00}}, {{0x00, 0x55, 0x00, 0x55, 0x00, 0x55, 0x00, 0x55}},
        {{0x55, 0x88, 0x55, 0x22, 0x55, 0x88, 0x55, 0x22}}, {{0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55}},
        {{0xAA, 0x77, 0xAA, 0xDD, 0xAA, 0x77, 0xAA, 0xDD}}, {{0xFF, 0xAA, 0xFF, 0xAA, 0xFF, 0xAA, 0xFF, 0xAA}},
        {{0xBB, 0xFF, 0xEE, 0xFF, 0xBB, 0xFF, 0xEE, 0xFF}}, {{0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
    };

    if(style < 1) style = 1;
    if(style > 8) style = 8;

    return &patterns[style - 1];
}

ui_fill schemes_fill(scheme_fill f)
{
    ui_fill out = {SAP_PATTERN_SOLID, schemes_colour(f.foreground), schemes_colour(f.background)};

    // Hollow is GEM's colour 0, white; hatches, which no set uses, are taken as patterns.
    if(f.interior == SCHEME_HOLLOW)
        out.foreground = schemes_colour(0);
    else if(f.interior != SCHEME_SOLID)
        out.pattern = *schemes_pattern(f.style);

    return out;
}

void schemes_apply(const scheme *s, ui_theme *t)
{
    t->title    = schemes_fill(s->title);
    t->info     = schemes_fill(s->info);
    t->inactive = schemes_fill(s->inactive);
    t->desktop  = schemes_fill(s->desktop);
    t->track    = schemes_fill(s->track);
    t->face     = schemes_fill(s->face);
}

void schemes_palette(uint8_t rgb[16][3])
{
    // GEM's palette on VGA: full colours at full brightness, dark ones and the light grey at two thirds, as the
    // standard palette has them, and the dark grey at a third.
    static const uint8_t palette[16][3] = {
        {0x00, 0x00, 0x00},
        {0x00, 0x00, 0xA8},
        {0x00, 0xA8, 0x00},
        {0x00, 0xA8, 0xA8},
        {0xA8, 0x00, 0x00},
        {0xA8, 0x00, 0xA8},
        {0xA8, 0xA8, 0x00},
        {0xA8, 0xA8, 0xA8},
        {0x57, 0x57, 0x57},
        {0x00, 0x00, 0xFF},
        {0x00, 0xFF, 0x00},
        {0x00, 0xFF, 0xFF},
        {0xFF, 0x00, 0x00},
        {0xFF, 0x00, 0xFF},
        {0xFF, 0xFF, 0x00},
        {0xFF, 0xFF, 0xFF},
    };

    memcpy(rgb, palette, sizeof(palette));
}

// ----- The Color Schemes dialog

/* Button values returned by sap_dialog_run. */
#define BTN_CANCEL 0
#define BTN_OK     1

bool schemes_dialog(ui *u, scheme_list *l)
{
    /* Build the newline-separated scheme names for the list box. */
    static char names[SCHEMES_MAX * 40];
    names[0] = '\0';

    for(int i = 0; i < l->count; i++)
    {
        if(i > 0) strcat(names, "\n");
        strcat(names, l->sets[i].name);
    }

    /* The dialog as a tree of sap_object's (D344, D402).
     *
     * The old UI_PANEL is dropped: the dialog root already draws its background. The live preview (the old
     * preview() callback, which changed u->theme as the selection moved) is also dropped: the host owns the theme
     * during a dialog and the program cannot change it. The chosen scheme is applied after the dialog closes. */
    static sap_object root, list_obj, btn_cancel, btn_ok;
    static sap_list   list_state;

    memset(&list_state, 0, sizeof(list_state));
    list_state.selected = l->current;
    list_state.top      = l->current > 5 ? l->current - 5 : 0;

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

    int chosen = sap_dialog_run(u->g->h, &root);

    if(chosen != BTN_OK || list_state.selected < 0) return false;

    l->current = list_state.selected;
    schemes_apply(&l->sets[l->current], &u->theme);
    return true;
}